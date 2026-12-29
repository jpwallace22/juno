import { beforeEach, describe, expect, it } from "vitest";
import examples from "../../firmware/test/fixtures/settings.json";
import { combine, edited, type Kept } from "../src/settings";
import { APP, connect, HUB, hello, query, request, settle } from "./helpers";

describe("combining the hub's copy and the server's (the hub's tests read the same examples)", () => {
  for (const e of examples.combine)
    it(e.name, () => {
      const [hub, server, result] = [e.hub, e.server, e.result] as unknown as Kept[];
      expect(combine(hub, server, e.now)).toEqual(result);
      // The other end gets the result and combines it with what it has: the same, however often.
      const later = e.now + 50;
      expect(combine(hub, result, later)).toEqual(result);
      expect(combine(result, server, later)).toEqual(result);
      expect(combine(result, result, later)).toEqual(result);
    });
  for (const e of examples.edit)
    it(`an edit ${e.name}`, () => {
      expect(edited(e.from as unknown as Kept, e.change, e.now)).toEqual(e.result);
    });
});

describe("a hub that keeps the times", () => {
  beforeEach(async () => {
    await query("DELETE FROM kv WHERE key = 'settings'");
  });
  const now = () => Math.floor(Date.now() / 1000);
  const put = (change: unknown) => request("/settings", { method: "PUT", body: JSON.stringify(change) });
  async function hubUp(can: string[] | undefined, cfg = 0) {
    const hub = await connect("/hub", HUB);
    hub.send({ ...hello("boot-s", cfg), can });
    expect(await hub.nextOfType("welcome")).toMatchObject({ can: ["settingsAt", "problemsNow"] });
    return hub;
  }

  it("changes made on both sides while it was away both stand", async () => {
    await put({ tz: "B" });
    const hub = await hubUp(["settingsAt"]);
    expect(await hub.quiet()).toBe(true); // it says what it has first
    const app = await connect("/app", APP);
    hub.send({ t: "settings", v: 3, keep: false, times: { keep: now() - 60 }, timesV: 3 });
    const got = await hub.nextOfType("settings");
    expect(got).toMatchObject({ v: 4, timesV: 4, keep: false, tz: "B" });
    await app.nextOfType("settings"); // on connecting
    expect(await app.nextOfType("settings")).toMatchObject({ v: 4, keep: false, tz: "B" });
    hub.send(got); // the hub's answer
    expect(await hub.quiet()).toBe(true);
    app.close();
    hub.close();
    await settle();
  });

  it("an edit reaches it with its time, and one switch leaves the others alone", async () => {
    const hub = await hubUp(["settingsAt"]);
    hub.send({ t: "settings", v: 2, notify: { a: false }, times: { "notify/a": 100 }, timesV: 2 });
    await settle();
    expect(await (await put({ notifySet: { b: false } })).json()).toEqual({ v: 3 });
    const got = await hub.nextOfType("settings");
    expect(got).toMatchObject({ v: 3, timesV: 3, notify: { a: false, b: false } });
    expect(got.times["notify/a"]).toBe(100);
    expect(got.times["notify/b"]).toBeGreaterThan(now() - 10);
    hub.close();
    await settle();
  });

  it("an older hub isn't given times it wouldn't keep right", async () => {
    await put({ tz: "B" });
    const hub = await hubUp(undefined);
    expect(await hub.nextOfType("settings")).toEqual({ t: "settings", v: 1, tz: "B" });
    await put({ notifySet: { a: false } });
    expect(await hub.nextOfType("settings")).toEqual({ t: "settings", v: 2, tz: "B", notify: { a: false } });
    hub.close();
    await settle();
  });

  it("refuses an edit that isn't an object", async () => {
    expect((await put(null)).status).toBe(400);
  });
});
