// Telling whether the hub is here, lost or not known, and presses that come too late (docs/MESSAGES.md, "Here, lost, not known"
// and "A press's time").
import { beforeEach, describe, expect, it } from "vitest";

import { Sessions } from "../src/sessions";
import { WAITS } from "../src/times";
import { APP, connect, HUB, hello, query, request, ring, settle } from "./helpers";

/// The hub's side of `Sessions`, with a clock of our own and sockets that only keep what they're given.
function made() {
  const t = { now: 1_000_000_000, job: null as number | null, lastSeen: null as number | null };
  const sent: { to: number; msg: Record<string, unknown> }[] = [];
  const socket = () => {
    let kept: unknown = null;
    const ws = {
      serializeAttachment: (v: unknown) => {
        kept = structuredClone(v);
      },
      deserializeAttachment: () => kept,
      send: (m: string) => sent.push({ to: (kept as { n: number }).n, msg: JSON.parse(m) }),
      close: () => {},
    };
    return ws as unknown as WebSocket;
  };
  const sockets = { hub: [] as WebSocket[], app: [] as WebSocket[] };
  const wake = () =>
    new Sessions({
      now: () => t.now,
      sockets: (role) => sockets[role],
      job: (_, at) => {
        t.job = at;
      },
      jobAt: () => t.job,
      lastSeen: () => t.lastSeen,
      log: () => {},
    });
  const open = (s: Sessions) => {
    const n = s.replaceHub();
    const ws = socket();
    sockets.hub.push(ws);
    s.opened(ws, n);
    s.greeted(ws, "boot", []);
    return ws;
  };
  return { t, sent, sockets, socket, wake, open };
}

describe("the hub's connection", () => {
  it("says how long ago the hub was heard, and how long it's been asked", () => {
    const { t, wake, open } = made();
    const s = wake();
    expect(s.state()).toEqual({ now: t.now, heardMs: null, askedMs: null });
    open(s);
    s.heard();
    s.hubIsBack(); // nobody watching: not asked
    t.now += 3_000;
    expect(s.state()).toMatchObject({ heardMs: 3_000, askedMs: null });
    s.watched();
    t.now += 4_000;
    expect(s.state()).toMatchObject({ heardMs: 7_000, askedMs: 4_000 });
  });

  it("doesn't take a speaking hub for lost after the object slept", () => {
    const { t, wake, open } = made();
    const first = wake();
    open(first);
    first.heard();
    first.watched();
    t.lastSeen = t.now / 1000; // saved at most once a minute
    t.now += 50_000; // it spoke all this time, and then the object was restarted
    const s = wake();
    t.now += 1_000;
    expect(s.state()).toMatchObject({ heardMs: 51_000, askedMs: 1_000 }); // not known, until it speaks
  });

  it("uses the newest socket, while the old one is still closing", () => {
    const { sent, wake, open } = made();
    const s = wake();
    open(s);
    const newer = open(s);
    expect(s.hub()).toBe(newer);
    s.watched();
    expect(sent).toEqual([{ to: 2, msg: { t: "live", on: true } }]);
  });

  it("asks once however often it's watched, and writes the job seldom", () => {
    const { t, sent, wake, open } = made();
    const s = wake();
    open(s);
    const jobs = new Set<number | null>();
    for (let i = 0; i < 12; i++) {
      s.watched(); // a watch, every 5 s for a minute
      jobs.add(t.job);
      t.now += 5_000;
    }
    expect(sent.length).toBe(1);
    expect(jobs.size).toBeLessThanOrEqual(4);
    s.watchedEnough();
    expect(sent.at(-1)?.msg).toEqual({ t: "live", on: false });
    expect(s.state().askedMs).toBeNull();
  });

  it("asks a hub that comes back while someone watches", () => {
    const { t, sent, wake, open } = made();
    const s = wake();
    s.watched(); // no hub yet
    t.now += 1_000;
    open(s);
    s.hubIsBack();
    expect(sent).toEqual([{ to: 1, msg: { t: "live", on: true } }]);
    t.now += WAITS.watched;
    open(s);
    s.hubIsBack(); // nobody has asked since
    expect(sent.length).toBe(1);
  });
});

