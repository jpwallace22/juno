import { describe, expect, it } from "vitest";

// The same examples the hub's and Juno's tests read.
import fan from "../../firmware/test/fixtures/fan.json";
import { APP, connect, HUB, hello, request, settle } from "./helpers";

async function pair() {
  const hub = await connect("/hub", HUB);
  hub.send(hello());
  await hub.nextOfType("welcome");
  const app = await connect("/app", APP);
  await app.nextOfType("state");
  return { hub, app };
}

describe("the roof fan", () => {
  it("passes each fan command to the hub exactly as sent", async () => {
    const { hub, app } = await pair();
    for (const [id, command] of Object.entries(fan.commands)) {
      app.send({ t: "cmd", id, fan: command });
      expect(await hub.nextOfType("cmd")).toEqual({ t: "cmd", id, fan: command });
    }
    app.close();
    hub.close();
    await settle();
  });

  it("POST /cmd: the watch's fan command", async () => {
    const { hub, app } = await pair();
    const reply = await request("/cmd", { method: "POST", body: JSON.stringify({ id: "w1", fan: fan.commands.auto }) });
    expect(await hub.nextOfType("cmd")).toEqual({ t: "cmd", id: "w1", fan: fan.commands.auto });
    expect(await reply.json()).toEqual({ t: "sent", id: "w1" });
    for (const nothing of [{}, { fan: null }, { fan: "on" }])
      expect((await request("/cmd", { method: "POST", body: JSON.stringify({ id: "w2", ...nothing }) })).status).toBe(
        400,
      );
    app.close();
    hub.close();
    await settle();
  });

  it("says the van is offline rather than keeping a fan command for later", async () => {
    const app = await connect("/app", APP);
    await app.nextOfType("state");
    app.send({ t: "cmd", id: "f1", fan: fan.commands.speed });
    expect(await app.nextOfType("refused")).toMatchObject({ id: "f1", why: "van-offline" });
    const res = await request("/cmd", { method: "POST", body: JSON.stringify({ id: "f3", fan: fan.commands.lid }) });
    expect(await res.json()).toMatchObject({ t: "refused", id: "f3", why: "van-offline" });
    app.close();
  });

  it("carries the fan's card, its history and its day graph unchanged", async () => {
    const { hub, app } = await pair();
    hub.send({ t: "snap", at: 1_770_000_000, s: { fan: fan.snapshot } });
    expect((await app.nextOfType("snap")).s).toEqual({ fan: fan.snapshot });
    const day = { t: "day", bucketMin: 30, fan: { p: [null, 0, 1.7], lo: 0, hi: 5 } };
    hub.send(day);
    expect(await app.nextOfType("day")).toMatchObject(day);
    const older = [fan.row[0] - 1, ...fan.row.slice(1, 14)]; // from before the fan
    hub.send({ t: "hist", rows: [older, fan.row] });
    await settle();
    const { rows } = (await (await request(`/history?since=${fan.row[0] - 2}`)).json()) as { rows: number[][] };
    expect(rows).toEqual([older, fan.row]);
    app.close();
    hub.close();
    await settle();
  });

  it("names the fan in its log of commands", async () => {
    const { hub, app } = await pair();
    app.send({ t: "cmd", id: "f9", fan: fan.commands.timer });
    await hub.nextOfType("cmd");
    const { lines } = (await (await request("/logs")).json()) as { lines: { text: string }[] };
    expect(lines.map((l) => l.text)).toContain('cmd f9: fan {"timer":45} from the phone, to the hub');
    app.close();
    hub.close();
    await settle();
  });
});
