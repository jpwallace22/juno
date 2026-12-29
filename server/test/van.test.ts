import { evictDurableObject, runInDurableObject } from "cloudflare:test";
import { env } from "cloudflare:workers";
import { AwsV4Signer } from "aws4fetch";
import { afterEach, beforeEach, describe, expect, it } from "vitest";
import { failureText, pressIn, startEnds, TIMES } from "../src/lock";
import type { VanNow } from "../src/protocol";
import { isLate } from "../src/times";
import { APP, connect, fakeApple, HUB, hello, query, request, ring, settle, VAN } from "./helpers";

const MADE_UP = ["someone@example.test", "test-ram-password", "9731", btoa("9731"), "VIN-SECRET", "UID-SECRET"];
const KEYS = ["AWS-SECRET", "AWS-SESSION", "PIN-TOKEN", "LOGIN-TOKEN", "JWT-SECRET"];

/// A made-up Ram in place of the network. Anything else asked for fails the test.
type Reply = { status?: number; body?: unknown; hang?: boolean; drop?: boolean; waitMs?: number };
let replies: Record<string, Reply | ((n: number) => Reply)> = {};
let asked: { step: string; body: string }[] = [];
let strangers: string[] = [];
let commands: string[] = [];
const count = (step: string) => asked.filter((a) => a.step === step).length;

const usual: Record<string, () => unknown> = {
  "accounts.webSdkBootstrap": () => ({ errorCode: 0 }),
  "accounts.login": () => ({ errorCode: 0, UID: "UID-SECRET", sessionInfo: { login_token: "LOGIN-TOKEN" } }),
  "accounts.getJWT": () => ({ errorCode: 0, id_token: "JWT-SECRET" }),
  token: () => ({ Token: "T", IdentityId: "I" }),
  credentials: () => ({
    Credentials: {
      AccessKeyId: "AK",
      SecretKey: "AWS-SECRET",
      SessionToken: "AWS-SESSION",
      Expiration: Date.now() / 1000 + 3600,
    },
  }),
  vehicles: () => ({ vehicles: [{ vin: "VIN-SECRET", sdp: "ignite" }] }),
  authenticate: () => ({ token: "PIN-TOKEN", expiry: 300_000 }),
  remote: () => ({ correlationId: `ram-${commands.length}`, responseStatus: "pending" }),
  status: () => ({ responseStatus: "success" }),
};

const realFetch = globalThis.fetch;
const realTimes = { ...TIMES };
beforeEach(async () => {
  replies = {};
  asked = [];
  strangers = [];
  commands = [];
  Object.assign(TIMES, { signIn: 600, askFast: 10, fastFor: 100, askSlow: 20, giveUp: 300 });
  globalThis.fetch = (async (input: Request, init?: RequestInit) => {
    const url = new URL(input.url);
    if (url.origin !== "https://ram.test" || init?.redirect !== "manual") {
      strangers.push(url.origin);
      throw new TypeError(`not the made-up Ram: ${url.origin}`);
    }
    const step = url.pathname.replace(/\/$/, "").split("/").pop() || "credentials";
    const body = await input.text();
    asked.push({ step, body });
    if (step === "remote") commands.push((JSON.parse(body) as { command: string }).command);
    const reply = replies[step];
    const r = (typeof reply === "function" ? reply(count(step)) : reply) ?? {};
    if (r.waitMs) await new Promise((ok) => setTimeout(ok, r.waitMs));
    if (r.drop) throw new TypeError("connection lost");
    if (r.hang)
      return new Promise((_, no) => {
        // as `AbortSignal.timeout` does, without the 10 s
        setTimeout(() => no(new DOMException("too long", "TimeoutError")), 30);
      });
    return new Response(JSON.stringify(r.body ?? usual[step]()), { status: r.status ?? 200 });
  }) as typeof fetch;
  await forget();
});
afterEach(() => {
  globalThis.fetch = realFetch;
  Object.assign(TIMES, realTimes);
  expect(strangers).toEqual([]);
});

const object = () => env.VAN.get(env.VAN.idFromName("van"));
/// No sign-in kept and no presses, as on a new server.
const forget = () =>
  runInDurableObject(object(), (_, state) => {
    state.storage.sql.exec("DELETE FROM van");
    state.storage.sql.exec("DELETE FROM kv WHERE key IN ('ram', 'vanUntil')");
  });

type Ack = { t: string; id: string; ok: boolean; van: VanNow };
let made = 0;
const newId = () => `${(++made).toString(16).padStart(8, "0")}-0E1D-4586`;
const open = (what: string, more: Record<string, unknown> = {}) =>
  request(
    "/van",
    {
      method: "POST",
      body: JSON.stringify({ id: newId(), do: what, at: Date.now(), from: "phone 3fa9c1d2", ...more }),
    },
    VAN,
  );