describe("through the server", () => {
  beforeEach(async () => {
    await settle();
    await query("DELETE FROM jobs");
  });

  it("GET /snapshot counts as watching, and with `once` it doesn't", async () => {
    const hub = await connect("/hub", HUB);
    hub.send(hello());
    await hub.nextOfType("welcome");
    const once = (await (await request("/snapshot?once")).json()) as Record<string, unknown>;
    expect(once).toMatchObject({ hubOnline: true, askedMs: null, now: expect.any(Number) });
    expect(once.heardMs).toBeLessThan(5_000);
    expect(await hub.quiet()).toBe(true);
    expect(await (await request("/snapshot")).json()).toMatchObject({ askedMs: expect.any(Number) });
    expect(await hub.nextOfType("live")).toEqual({ t: "live", on: true });
    expect(await ring("liveOff")).toBe(true);
    expect(await hub.nextOfType("live")).toEqual({ t: "live", on: false });
    hub.close();
  });

  it("tells the time to an app and to the hub", async () => {
    const hub = await connect("/hub", HUB);
    const app = await connect("/app", APP);
    for (const side of [hub, app]) {
      side.send({ t: "clock", mine: 123_456 });
      const answer = await side.nextOfType("clock");
      expect(answer.mine).toBe(123_456);
      expect(Math.abs(answer.now - Date.now())).toBeLessThan(1_000);
    }
    app.close();
    hub.close();
  });

  it("passes on when a press was made, refuses a late one, and takes one that doesn't say", async () => {
    const hub = await connect("/hub", HUB);
    hub.send(hello());
    await hub.nextOfType("welcome");
    const app = await connect("/app", APP);
    await app.nextOfType("state");
    await hub.nextOfType("live");

    const made = Date.now() - 4_000;
    app.send({ t: "cmd", id: "in-time", made, fan: { speed: 3 } });
    expect(await hub.nextOfType("cmd")).toEqual({ t: "cmd", id: "in-time", made, fan: { speed: 3 } });

    for (const off of [-6_000, 6_000]) {
      app.send({ t: "cmd", id: `late${off}`, made: Date.now() + off, fan: { speed: 3 } });
      expect(await app.nextOfType("ack")).toEqual({ t: "ack", id: `late${off}`, ok: false, why: "late" });
      const body = JSON.stringify({ id: `w${off}`, made: Date.now() + off, heater: { on: true } });
      const res = await request("/cmd", { method: "POST", body });
      expect(await res.json()).toEqual({ t: "ack", id: `w${off}`, ok: false, why: "late" });
    }
    expect(await hub.quiet()).toBe(true); // it never saw those

    app.send({ t: "cmd", id: "old-app", fan: { speed: 4 } });
    expect(await hub.nextOfType("cmd")).toEqual({ t: "cmd", id: "old-app", fan: { speed: 4 } });
    app.close();
    hub.close();
  });
});

describe("changing the app token", () => {
  it("takes the one before it only while it's set, and never for the locks or the hub", async () => {
    const { default: worker } = await import("../src/index");
    const { env } = await import("cloudflare:workers");
    const ask = (path: string, token: string, extra: object) =>
      worker.fetch(new Request(`http://van${path}`, { headers: { Authorization: `Bearer ${token}` } }), {
        ...env,
        ...extra,
      } as Env);
    const old = { APP_TOKEN_OLD: "the-old-one" };
    expect((await ask("/snapshot?once", "the-old-one", {})).status).toBe(401);
    expect((await ask("/snapshot?once", "the-old-one", old)).status).toBe(200);
    expect((await ask("/snapshot?once", APP, old)).status).toBe(200);
    for (const path of ["/van", "/logs", "/hub"]) expect((await ask(path, "the-old-one", old)).status).toBe(401);
    expect((await ask("/snapshot?once", "", { APP_TOKEN_OLD: "" })).status).toBe(401);
  });
});
