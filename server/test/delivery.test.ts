import { runInDurableObject } from "cloudflare:test";
import { afterEach, beforeEach, describe, expect, it } from "vitest";
import { APP, connect, fakeApple, HUB, hello, query, request, ring, settle, van } from "./helpers";

// A notification is kept until Apple has it or it no longer matters (docs/NOTIFICATIONS.md).

const TOKEN = "a".repeat(64);
let apple: ReturnType<typeof fakeApple>;
let n = 0; // each test has its own hub start and phone: storage is shared within a file
let boot = "";
let phone = "";

beforeEach(async () => {
  apple = fakeApple();
  n++;
  boot = `boot-d${n}`;
  phone = `phone-${n}`;
  for (const table of ["devices", "problems", "deliveries", "jobs"]) await query(`DELETE FROM ${table}`);
  await request("/devices", {
    method: "POST",
    body: JSON.stringify({ install: phone, token: TOKEN, env: "sandbox" }),
  });
});
afterEach(() => apple.restore());

const change = (id: number, episode: number, type: string, extra: Record<string, unknown> = {}) => ({
  id,
  episode,
  type,
  key: `kind-${n}`,
  title: "Fridge",
  tap: "fridge",
  level: "normal",
  text: type === "cleared" ? "Fridge cold again" : "Fridge warm",
  at: 1_800_000_000,
  ...extra,
});
async function hubUp(b = boot) {
  const hub = await connect("/hub", HUB);
  hub.send(hello(b));
  await hub.nextOfType("welcome");
  return hub;
}
const words = () => apple.sent.map((s) => s.body.aps.alert.body);
const badge = async () => (await query("SELECT badge FROM devices WHERE install = ?", phone))[0].badge;
const logged = async (text: string) => {
  const { lines } = (await (await request("/logs")).json()) as { lines: { text: string }[] };
  return lines.filter((l) => l.text.includes(phone.slice(0, 8)) && l.text.includes(text)).length;
};

describe("a notification Apple didn't take", () => {
  it("is tried again until it gets through, logged when it fails and when it works", async () => {
    apple.answer[TOKEN] = 503;
    const hub = await hubUp();
    hub.send({ t: "problems", changes: [change(1, 1, "started")] });
    await settle();
    await ring("deliver");
    expect(words()).toEqual(["Fridge warm", "Fridge warm"]);
    expect(await badge()).toBe(0);
    expect(await logged("failed")).toBe(1); // the same reason twice is one line
    apple.answer[TOKEN] = 200;
    await ring("deliver");
    expect(words()).toHaveLength(3);
    expect(await badge()).toBe(1);
    expect(await logged('"Fridge warm"')).toBe(1);
    await ring("deliver");
    expect(words()).toHaveLength(3); // it has it: never twice
    hub.close();
  });

  it("waits longer each time", async () => {
    apple.answer[TOKEN] = 503;
    const hub = await hubUp();
    hub.send({ t: "problems", changes: [change(1, 1, "started")] });
    await settle();
    const waits: number[] = [];
    for (let i = 0; i < 6; i++) {
      const [d] = await query("SELECT due FROM deliveries WHERE install = ?", phone);
      waits.push(Math.round((d.due - Date.now()) / 1000));
      await ring("deliver");
    }
    expect(waits).toEqual([30, 60, 120, 300, 900, 900]);
    hub.close();
  });

  it("isn't sent once the problem is over", async () => {
    apple.answer[TOKEN] = 503;
    const hub = await hubUp();
    hub.send({ t: "problems", changes: [change(1, 1, "started")] });
    await settle();
    apple.answer[TOKEN] = 200;
    hub.send({ t: "problems", changes: [change(2, 1, "cleared")] });
    await settle();
    await ring("deliver");
    expect(words()).toEqual(["Fridge warm"]); // the one Apple refused: the phone hears nothing of either
    expect(await query("SELECT 1 FROM deliveries WHERE install = ?", phone)).toHaveLength(0);
    hub.close();
  });

  it("with no answer it may be on the phone, so its end is sent", async () => {
    apple.answer[TOKEN] = "timeout";
    const hub = await hubUp();
    hub.send({ t: "problems", changes: [change(1, 1, "started")] });
    await settle();
    apple.answer[TOKEN] = 200;
    hub.send({ t: "problems", changes: [change(2, 1, "cleared")] });
    await settle();
    expect(words()).toEqual(["Fridge warm", "Fridge cold again"]);
    expect(apple.sent[1].body.aps.sound).toBeUndefined();
    expect(apple.sent[1].collapse).toBe(apple.sent[0].collapse);
    hub.close();
  });
});

