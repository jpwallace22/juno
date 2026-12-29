// The van's locks and engine (docs/MESSAGES.md, "The van"): each press is saved, sent to Ram once and settled. What Ram's
// answers mean is lock.ts's; talking to Ram is ram.ts's.

import { failureText, type Press, type Result, resultOf, type State, startEnds, TIMES, type Why, WORDS } from "./lock";
import { cmd, type Parts } from "./parts";
import type { ToPresser, VanNow } from "./protocol";
import { type Do, Ram, type RamEnv, RamError, type Session } from "./ram";
import { isLate, WAITS } from "./times";

const KEEP_PRESSES_MS = 14 * 24 * 3600 * 1000;

const sleep = (ms: number) => new Promise((r) => setTimeout(r, ms));

export class Presses {
  /// Presses under way, by id (in memory: each keeps the object awake until it's settled).
  private pressing = new Map<string, Promise<void>>();
  /// Settles once Ram has taken the last command, or it failed: the next waits for it, so they arrive in order.
  private ramFree: Promise<unknown> = Promise.resolve();
  private ram: Ram;

  constructor(
    private parts: Parts,
    env: RamEnv,
  ) {
    this.ram = new Ram(env, { get: () => parts.get<Session>("ram"), put: (s) => parts.put("ram", s) });
  }

  now(id: string | null): VanNow {
    const until = this.parts.get<number>("vanUntil");
    const last = id ? this.pressed(id) : null;
    return {
      now: this.parts.now(),
      ...(until && until * 1000 > this.parts.now() ? { until } : {}),
      ...(last ? { last } : {}),
    };
  }

  /// A press the server has had, and how it went.
  private pressed(id: string): VanNow["last"] | null {
    const row = this.parts.sql
      .exec<{ do: string; at: number; state: State; why: Why | null }>(
        "SELECT do, at, state, why FROM van WHERE id = ?",
        id,
      )
      .toArray()[0];
    if (!row) return null;
    if (row.state === "pending" && !this.pressing.has(id)) {
      this.parts.log("warn", `${cmd(id)}: no answer: the server restarted meanwhile`);
      this.settle(id, { state: "no-answer" });
      row.state = "no-answer";
    }
    const { why, ...rest } = row;
    return { id, ...rest, ...(why ? { why, words: WORDS[why] } : {}) };
  }

  private settle(id: string, r: Result): void {
    this.parts.sql.exec("UPDATE van SET state = ?, why = ? WHERE id = ?", r.state, r.why ?? null, id);
    if (r.state === "done") return;
    const p = this.parts.sql
      .exec<{ do: Do; tell: string | null }>("SELECT do, tell FROM van WHERE id = ?", id)
      .toArray()[0];
    if (p?.tell) this.parts.tell(p.tell, id, failureText(p.do, r));
  }

  /// Settles what a restart cut off, for presses that are to be told of: nobody may ever ask about them.
  check(): void {
    const open = this.parts.sql
      .exec<{ id: string }>("SELECT id FROM van WHERE state = 'pending' AND tell IS NOT NULL")
      .toArray();
    for (const { id } of open) this.pressed(id);
    if (open.some(({ id }) => this.pressing.has(id))) this.parts.job("presses", this.parts.now() + WAITS.pressAgain);
  }