const lines = async (r: Response) =>
  (await r.text())
    .trim()
    .split("\n")
    .map((l) => JSON.parse(l) as Ack);
const press = async (what: string, more: Record<string, unknown> = {}) => (await lines(await open(what, more))).at(-1)!;
const ask = async (id = "") => (await (await request(`/van?id=${id}`, {}, VAN)).json()) as VanNow;
const logs = async () =>
  ((await (await request("/logs?since=0")).json()) as { lines: { text: string }[] }).lines.map((l) => l.text);

describe("a press on the van's buttons", () => {
  it("is taken at once, sent once, and done when the van did it", async () => {
    replies.status = (n) => ({ body: { responseStatus: n < 3 ? "pending" : "success" } });
    const got = await lines(await open("unlock", { id: "3FA9C1D2-0E1D" }));
    expect(got.map((l) => l.t)).toEqual(["vanTaken", "vanAck"]);
    expect(got[1]).toMatchObject({ id: "3FA9C1D2-0E1D", ok: true, van: { last: { do: "unlock", state: "done" } } });
    expect(commands).toEqual(["RDU"]);
    const mine = (await logs()).filter((l) => l.startsWith("cmd 3fa9c1d2: "));
    expect(mine[0]).toMatch(/: unlock from phone 3fa9c1d2, \d\.\d s after the tap$/);
    expect(mine[1]).toMatch(/: Ram took it in \d\.\d s$/);
    expect(mine[2]).toMatch(/: the van did it in \d\.\d s$/);
  });

  it("sends Ram's own names for each", async () => {
    for (const what of ["lock", "unlock", "start", "stop"]) expect((await press(what)).ok).toBe(true);
    expect(commands).toEqual(["RDL", "RDU", "REON", "REOFF"]);
  });

  it("signs in once for many, and again after losing its memory only if it has to", async () => {
    await press("lock");
    await evictDurableObject(object());
    await press("unlock");
    expect([count("accounts.login"), count("authenticate"), commands.length]).toEqual([1, 1, 2]);
  });

  it("signs in again before the sign-in or the PIN's token runs out", async () => {
    replies.credentials = {
      body: {
        Credentials: { AccessKeyId: "AK", SecretKey: "S", SessionToken: "S", Expiration: Date.now() / 1000 + 60 },
      },
    };
    await press("lock");
    await press("lock");
    expect(count("accounts.login")).toBe(2);
    replies = { authenticate: { body: { token: "PIN-TOKEN", expiry: 5_000 } } };
    await press("lock");
    await press("lock");
    expect([count("accounts.login"), count("authenticate")]).toEqual([3, 4]);
  });

  it("doesn't take what it can't read", async () => {
    for (const bad of [{ do: "open" }, { do: undefined }, { id: "" }, { id: 7 }, { at: "now" }, { id: "x".repeat(65) }])
      expect((await open("lock", bad)).status).toBe(400);
    expect((await request("/van", { method: "POST", body: "not json" }, VAN)).status).toBe(400);
    expect(asked).toEqual([]);
  });
});

describe("one tap, one command", () => {
  const troubles: [string, Reply][] = [
    ["429", { status: 429 }],
    ["500", { status: 500 }],
    ["502", { status: 502 }],
    ["504", { status: 504 }],
    ["a redirect", { status: 302 }],
    ["no id for it", { body: {} }],
    ["silence", { hang: true }],
    ["a dropped connection", { drop: true }],
  ];
  for (const [name, reply] of troubles)
    it(`${name}: not sent again`, async () => {
      replies.remote = reply;
      const { ok, van } = await press("unlock");
      expect(ok).toBe(false);
      // Only a clear no is a failure: anything else may have got there.
      expect(van.last?.state).toBe(name === "429" ? "failed" : "no-answer");
      expect(commands).toEqual(["RDU"]);
    });

  it("the same id at once and afterwards gets the same answer", async () => {
    const id = newId();
    const both = await Promise.all([press("unlock", { id }), press("unlock", { id })]);
    const after = await press("unlock", { id });
    expect([...both, after].map((a) => a.ok)).toEqual([true, true, true]);
    expect(commands).toEqual(["RDU"]);
  });

  it("keeps the order they were tapped in, through a slow sign-in", async () => {
    replies["accounts.login"] = { waitMs: 80 };
    const first = open("unlock");
    await new Promise((r) => setTimeout(r, 10));
    const second = open("lock", { from: "phone 77777777" });
    const acks = [(await lines(await first)).at(-1)!, (await lines(await second)).at(-1)!];
    expect(acks.map((a) => [a.ok, a.van.last?.do])).toEqual([
      [true, "unlock"],
      [true, "lock"],
    ]);
    expect(commands).toEqual(["RDU", "RDL"]);
    expect(count("accounts.login")).toBe(1);
  });

  it("one that fails doesn't stop the next", async () => {
    replies.remote = (n) => (n === 1 ? { status: 400 } : {});
    const [a, b] = await Promise.all([press("unlock"), press("lock")]);
    expect([a.ok, b.ok]).toEqual([false, true]);
  });
});

