import { describe, expect, it } from "vitest";
import { APP, connect, HUB, hello, request, settle } from "./helpers";

type Line = { at: number; src: string; lvl: string; text: string };
const logs = async () => ((await (await request("/logs?since=0")).json()) as { lines: Line[] }).lines;
const idFor = (start: string) => `${start}-0E1D-4586-9787-30944A426A07`; // as the apps make them
const about = async (id: string) => (await logs()).filter((l) => l.text.startsWith(`cmd ${id}: `));

describe("following one command by its id", () => {
  it("names it when it goes to the hub and when the answer comes back", async () => {
    const hub = await connect("/hub", HUB);
    hub.send(hello());
    await hub.nextOfType("welcome");
    const juno = await connect("/app", APP);
    juno.send({ t: "cmd", id: idFor("3FA9C1D2"), heater: { temp: 70 } });
    await hub.nextOfType("cmd");
    hub.send({ t: "ack", id: idFor("3FA9C1D2"), ok: false, why: "heater-not-responding" });
    await juno.nextOfType("ack");
    expect((await about("3fa9c1d2")).map((l) => [l.lvl, l.text])).toEqual([
      ["info", 'cmd 3fa9c1d2: heater {"temp":70} from the phone, to the hub'],
      ["warn", "cmd 3fa9c1d2: the hub answered: heater-not-responding"],
    ]);
    juno.close();
    hub.close();
    await settle();
  });

  it("the watch's too, and when the van is offline", async () => {
    const res = await request("/cmd", {
      method: "POST",
      body: JSON.stringify({ id: idFor("AAAA0001"), fan: { speed: 6 } }),
    });
    expect(((await res.json()) as { why: string }).why).toBe("van-offline");
    expect((await about("aaaa0001")).map((l) => [l.lvl, l.text])).toEqual([
      ["warn", 'cmd aaaa0001: fan {"speed":6} from the watch: the hub is offline'],
    ]);
  });

  it("logs a command it can't read", async () => {
    const juno = await connect("/app", APP);
    juno.send({ t: "cmd", id: idFor("AAAA0002") });
    await settle();
    expect((await about("aaaa0002")).map((l) => [l.lvl, l.text])).toEqual([
      ["warn", "cmd aaaa0002: from the phone, with no heater or fan in it: dropped"],
    ]);
    juno.close();
    await settle();
  });
});

describe("the apps' own log lines", () => {
  const post = (body: unknown) => request("/logs", { method: "POST", body: JSON.stringify(body) });

  it("keeps each once, with the app they came from, and says how far it has", async () => {
    const at = Math.floor(Date.now() / 1000) - 60;
    const batch = {
      src: "phone",
      boot: "queue-1",
      lines: [
        [1, at, "info", "cmd 3fa9c1d2: sent over Bluetooth"],
        [2, at + 1, "warn", "hub: connection lost"],
      ],
    };
    expect(await (await post(batch)).json()).toEqual({ upTo: 2 });
    expect(await (await post(batch)).json()).toEqual({ upTo: 2 }); // the answer got lost, so it's sent again
    expect((await logs()).filter((l) => l.src === "phone")).toMatchObject([
      { at, lvl: "info", text: "cmd 3fa9c1d2: sent over Bluetooth" },
      { at: at + 1, lvl: "warn", text: "hub: connection lost" },
    ]);
  });

  it("refuses what isn't an app's lines", async () => {
    for (const bad of [{}, { src: "hub", boot: "b", lines: [] }, { src: "phone", boot: "", lines: [] }])
      expect((await post(bad)).status).toBe(400);
    expect((await request("/logs", { method: "POST", body: "not json" })).status).toBe(400);
  });

  it("doesn't let an app's wrong clock put a line in the future", async () => {
    await post({ src: "watch", boot: "queue-2", lines: [[1, 4_000_000_000, "error", "x"]] });
    const line = (await logs()).find((l) => l.src === "watch");
    expect(line?.at).toBeLessThanOrEqual(Math.floor(Date.now() / 1000) + 1);
  });
});
