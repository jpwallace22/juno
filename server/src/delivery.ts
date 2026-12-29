// Notifications (docs/NOTIFICATIONS.md). Nothing here knows a problem by name: the hub sends its title, words, level and tap
// target. This keeps one delivery for each problem and phone: the latest thing that phone should be shown, until Apple has
// taken it or it no longer matters.

import { cmd, type Parts } from "./parts";
import type { Happened, ProblemChange, ProblemKind, ProblemOn } from "./protocol";
import {
  type Notice,
  type Outcome,
  outcome,
  type PushConfig,
  type Env as PushEnv,
  pushConfig,
  pushRequest,
  signToken,
} from "./push";

/// A phone with Juno, registered for push.
type Phone = { install: string; token: string; env: PushEnv; badge: number };

/// What a phone is to be shown. `quiet`: the update at the end of a problem.
type Words = Pick<Notice, "title" | "body" | "level" | "tap" | "quiet">;
type Problem = {
  id: string;
  key: string;
  collapse: string;
  notice: string;
  since: number;
  reminded: number;
  over: number | null;
};
type Waiting = Phone &
  Pick<Problem, "key" | "collapse"> & { problem: string; want: string; n: number; shown: number; tries: number };

const wordsOf = (c: Pick<ProblemChange, "title" | "text" | "late" | "level" | "tap">): Words => ({
  title: c.title,
  body: c.late ? `${c.text} (at ${c.late})` : c.text,
  level: c.level,
  tap: c.tap,
});

const RETRY_S = [30, 60, 120, 300, 900]; // after each failed try; the last from then on
const GIVE_UP_S = 24 * 3600; // about a problem that's over: old news
const KEEP_PROBLEMS_S = 30 * 24 * 3600;
const ASK_MS = 10_000; // how long Apple gets to answer

export class Delivery {
  /// Apple's sign-in token, reused for 50 minutes (Apple limits how often a new one is made).
  private pushToken: { token: string; at: number } | null = null;
  /// Phones being sent to. One thing at a time each, or a problem's end could overtake its start.
  private sending = new Map<string, Promise<void>>();
  private saidNoKey = false;

  constructor(
    private p: Parts,
    private env: Record<string, unknown>,
  ) {}

  /// A phone with Juno: its push token, registered (again) on every launch.
  register(install: string, token: string, env: PushEnv): void {
    const known = this.p.sql.exec("SELECT 1 FROM devices WHERE install = ?", install).toArray().length > 0;
    this.p.sql.exec(
      "INSERT INTO devices (install, token, env, added) VALUES (?, ?, ?, ?) ON CONFLICT (install) DO UPDATE SET token = excluded.token, env = excluded.env",
      install,
      token,
      env,
      Math.floor(this.p.now() / 1000),
    );
    if (!known) this.p.log("info", `push: phone ${install.slice(0, 8)} registered (${env})`);
  }

  /// Juno opened on this phone: its badge back to zero (each phone's own).
  opened(install: string): void {
    this.p.sql.exec("UPDATE devices SET badge = 0 WHERE install = ?", install);
  }

  /// A test notification to every phone; how many Apple took. Not kept: whoever asked is looking.
  async test(): Promise<number> {
    const cfg = pushConfig(this.env);
    if (!cfg) {
      this.noKey("the test");
      return 0;
    }
    const words: Words = { title: "Juno", body: "Test notification from Juno", level: "normal", tap: "hub" };
    let sent = 0;
    for (const d of this.p.sql.exec<Phone>("SELECT install, token, env, badge FROM devices").toArray()) {
      const o = await this.ask(cfg, d, { ...words, key: "test", collapse: `test.${this.p.now()}` });
      if (o.kind === "ok") {
        sent++;
        this.taken(d.install, words);
      } else if (o.kind === "gone") this.gone(d.install, o.reason);
      else this.p.log("warn", `push to ${d.install.slice(0, 8)} failed: ${o.reason}`);
    }
    return sent;
  }

  open() {
    return this.p.sql.exec("SELECT key, since AS startedAt FROM problems WHERE over IS NULL ORDER BY since").toArray();
  }

  // ---- What the hub says

  problemsUpTo(boot: string): number {
    return this.p.get<number>(`problemsUpTo:${boot}`) ?? 0;
  }