describe("a problem that ends while Apple is being asked", () => {
  const during = async (answer: number) => {
    let say: (status: number) => void = () => {};
    apple.answer[TOKEN] = new Promise<number>((r) => {
      say = r;
    });
    const hub = await hubUp();
    hub.send({ t: "problems", changes: [change(1, 1, "started")] });
    await settle();
    hub.send({ t: "problems", changes: [change(2, 1, "cleared")] });
    await settle();
    expect(words()).toEqual(["Fridge warm"]); // one thing at a time to a phone, or they could arrive the wrong way round
    delete apple.answer[TOKEN];
    say(answer);
    await settle();
    await ring("deliver");
    hub.close();
  };

  it("is updated if Apple took it", async () => {
    await during(200);
    expect(words()).toEqual(["Fridge warm", "Fridge cold again"]);
    expect(await badge()).toBe(1);
  });

  it("is dropped if Apple didn't", async () => {
    await during(503);
    expect(words()).toEqual(["Fridge warm"]);
  });
});

describe("one alarm, several jobs", () => {
  it("opening an app leaves the deliveries waiting", async () => {
    apple.answer[TOKEN] = 503;
    const hub = await hubUp();
    hub.send({ t: "problems", changes: [change(1, 1, "started")] });
    await settle();
    const app = await connect("/app", APP);
    app.close();
    await settle();
    const again = await connect("/app", APP);
    await again.nextOfType("state");
    expect((await query("SELECT name FROM jobs")).map((j) => j.name)).toEqual(["deliver"]);
    expect(await runInDurableObject(van(), (_, s) => s.storage.getAlarm())).toBeGreaterThan(Date.now());
    apple.answer[TOKEN] = 200;
    expect(await ring("deliver")).toBe(true);
    expect(words()).toHaveLength(2);
    expect(await query("SELECT name FROM jobs")).toEqual([]);
    again.close();
    hub.close();
    await settle();
  });

  it("does only what's due, and sets itself for the next", async () => {
    apple.answer[TOKEN] = 503;
    const hub = await hubUp();
    hub.send({ t: "problems", changes: [change(1, 1, "started")] });
    const app = await connect("/app", APP);
    app.close();
    await settle();
    expect((await query("SELECT name FROM jobs ORDER BY name")).map((j) => j.name)).toEqual(["deliver", "liveOff"]);
    await ring("liveOff");
    expect(words()).toHaveLength(1);
    expect((await query("SELECT name FROM jobs")).map((j) => j.name)).toEqual(["deliver"]);
    expect(await runInDurableObject(van(), (_, s) => s.storage.getAlarm())).toBeGreaterThan(Date.now());
    hub.close();
  });
});

describe("reminders and switches", () => {
  it("a reminder is shown again, with sound", async () => {
    const hub = await hubUp();
    hub.send({ t: "problems", changes: [change(1, 1, "started")] });
    await settle();
    hub.send({ t: "problems", changes: [change(2, 1, "reminder", { text: "Still warm" })] });
    await settle();
    expect(words()).toEqual(["Fridge warm", "Still warm"]);
    expect(apple.sent[1].body.aps).toMatchObject({ sound: "default", badge: 2 });
    hub.close();
  });

  it("GET /problems lists what's on, and not what's over", async () => {
    const hub = await hubUp();
    hub.send({ t: "problems", changes: [change(1, 1, "started")] });
    await settle();
    const open = async () => ((await (await request("/problems")).json()) as { open: { key: string }[] }).open;
    expect((await open()).filter((o) => o.key === `kind-${n}`)).toEqual([
      { key: `kind-${n}`, startedAt: 1_800_000_000 },
    ]);
    hub.send({ t: "problems", changes: [change(2, 1, "cleared")] });
    await settle();
    expect((await open()).filter((o) => o.key === `kind-${n}`)).toEqual([]);
    hub.close();
  });
});