describe("a press never runs late", () => {
  it("refuses one tapped over 5 s ago, or ahead of the clock, and says what the clock is", async () => {
    for (const off of [-5_300, -95_000, 60_000]) {
      const got = await lines(await open("unlock", { at: Date.now() + off }));
      expect(got).toHaveLength(1);
      expect(got[0]).toMatchObject({ ok: false, van: { last: { state: "failed", why: "late", words: "Too late" } } });
      expect(Math.abs(got[0].van.now - Date.now())).toBeLessThan(1000);
    }
    expect(asked).toEqual([]);
    expect((await press("unlock", { at: Date.now() - 4_500 })).ok).toBe(true);
  });

  it("isn't sent if the sign-in takes too long, not even afterwards", async () => {
    TIMES.signIn = 50;
    replies["accounts.login"] = { waitMs: 150 };
    expect((await press("unlock")).van.last).toMatchObject({ state: "failed", why: "ram-down", words: "Ram is down" });
    await new Promise((r) => setTimeout(r, 250));
    expect(commands).toEqual([]);
  });
});

describe("when Ram or the van says no", () => {
  const cases: [string, Record<string, Reply>, string, string | undefined][] = [
    ["a wrong password", { "accounts.login": { body: { errorCode: 403042 } } }, "failed", "ram-sign-in"],
    ["a login fault of Ram's", { "accounts.login": { body: { errorCode: 500001 } } }, "failed", "ram-down"],
    ["a wrong PIN", { authenticate: { status: 403 } }, "failed", "ram-sign-in"],
    ["the PIN service down", { authenticate: { status: 503 } }, "failed", "ram-down"],
    ["Ram unreachable", { "accounts.webSdkBootstrap": { drop: true } }, "failed", "ram-down"],
    ["Ram silent", { token: { hang: true } }, "failed", "ram-down"],
    ["no vehicle", { vehicles: { body: { vehicles: [] } } }, "failed", "ram-down"],
    ["the command refused", { remote: { status: 403 } }, "failed", "refused"],
    ["the command failed at once", { remote: { body: { responseStatus: "FAILURE" } } }, "failed", "refused"],
    ["the van refusing", { status: { body: { responseStatus: "failure" } } }, "failed", "refused"],
    ["the van silent", { status: { body: { responseStatus: "pending" } } }, "no-answer", undefined],
    ["no way to ask", { status: { status: 502 } }, "no-answer", undefined],
  ];
  for (const [name, r, state, why] of cases)
    it(name, async () => {
      replies = r;
      const { ok, van } = await press("lock");
      expect([ok, van.last?.state, van.last?.why]).toEqual([false, state, why]);
      const step = Object.keys(r)[0];
      if (step !== "status") expect(count(step)).toBe(1); // a wrong password or PIN is tried once a tap
    });

  it("keeps asking when one question fails", async () => {
    replies.status = (n) => (n < 3 ? { drop: true } : {});
    expect((await press("lock")).ok).toBe(true);
  });

  it("stays within the free plan's 50 requests, at worst", () => {
    const { fastFor, askFast, giveUp, askSlow } = realTimes;
    expect(8 + fastFor / askFast + (giveUp - fastFor) / askSlow).toBeLessThan(50);
  });
});