  /// Phones that showed a problem themselves over Bluetooth while Starlink was off. Sent before the problems, so it may not be
  /// known here yet.
  told(boot: string, items: { id?: string; episode?: number; install: string }[]): void {
    for (const t of items) {
      if (typeof t?.install !== "string") continue;
      const id = t.id ?? (typeof t.episode === "number" ? `${boot}.${t.episode}` : null);
      if (typeof id !== "string") continue;
      this.p.sql.exec(
        `INSERT INTO deliveries (problem, install, n, shown, tries) VALUES (?, ?, 0, 1, 0)
         ON CONFLICT (problem, install) DO UPDATE SET shown = 1, want = NULL, due = NULL, n = n + 1`,
        id,
        t.install,
      );
      this.p.log("info", `problem ${id}: phone ${t.install.slice(0, 8)} told over Bluetooth`);
    }
  }

  /// One change to a problem, from a hub that sends changes. A resend does nothing.
  change(boot: string, c: ProblemChange): void {
    if (typeof c?.episode !== "number" || typeof c.key !== "string") return;
    if (c.id > this.problemsUpTo(boot)) this.p.put(`problemsUpTo:${boot}`, c.id);
    const id = `${boot}.${c.episode}`;
    const words = wordsOf(c);
    if (c.type === "started") this.started(id, c.key, words, c.at);
    else if (c.type === "reminder") this.reminder(id, words);
    else this.ended(id, words);
  }

  /// Everything that's on, from a hub that sends that. Anything on here that it doesn't have is over. A resend does nothing.
  /// Returns the ids of what the hub needn't send again.
  listed(now: { on?: ProblemOn[]; over?: { id: string; text: string }[]; happened?: Happened[] }): string[] {
    const { on = [], over = [], happened = [] } = now;
    for (const o of over) this.endedWith(o.id, o.text); // first: the same kind of problem may be on again
    for (const c of on) {
      this.started(c.id, c.key, wordsOf(c), c.since, c.reminded);
      const reminded = this.problem(c.id)?.reminded ?? 0;
      if (c.reminded <= reminded) continue;
      this.p.sql.exec("UPDATE problems SET reminded = ? WHERE id = ?", c.reminded, c.id);
      this.reminder(c.id, wordsOf(c));
    }
    const listed = new Set(on.map((c) => c.id));
    for (const p of this.p.sql.exec<Problem>("SELECT * FROM problems WHERE over IS NULL").toArray())
      if (!listed.has(p.id)) this.endedWith(p.id, `${this.title(p)}: back to normal`);
    for (const h of happened) this.once(h.id, h.key, wordsOf(h), h.at);
    return [...over, ...happened].map((x) => x.id);
  }

  /// Something that happened, rather than being on: over from the start, so the hub's list never ends it.
  private once(id: string, key: string, words: Words, at: number, only?: string): void {
    if (this.problem(id)) return;
    this.add(id, key, words, at, 0, only);
    this.p.sql.exec("UPDATE problems SET over = ? WHERE id = ?", Math.floor(this.p.now() / 1000), id);
  }

  /// A press on the van's buttons that didn't work, for the one phone that asked to be told. The server's own, as it carried
  /// the press out: the hub's catalogue doesn't have it.
  pressFailed(install: string, id: string, text: string): void {
    const words: Words = { title: "Van", body: text, level: "timeSensitive", tap: "van" };
    this.once(`van.${id}`, "van-press", words, Math.floor(this.p.now() / 1000), install);
    if (!this.p.sql.exec("SELECT 1 FROM devices WHERE install = ?", install).toArray().length)
      this.p.log("warn", `${cmd(id)}: "${text}" not sent: phone ${install.slice(0, 8)} isn't registered for push`);
    this.next();
  }

  private endedWith(id: string, text: string): void {
    const p = this.problem(id);
    if (p) this.ended(id, { ...(JSON.parse(p.notice) as Words), title: this.title(p), body: text });
  }

  /// What was on before these tables came has only its key here.
  private title(p: Problem): string {
    const { title } = JSON.parse(p.notice) as Words;
    if (title !== p.key) return title;
    return this.p.get<ProblemKind[]>("problemKinds")?.find((k) => k.key === p.key)?.title ?? title;
  }

  private problem(id: string): Problem | undefined {
    return this.p.sql.exec<Problem>("SELECT * FROM problems WHERE id = ?", id).toArray()[0];
  }

  private isOn(key: string): boolean {
    return this.p.get<{ notify?: Record<string, boolean> }>("settings")?.notify?.[key] !== false;
  }

  private started(id: string, key: string, words: Words, since: number, reminded = 0): void {
    if (this.problem(id)) return;
    const prior = this.p.sql.exec<Problem>("SELECT * FROM problems WHERE key = ? AND over IS NULL", key).toArray()[0];
    if (prior) {
      this.continues(prior.id, id, key);
      this.p.sql.exec("UPDATE problems SET notice = ?, reminded = ? WHERE id = ?", JSON.stringify(words), reminded, id);
      return;
    }
    this.add(id, key, words, since, reminded);
  }