describe("a hub that lists what's on", () => {
  const on = (id: string, extra: Record<string, unknown> = {}) => ({
    id,
    key: `kind-${n}`,
    title: "Fridge",
    tap: "fridge",
    level: "normal",
    text: "Fridge warm",
    since: 1_800_000_000,
    reminded: 0,
    ...extra,
  });
  const list = (extra: Record<string, unknown> = {}) => ({
    t: "problemsNow",
    on: [],
    over: [],
    happened: [],
    ...extra,
  });

  it("shows what's new once, reminds, and updates it at its end, through a restart of the hub", async () => {
    const id = `${boot}.1`;
    const hub = await hubUp();
    hub.send(list({ on: [on(id)] }));
    hub.send(list({ on: [on(id)] }));
    await settle();
    expect(words()).toEqual(["Fridge warm"]);
    hub.close();
    const again = await hubUp(`${boot}-later`); // the problem keeps its id
    again.send(list({ on: [on(id, { reminded: 1, text: "Still warm" })] }));
    again.send(list({ on: [on(id, { reminded: 1, text: "Still warm" })] }));
    await settle();
    again.send(list({ over: [{ id, text: "Fridge cold again" }] }));
    again.send(list({ over: [{ id, text: "Fridge cold again" }] }));
    expect(await again.nextOfType("problemsHad")).toEqual({ t: "problemsHad", ids: [] });
    await again.nextOfType("problemsHad");
    expect(await again.nextOfType("problemsHad")).toEqual({ t: "problemsHad", ids: [id] });
    await settle();
    expect(words()).toEqual(["Fridge warm", "Still warm", "Fridge cold again"]);
    expect(new Set(apple.sent.map((s) => s.collapse)).size).toBe(1);
    expect(apple.sent[2].body.aps).toMatchObject({ alert: { title: "Fridge" } });
    expect(apple.sent[2].body.aps.sound).toBeUndefined();
    again.close();
  });

  it("what it no longer has is over", async () => {
    const hub = await hubUp();
    hub.send(list({ on: [on(`${boot}.1`)] }));
    await settle();
    hub.send(list());
    await settle();
    expect(words()).toEqual(["Fridge warm", "Fridge: back to normal"]);
    hub.close();
  });

  it("one that ended and began again is a new one", async () => {
    const hub = await hubUp();
    hub.send(list({ on: [on(`${boot}.1`)] }));
    await settle();
    hub.send(list({ on: [on(`${boot}.2`, { text: "Warm again" })], over: [{ id: `${boot}.1`, text: "Cold" }] }));
    await settle();
    expect(words().sort()).toEqual(["Cold", "Fridge warm", "Warm again"]);
    expect(await query("SELECT id FROM problems WHERE over IS NULL")).toEqual([{ id: `${boot}.2` }]);
    hub.close();
  });

  it("carries on with what an older version of the hub had on", async () => {
    const hub = await hubUp();
    hub.send({ t: "problems", changes: [change(1, 1, "started")] });
    await settle();
    hub.close();
    const updated = await hubUp(`${boot}-new`);
    updated.send(list({ on: [on(`${boot}-new.1`)] }));
    await settle();
    updated.send(list({ over: [{ id: `${boot}-new.1`, text: "Cold" }] }));
    await settle();
    expect(words()).toEqual(["Fridge warm", "Cold"]);
    expect(apple.sent[1].collapse).toBe(apple.sent[0].collapse);
    updated.close();
  });

  it("each crash is told once, and isn't on afterwards", async () => {
    const hub = await hubUp();
    const crash = (i: number) => ({ ...on(`${boot}.${i}`, { text: `Crash ${i}` }), at: 1_800_000_000 });
    hub.send(list({ happened: [crash(1)] }));
    hub.send(list({ happened: [crash(1)] })); // it hadn't heard the server has it
    await settle();
    hub.send(list({ happened: [crash(2)] }));
    await settle();
    expect(words()).toEqual(["Crash 1", "Crash 2"]);
    expect(await query("SELECT id FROM problems WHERE over IS NULL")).toEqual([]);
    expect(await badge()).toBe(2);
    hub.close();
  });

  it("a crash Apple turned away is tried again", async () => {
    apple.answer[TOKEN] = 503;
    const hub = await hubUp();
    hub.send(list({ happened: [{ ...on(`${boot}.1`, { text: "Crash" }), at: 1_800_000_000 }] }));
    await settle();
    apple.answer[TOKEN] = 200;
    await ring("deliver");
    expect(words()).toEqual(["Crash", "Crash"]);
    hub.close();
  });

  it("a phone that showed it over Bluetooth, before the hub restarted, isn't told again", async () => {
    const id = `${boot}.1`;
    const hub = await hubUp(`${boot}-later`);
    hub.send({ t: "told", items: [{ id, install: phone }] });
    hub.send(list({ on: [on(id)] }));
    await settle();
    expect(words()).toEqual([]);
    hub.send(list({ over: [{ id, text: "Cold" }] }));
    await settle();
    expect(words()).toEqual(["Cold"]);
    hub.close();
  });
});

it("carries on with what was on before these tables: the phone that was told gets its end", async () => {
  await query(`CREATE TABLE episodes (boot TEXT, episode INTEGER, key TEXT, collapse TEXT, open INTEGER, notified INTEGER,
    startedAt INTEGER, PRIMARY KEY (boot, episode))`);
  await query("CREATE TABLE told (collapse TEXT, install TEXT, PRIMARY KEY (collapse, install))");
  await query("CREATE TABLE toldOverBluetooth (boot TEXT, episode INTEGER, install TEXT)");
  await query("INSERT INTO episodes VALUES (?, 1, ?, 'old-name', 1, 1, 1800000000)", boot, `kind-${n}`);
  await query("INSERT INTO episodes VALUES (?, 2, 'other', 'over-already', 0, 1, 1800000000)", boot);
  await query("INSERT INTO told VALUES ('old-name', ?), ('over-already', ?)", phone, phone);
  await runInDurableObject(van(), (v) => (v as unknown as { moveEpisodes(): void }).moveEpisodes()); // as at a start

  const hub = await hubUp();
  hub.send({ t: "problems", changes: [change(1, 1, "started")] }); // a resend: it has it
  hub.send({ t: "problems", changes: [change(2, 1, "cleared")] });
  await settle();
  expect(words()).toEqual(["Fridge cold again"]);
  expect(apple.sent[0].collapse).toBe("old-name");
  expect(await query("SELECT id FROM problems")).toHaveLength(1);
  expect(await query("SELECT name FROM sqlite_master WHERE name IN ('episodes', 'told', 'toldOverBluetooth')")).toEqual(
    [],
  );
  hub.close();
});