describe("asking how it went", () => {
  it("knows a press whose app left, and none it never had", async () => {
    replies.status = { waitMs: 60 };
    const id = newId();
    const r = await open("lock", { id });
    await r.body!.cancel();
    expect((await ask(id)).last?.state).toBe("pending");
    await new Promise((ok) => setTimeout(ok, 200));
    expect((await ask(id)).last?.state).toBe("done");
    expect((await ask("never-had")).last).toBeUndefined();
    expect((await ask()).last).toBeUndefined();
  });

  it("each of two phones gets its own", async () => {
    replies.remote = (n) => (n === 1 ? { status: 400 } : {});
    const [mine, hers] = [newId(), newId()];
    await press("unlock", { id: mine });
    await press("lock", { id: hers, from: "phone 77777777" });
    expect([(await ask(mine)).last?.state, (await ask(hers)).last?.state]).toEqual(["failed", "done"]);
  });

  it("a restart in the middle is no answer, and nothing is sent again", async () => {
    const id = newId();
    await runInDurableObject(object(), (_, state) => {
      state.storage.sql.exec("INSERT INTO van (id, do, at, state) VALUES (?, 'unlock', ?, 'pending')", id, Date.now());
    });
    expect((await ask(id)).last?.state).toBe("no-answer");
    expect((await press("unlock", { id })).van.last?.state).toBe("no-answer");
    expect(commands).toEqual([]);
  });

  it("says when a remote start ends", async () => {
    expect((await ask()).until).toBeUndefined();
    const { van } = await press("start");
    expect(Math.abs(van.until! - (Date.now() / 1000 + 900))).toBeLessThan(3);
    await press("lock");
    expect((await ask()).until).toBe(van.until);
    replies.status = { body: { responseStatus: "failure" } };
    await press("stop");
    expect((await ask()).until).toBe(van.until); // it's still running
    replies = {};
    await press("stop");
    expect((await ask()).until).toBeUndefined();
    await runInDurableObject(object(), (_, state) => {
      state.storage.sql.exec("INSERT OR REPLACE INTO kv (key, value) VALUES ('vanUntil', '1000')");
    });
    expect((await ask()).until).toBeUndefined(); // passed
  });
});

describe("a press that's to be told of", () => {
  const MINE = "phone-siri";
  let apple: ReturnType<typeof fakeApple>;
  beforeEach(async () => {
    apple = fakeApple(); // in front of the made-up Ram: it takes only what's Apple's
    for (const table of ["devices", "problems", "deliveries", "jobs"]) await query(`DELETE FROM ${table}`);
    for (const [install, letter] of [
      [MINE, "b"],
      ["phone-other", "c"],
    ])
      await (
        await request(
          "/devices",
          { method: "POST", body: JSON.stringify({ install, token: letter.repeat(64), env: "sandbox" }) },
          APP,
        )
      ).text(); // read, or the request stays open and holds the object
  });
  afterEach(() => apple.restore());
  const pushed = () => apple.sent.map((s) => [s.token[0], s.body.aps.alert.body]);
  const jobs = () => query("SELECT name FROM jobs WHERE name = 'presses'");
  const cutOff = (id: string, tell: string | null) =>
    query("INSERT INTO van (id, do, at, state, tell) VALUES (?, 'start', ?, 'pending', ?)", id, Date.now(), tell);

  it("works on a server whose table is from before", async () => {
    await query("DROP TABLE van");
    await query(
      "CREATE TABLE van (id TEXT PRIMARY KEY, do TEXT NOT NULL, at INTEGER NOT NULL, state TEXT NOT NULL, why TEXT)",
    );
    await query("INSERT INTO van (id, do, at, state) VALUES ('old', 'lock', ?, 'done')", Date.now());
    await evictDurableObject(object());
    expect((await ask("old")).last?.state).toBe("done");
    expect((await press("lock", { tell: MINE })).ok).toBe(true);
  });

  it("is pushed once, to the phone that asked alone, with why it failed", async () => {
    replies.remote = { status: 403 };
    const id = newId();
    await press("start", { id, tell: MINE });
    await press("start", { id, tell: MINE }); // the same one asked about again
    await ring();
    await ring();
    expect(pushed()).toEqual([["b", "The engine didn't start: The van refused"]]);
    expect(apple.sent[0].body.aps).toMatchObject({ alert: { title: "Van" }, "interruption-level": "time-sensitive" });
  });

  it("is pushed when the van never answers", async () => {
    replies.status = { body: { responseStatus: "pending" } };
    await press("unlock", { tell: MINE });
    await ring();
    expect(pushed()).toEqual([["b", "No answer from the van. It may have unlocked"]]);
  });

  it("isn't when it worked, or didn't ask", async () => {
    await press("start", { tell: MINE });
    replies.remote = { status: 403 };
    await press("start");
    await press("start", { tell: true });
    await ring();
    expect(pushed()).toEqual([]);
  });

  it("is told of after a restart in the middle, with nobody asking", async () => {
    await cutOff("cut-off-1", MINE);
    await cutOff("cut-off-2", null);
    // What taking them had set, which outlives a restart.
    await query("INSERT OR REPLACE INTO jobs (name, at) VALUES ('presses', ?)", Date.now() + 120_000);
    await runInDurableObject(object(), (_, state) => state.storage.setAlarm(Date.now() + 120_000));
    await ring("presses");
    await ring("deliver");
    await settle(); // the alarm may have gone off by itself, and be sending it
    expect(pushed()).toEqual([["b", "No answer from the van. The engine may have started"]]);
    expect(await query("SELECT id, state FROM van ORDER BY id")).toEqual([
      { id: "cut-off-1", state: "no-answer" },
      { id: "cut-off-2", state: "pending" }, // whoever tapped it asks
    ]);
    expect(await jobs()).toEqual([]);
  });

  it("is looked at again while it's still under way, and left alone", async () => {
    replies.status = { waitMs: 150 };
    const id = newId();
    const r = await open("start", { id, tell: MINE });
    expect(await jobs()).toHaveLength(1);
    await ring("presses");
    expect((await ask(id)).last?.state).toBe("pending");
    expect(await jobs()).toHaveLength(1);
    expect((await lines(r)).at(-1)?.ok).toBe(true);
    await ring("deliver");
    expect(pushed()).toEqual([]);
  });

  it("isn't ended by the hub's list of what's wrong", async () => {
    const appleBack = new Promise<number>((r) => setTimeout(() => r(200), 100));
    apple.answer["b".repeat(64)] = appleBack;
    replies.remote = { status: 403 };
    await press("lock", { tell: MINE });
    const hub = await connect("/hub", HUB);
    hub.send(hello("boot-van"));
    await hub.nextOfType("welcome");
    hub.send({ t: "problemsNow", on: [], over: [], happened: [] });
    await hub.nextOfType("problemsHad");
    await settle();
    await ring();
    await ring();
    expect(pushed()).toEqual([["b", "The van didn't lock: The van refused"]]);
    hub.close();
  });

  it("says in the log when that phone can't be pushed to", async () => {
    replies.remote = { status: 403 };
    await press("lock", { id: "FEEDBEEF-1", tell: "phone-unknown" });
    await ring();
    expect(pushed()).toEqual([]);
    expect(
      (await logs()).filter((l) => l.startsWith("cmd feedbeef: ") && l.includes("registered for push")),
    ).toHaveLength(1);
  });
});