  /// `only`: for this phone alone, not every one.
  private add(id: string, key: string, words: Words, since: number, reminded: number, only?: string): void {
    this.p.sql.exec(
      "INSERT INTO problems (id, key, collapse, notice, since, reminded) VALUES (?, ?, ?, ?, ?, ?)",
      id,
      key,
      `${key}.${id}`,
      JSON.stringify(words),
      since,
      reminded,
    );
    if (!this.isOn(key)) this.p.log("info", `problem ${key}: started (notifications off for it)`);
    else if (only) this.want(id, words, "install = ?", only);
    else this.want(id, words, "install NOT IN (SELECT install FROM deliveries WHERE problem = ? AND shown = 1)", id);
  }

  /// Still on from before the hub restarted: the same problem under another id, not a new one. It keeps its notification.
  private continues(from: string, to: string, key: string): void {
    this.p.sql.exec("UPDATE problems SET id = ? WHERE id = ?", to, from);
    // A phone told about it by both: it has it.
    this.p.sql.exec(
      "DELETE FROM deliveries WHERE problem = ? AND install IN (SELECT install FROM deliveries WHERE problem = ?)",
      from,
      to,
    );
    this.p.sql.exec("UPDATE deliveries SET problem = ? WHERE problem = ?", to, from);
    this.p.log("info", `problem ${key}: continues after a hub restart (not notified again)`);
  }

  private reminder(id: string, words: Words): void {
    const p = this.problem(id);
    if (!p || p.over !== null || !this.isOn(p.key)) return;
    this.want(id, words, "1");
  }

  /// The phones that were told, or may have been, get the same notification updated quietly. The others hear nothing.
  private ended(id: string, words: Words): void {
    const p = this.problem(id);
    if (!p || p.over !== null) return;
    this.p.sql.exec("UPDATE problems SET over = ? WHERE id = ?", Math.floor(this.p.now() / 1000), id);
    this.p.sql.exec("DELETE FROM deliveries WHERE problem = ? AND shown = 0", id);
    this.want(id, { ...words, quiet: true }, "install IN (SELECT install FROM deliveries WHERE problem = ?)", id);
  }

  /// These phones are to be shown this now, in place of anything still waiting about the same problem.
  private want(problem: string, words: Words, which: string, ...args: string[]): void {
    this.p.sql.exec(
      `INSERT INTO deliveries (problem, install, want, n, shown, tries, due)
         SELECT ?, install, ?, 1, 0, 0, ? FROM devices WHERE ${which}
       ON CONFLICT (problem, install) DO UPDATE
         SET want = excluded.want, n = n + 1, tries = 0, due = excluded.due, why = NULL`,
      problem,
      JSON.stringify(words),
      this.p.now(),
      ...args,
    );
  }

  /// What ended over 30 days ago goes, and what a phone was told of a problem that never came.
  tidy(): void {
    this.p.sql.exec("DELETE FROM problems WHERE over < ?", Math.floor(this.p.now() / 1000) - KEEP_PROBLEMS_S);
    this.p.sql.exec("DELETE FROM deliveries WHERE problem NOT IN (SELECT id FROM problems)");
  }

  // ---- Sending

  /// Sends what's due, to each phone in order, and says when to look again.
  async deliver(): Promise<void> {
    const due = this.p.sql
      .exec<{ install: string }>("SELECT DISTINCT install FROM deliveries WHERE due <= ?", this.p.now())
      .toArray();
    await Promise.all(due.map((d) => this.serve(d.install)));
    this.next();
  }

  private next(): void {
    this.p.job("deliver", this.p.sql.exec<{ at: number | null }>("SELECT MIN(due) AS at FROM deliveries").one().at);
  }

  private serve(install: string): Promise<void> {
    const under = this.sending.get(install);
    if (under) return under; // it goes on until nothing is due
    const run = (async () => {
      for (let w = this.due(install); w; w = this.due(install)) await this.send(w);
    })().finally(() => this.sending.delete(install));
    this.sending.set(install, run);
    return run;
  }

  private due(install: string): Waiting | undefined {
    return this.p.sql
      .exec<Waiting>(
        `SELECT problem, key, collapse, want, n, shown, tries, install, token, env, badge
         FROM deliveries JOIN problems ON problems.id = problem JOIN devices USING (install)
         WHERE install = ? AND due <= ? ORDER BY due LIMIT 1`,
        install,
        this.p.now(),
      )
      .toArray()[0];
  }