  /// Answers `vanTaken` at once and `vanAck` when it's settled. An id it has had gets that press's answer: nothing is
  /// sent twice. No `await` before it's saved, so a copy can't slip in between.
  press(p: Press): Response {
    if (!this.pressing.has(p.id) && !this.pressed(p.id)) {
      const now = this.parts.now();
      const late = isLate(p.at, now);
      const ago = `${((now - p.at) / 1000).toFixed(1)} s`;
      this.parts.sql.exec("DELETE FROM van WHERE at < ?", now - KEEP_PRESSES_MS);
      this.parts.sql.exec(
        "INSERT INTO van (id, do, at, state, tell) VALUES (?, ?, ?, 'pending', ?)",
        p.id,
        p.do,
        now,
        p.tell ?? null,
      );
      if (p.tell) this.parts.job("presses", now + WAITS.pressOver);
      if (late) {
        this.parts.log("warn", `${cmd(p.id)}: ${p.do} from ${p.from}: refused: tapped ${ago} ago`);
        this.settle(p.id, { state: "failed", why: "late" });
      } else {
        this.parts.log("info", `${cmd(p.id)}: ${p.do} from ${p.from}, ${ago} after the tap`);
        const run = this.carryOut(p, now).finally(() => this.pressing.delete(p.id));
        this.pressing.set(p.id, run);
      }
    }
    const ack = (): ToPresser => {
      const van = this.now(p.id);
      return { t: "vanAck", id: p.id, ok: van.last?.state === "done", van };
    };
    const running = this.pressing.get(p.id);
    if (!running) return Response.json(ack());

    const { readable, writable } = new TransformStream<Uint8Array, Uint8Array>();
    const writer = writable.getWriter();
    const line = (m: ToPresser) => writer.write(new TextEncoder().encode(`${JSON.stringify(m)}\n`));
    const answer = async () => {
      await line({ t: "vanTaken", id: p.id });
      await running;
      await line(ack());
      await writer.close();
    };
    // The phone may be gone by now, which stops nothing: it asks again when it's back.
    answer().catch(() => this.parts.log("info", `${cmd(p.id)}: the app left before the answer`));
    return new Response(readable, { headers: { "Content-Type": "application/json" } });
  }

  /// Sends one press to Ram and waits for the van. Always settles it.
  private async carryOut(p: Press, taken: number): Promise<void> {
    let r: Result;
    try {
      const sent = this.ramFree.then(async () => {
        const s = await this.readyBy(taken + TIMES.signIn);
        const start = this.parts.now();
        const ramId = await this.ram.send(s, p.do);
        this.parts.log("info", `${cmd(p.id)}: Ram took it in ${((this.parts.now() - start) / 1000).toFixed(1)} s`);
        return { s, ramId };
      });
      this.ramFree = sent.catch(() => {});
      const { s, ramId } = await sent;
      r = await this.outcomeOf(p, s, ramId);
    } catch (e) {
      r = resultOf(e);
      this.parts.log(
        "warn",
        `${cmd(p.id)}: ${r.why ?? r.state}: ${e instanceof RamError ? e.message : "unexpected error"}`,
      );
    }
    if (r.state === "done")
      this.parts.put("vanUntil", startEnds(p.do, Math.floor(this.parts.now() / 1000), this.parts.get("vanUntil")));
    this.settle(p.id, r);
  }

  /// Signed in to Ram by then, or the command isn't sent at all.
  private async readyBy(by: number): Promise<Session> {
    let timer: ReturnType<typeof setTimeout> | undefined;
    const late = new Promise<never>((_, no) => {
      const stop = () => no(new RamError("down", "not signed in to Ram in time: not sent"));
      timer = setTimeout(stop, Math.max(0, by - this.parts.now()));
    });
    try {
      return await Promise.race([this.ram.ready(), late]);
    } finally {
      clearTimeout(timer);
    }
  }

  private async outcomeOf(p: Press, s: Session, ramId: string): Promise<Result> {
    const start = this.parts.now();
    let failedToAsk = false;
    for (;;) {
      await sleep(this.parts.now() - start < TIMES.fastFor ? TIMES.askFast : TIMES.askSlow);
      const left = TIMES.giveUp - (this.parts.now() - start);
      const took = `${((this.parts.now() - start) / 1000).toFixed(1)} s`;
      if (left <= 0) {
        this.parts.log("warn", `${cmd(p.id)}: no answer from the van in ${took}`);
        return { state: "no-answer" };
      }
      try {
        const now = await this.ram.result(s, ramId, Math.min(left, 10_000));
        if (now === "done") {
          this.parts.log("info", `${cmd(p.id)}: the van did it in ${took}`);
          return { state: "done" };
        }
        if (now === "refused") throw new RamError("refused", `refused after ${took}`);
      } catch (e) {
        if (!(e instanceof RamError) || e.kind !== "down") throw e;
        if (!failedToAsk) this.parts.log("warn", `${cmd(p.id)}: ${e.message}: asking again`);
        failedToAsk = true;
      }
    }
  }
}
