import { env } from "cloudflare:workers";
import { runDurableObjectAlarm } from "cloudflare:test";
import { describe, expect, it } from "vitest";

import { APP, HUB, connect, hello, request, settle } from "./helpers";

const van = () => env.VAN.get(env.VAN.idFromName("van"));
const snapshot = { battery: { soc: 98, v: 13.6, a: 11.8, age: 3 }, heater: { state: 0, on: false, age: 4 } };

describe("relay between hub and Juno", () => {
  it("tells Juno the van is offline before the hub has ever connected", async () => {
    const app = await connect("/app", APP);
    const state = await app.nextOfType("state");
    expect(state).toMatchObject({ snapshot: null, lastSeen: null, hubOnline: false });

    app.send({ t: "cmd", id: "c1", heater: { on: true } });
    expect(await app.nextOfType("ack")).toMatchObject({ id: "c1", ok: false, why: "van-offline" });
    app.close();
  });

  it("passes snapshots, commands and acks through, and switches live on and off", async () => {
    const hub = await connect("/hub", HUB);
    hub.send(hello());
    expect(await hub.nextOfType("welcome")).toMatchObject({ histUpTo: 0, eventsUpTo: 0, cfg: 0 });

    // Heartbeat while nobody is watching is stored for /snapshot.
    hub.send({ t: "beat", at: 1_765_000_000, s: snapshot, h: { heapLowKB: 140 } });
    await settle();
    const body = (await (await request("/snapshot")).json()) as Record<string, unknown>;
    expect(body).toMatchObject({ snapshot, at: 1_765_000_000, hubOnline: true, health: { heapLowKB: 140 } });
    expect(body.lastSeen).toEqual(expect.any(Number));

    // Juno opens: gets the stored state, and the hub is told to go live.
    const app = await connect("/app", APP);
    expect(await app.nextOfType("state")).toMatchObject({ snapshot, hubOnline: true, health: { heapLowKB: 140 } });
    expect(await hub.nextOfType("live")).toMatchObject({ on: true });

    // Live snapshots reach Juno.
    hub.send({ t: "snap", at: 1_765_000_005, s: { ...snapshot, battery: { soc: 97 } }, h: { heapLowKB: 139 } });
    expect(await app.nextOfType("snap")).toMatchObject({
      at: 1_765_000_005,
      s: { battery: { soc: 97 } },
      h: { heapLowKB: 139 },
    });

    // A command reaches the hub exactly as sent; the hub's ack reaches Juno.
    const cmd = { on: true, thermostat: true, temp: 68 };
    app.send({ t: "cmd", id: "c42", heater: cmd });
    expect(await hub.nextOfType("cmd")).toEqual({ t: "cmd", id: "c42", heater: cmd });
    hub.send({ t: "ack", id: "c42", ok: true, heater: { state: 1, on: true } });
    expect(await app.nextOfType("ack")).toMatchObject({ id: "c42", ok: true, heater: { on: true } });

    // Juno closes: after the delay, the hub is told to stop the live stream.
    app.close();
    await settle();
    expect(await runDurableObjectAlarm(van())).toBe(true);
    expect(await hub.nextOfType("live")).toMatchObject({ on: false });
    hub.close();
  });

  it("POST /cmd: passes a heater command to the hub and answers with its ack", async () => {
    const hub = await connect("/hub", HUB);
    hub.send(hello());
    await hub.nextOfType("welcome");

    const reply = request("/cmd", { method: "POST", body: JSON.stringify({ id: "w1", heater: { temp: 150 } }) });
    expect(await hub.nextOfType("cmd")).toEqual({ t: "cmd", id: "w1", heater: { temp: 150 } }); // as sent: no limits
    hub.send({ t: "ack", id: "w1", ok: true, heater: { state: 0, on: false, set: 150 } });
    expect(await (await reply).json()).toMatchObject({ id: "w1", ok: true, heater: { set: 150 } });

    expect((await request("/cmd", { method: "POST", body: "nope" })).status).toBe(400);
    expect((await request("/cmd", { method: "POST", body: JSON.stringify({ id: "w2" }) })).status).toBe(400);
    hub.close();
    await settle();
  });

  it("keeps the hub's settings, passes them to Juno, and merges edits into them", async () => {
    const hub = await connect("/hub", HUB);
    hub.send(hello());
    await hub.nextOfType("welcome");
    hub.send({ t: "settings", v: 4, propaneFullMM: 231, alertsReadAt: 1_765_000_000 });
    await settle();

    // Juno opening gets them; an edit merges (keeps propaneFullMM) and goes to the hub.
    const app = await connect("/app", APP);
    await app.nextOfType("state");
    expect(await app.nextOfType("settings")).toMatchObject({ v: 4, propaneFullMM: 231, alertsReadAt: 1_765_000_000 });
    const res = await request("/settings", { method: "PUT", body: JSON.stringify({ alertsReadAt: 1_765_000_500 }) });
    expect(await res.json()).toEqual({ v: 5 });
    expect(await hub.nextOfType("settings")).toMatchObject({ v: 5, propaneFullMM: 231, alertsReadAt: 1_765_000_500 });

    // An older copy from the hub doesn't replace a newer one waiting for it.
    hub.send({ t: "settings", v: 3, propaneFullMM: 999 });
    hub.send({ t: "settings", v: 5, propaneFullMM: 231, alertsReadAt: 1_765_000_500 });
    expect(await app.nextOfType("settings")).toMatchObject({ v: 5, alertsReadAt: 1_765_000_500 });
    app.close();
    hub.close();
    await settle();
  });

  it("POST /cmd: says the van is offline when the hub isn't connected", async () => {
    const res = await request("/cmd", { method: "POST", body: JSON.stringify({ id: "w3", heater: { on: true } }) });
    expect(await res.json()).toMatchObject({ id: "w3", ok: false, why: "van-offline" });
  });

  it("tells Juno when the hub drops, and a reconnecting hub replaces the old socket", async () => {
    const app = await connect("/app", APP);
    await app.nextOfType("state");
    const hub1 = await connect("/hub", HUB);
    hub1.send(hello("boot-a"));
    expect(await app.nextOfType("hub")).toMatchObject({ online: true });

    const hub2 = await connect("/hub", HUB); // e.g. after a Starlink handover
    hub2.send(hello("boot-a"));
    await hub2.nextOfType("welcome");
    // The old socket being replaced must not show Juno a false "offline".
    expect(await app.nextOfType("hub")).toMatchObject({ online: true });
    app.send({ t: "cmd", id: "c7", heater: { on: false } });
    expect(await hub2.nextOfType("cmd")).toMatchObject({ id: "c7" });

    hub2.close();
    expect(await app.nextOfType("hub")).toMatchObject({ online: false });
    app.close();
  });
});