  private async send(w: Waiting): Promise<void> {
    const cfg = pushConfig(this.env);
    const words = JSON.parse(w.want) as Words;
    if (!cfg) {
      this.noKey(`"${words.body}"`);
      this.p.sql.exec("UPDATE deliveries SET want = NULL, due = NULL WHERE want IS NOT NULL");
      return;
    }
    const over = this.problem(w.problem)?.over ?? null;
    if (over !== null && this.p.now() / 1000 - over > GIVE_UP_S) {
      this.p.log("warn", `push to ${w.install.slice(0, 8)}: given up after a day: "${words.body}"`);
      this.p.sql.exec("DELETE FROM deliveries WHERE problem = ? AND install = ?", w.problem, w.install);
      return;
    }
    // Saved before asking: from here Apple may have it, whatever happens to this object. If nothing more is heard of this
    // try, there's another.
    const wait = RETRY_S[Math.min(w.tries, RETRY_S.length - 1)];
    this.p.sql.exec(
      "UPDATE deliveries SET shown = 1, tries = tries + 1, due = ? WHERE problem = ? AND install = ?",
      this.p.now() + wait * 1000,
      w.problem,
      w.install,
    );
    this.next();
    const o = await this.ask(cfg, w, { ...words, key: w.key, collapse: w.collapse });
    this.answered(w, words, o);
  }

  private answered(w: Waiting, words: Words, o: Outcome): void {
    const who = w.install.slice(0, 8);
    if (o.kind === "gone") {
      this.gone(w.install, o.reason);
      return;
    }
    // The problem may have another id by now (a hub restart), and there may be something newer to show.
    const row = this.p.sql
      .exec<{ problem: string; n: number; why: string | null; over: number | null }>(
        `SELECT problem, n, why, over FROM deliveries JOIN problems ON problems.id = problem
         WHERE install = ? AND collapse = ?`,
        w.install,
        w.collapse,
      )
      .toArray()[0];
    if (o.kind === "ok") {
      this.taken(w.install, words);
      if (row?.n === w.n)
        this.p.sql.exec(
          "UPDATE deliveries SET want = NULL, due = NULL, tries = 0, why = NULL WHERE problem = ? AND install = ?",
          row.problem,
          w.install,
        );
      return;
    }
    if (!row) return;
    // Refused: the phone has only what it had before. No answer: it may have this too.
    const shown = o.kind === "unsure" || w.shown ? 1 : 0;
    if (row.n !== w.n && row.over !== null && !shown) {
      this.p.sql.exec("DELETE FROM deliveries WHERE problem = ? AND install = ?", row.problem, w.install);
      return;
    }
    const same = row.n === w.n;
    if (!same || row.why !== o.reason)
      this.p.log("warn", `push to ${who} failed: ${o.reason}${same ? "; trying again" : ""}`);
    this.p.sql.exec(
      "UPDATE deliveries SET shown = ?, why = ? WHERE problem = ? AND install = ?",
      shown,
      same ? o.reason : null,
      row.problem,
      w.install,
    );
  }

  /// Asks Apple to show it on one phone.
  private async ask(cfg: PushConfig, d: Phone, n: Notice): Promise<Outcome> {
    const nowS = Math.floor(this.p.now() / 1000);
    if (!this.pushToken || nowS - this.pushToken.at > 50 * 60)
      this.pushToken = { token: await signToken(cfg, nowS), at: nowS };
    const notice = n.quiet ? n : { ...n, badge: d.badge + 1 };
    const { url, init } = pushRequest(cfg, d.env, d.token, notice, this.pushToken.token);
    try {
      const res = await fetch(url, { ...init, signal: AbortSignal.timeout(ASK_MS) });
      return outcome(res.status, await res.text());
    } catch (e) {
      return { kind: "unsure", reason: String(e) };
    }
  }

  /// A new notification counts on the phone's badge; an update doesn't.
  private taken(install: string, words: Words): void {
    this.p.sql.exec(
      "UPDATE devices SET lastOk = ?, badge = badge + ? WHERE install = ?",
      Math.floor(this.p.now() / 1000),
      words.quiet ? 0 : 1,
      install,
    );
    this.p.log("info", `push to ${install.slice(0, 8)}: "${words.body}"${words.quiet ? " (update)" : ""}`);
  }

  private gone(install: string, reason: string): void {
    this.p.sql.exec("DELETE FROM devices WHERE install = ?", install);
    this.p.sql.exec("DELETE FROM deliveries WHERE install = ?", install);
    this.p.log("info", `push: phone ${install.slice(0, 8)} gone (${reason}), removed`);
  }

  private noKey(what: string): void {
    if (!this.saidNoKey) this.p.log("warn", `push: not set up (no Apple key): ${what} not sent`);
    this.saidNoKey = true;
  }
}