describe("the plain parts", () => {
  it("words each failure for a notification", () => {
    const all = ["start", "stop", "lock", "unlock"] as const;
    expect(all.map((d) => failureText(d, { state: "failed", why: "ram-down" }))).toEqual([
      "The engine didn't start: Ram is down",
      "The engine didn't stop: Ram is down",
      "The van didn't lock: Ram is down",
      "The van didn't unlock: Ram is down",
    ]);
    expect(all.map((d) => failureText(d, { state: "no-answer" }))).toEqual([
      "No answer from the van. The engine may have started",
      "No answer from the van. The engine may have stopped",
      "No answer from the van. It may have locked",
      "No answer from the van. It may have unlocked",
    ]);
  });

  it("late, the end of a start, and who pressed", () => {
    expect([4_900, 5_100, -4_900, -5_100].map((ago) => isLate(100_000 - ago, 100_000))).toEqual([
      false,
      true,
      false,
      true,
    ]);
    expect([startEnds("start", 1000, 500), startEnds("stop", 1000, 1500), startEnds("lock", 1000, 1500)]).toEqual([
      1900,
      null,
      1500,
    ]);
    const from = (f: unknown) => pressIn({ id: "a", do: "lock", at: 1, from: f })?.from;
    expect(from("siri 3fa9c1d2")).toBe("siri 3fa9c1d2");
    expect([from("watch 77aa77aa"), from("phone"), from("x\nfake line"), from(undefined)]).toEqual([
      "watch 77aa77aa",
      "phone",
      "an app",
      "an app",
    ]);
  });

  // AWS's published example (Signature Version 4 test suite, "get-vanilla").
  it("signs as AWS says", async () => {
    const { headers } = await new AwsV4Signer({
      url: "https://example.amazonaws.com/",
      accessKeyId: "AKIDEXAMPLE",
      secretAccessKey: "wJalrXUtnFEMI/K7MDENG+bPxRfiCYEXAMPLEKEY",
      service: "service",
      region: "us-east-1",
      datetime: "20150830T123600Z",
    }).sign();
    expect((headers as Headers).get("Authorization")).toContain(
      "Signature=5fa00fa31553b73ebf1942676e86291e8372ff2a2260956d9b8aae1d763fbf31",
    );
  });
});

// Last: it reads every line the tests above logged.
it("nothing private is ever logged", async () => {
  const all = (await logs()).join("\n");
  expect(all.length).toBeGreaterThan(500);
  for (const s of [...MADE_UP, ...KEYS]) expect(all).not.toContain(s);
});
