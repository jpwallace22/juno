import { describe, expect, it } from "vitest";

import { APP, connect, HUB, hello, request, ring, settle } from "./helpers";

const row = (minute: number, soc: number) => [minute, soc, 1360, 118, 212, 64, 365, 131, 72, 0, 1, 0, 46];

describe("history and settings", () => {
  it("stores backfilled history and reports how far it has, so the hub only sends what's missing", async () => {
    const hub = await connect("/hub", HUB);
    hub.send(hello("boot-1"));
    expect(await hub.nextOfType("welcome")).toMatchObject({ histUpTo: 0 });

    const start = 29_400_000; // minutes since 1970
    hub.send({ t: "hist", rows: Array.from({ length: 120 }, (_, i) => row(start + i, 90 - (i % 10))) });
    hub.send({ t: "hist", rows: [row(start + 119, 55)] }); // a resend overwrites, never duplicates
    await settle();

    const all = (await (await request(`/history?since=0`)).json()) as { rows: number[][] };
    expect(all.rows).toHaveLength(120);
    expect(all.rows[119]).toEqual(row(start + 119, 55));
    const recent = (await (await request(`/history?since=${start + 99}`)).json()) as { rows: number[][] };
    expect(recent.rows.map((r) => r[0])).toEqual(Array.from({ length: 20 }, (_, i) => start + 100 + i));

    hub.close();
    const again = await connect("/hub", HUB);
    again.send(hello("boot-1"));
    expect(await again.nextOfType("welcome")).toMatchObject({ histUpTo: start + 119 });
    again.close();
  });

  it("pages history back to a hub that restarted", async () => {
    const hub = await connect("/hub", HUB);
    hub.send(hello("boot-1"));
    await hub.nextOfType("welcome");
    const start = 29_450_000; // between the other tests' minutes (they share storage, pruned by the newest)
    hub.send({ t: "hist", rows: Array.from({ length: 300 }, (_, i) => row(start + i, 80)) });
    await settle();

    // After start + 9 and before start + 260: 250 rows, so a page of 240 and then the last 10.
    hub.send({ t: "histReq", after: start + 9, before: start + 260 });
    const first = (await hub.nextOfType("history")) as { rows: number[][]; more: boolean };
    expect(first.rows).toHaveLength(240);
    expect(first.rows[0][0]).toBe(start + 10);
    expect(first.more).toBe(true);
    hub.send({ t: "histReq", after: first.rows[239][0], before: start + 260 });
    const second = (await hub.nextOfType("history")) as { rows: number[][]; more: boolean };
    expect(second.rows.map((r) => r[0])).toEqual(Array.from({ length: 10 }, (_, i) => start + 250 + i));
    expect(second.more).toBe(false);
    hub.close();
  });

  it("keeps the hub's day series and gives it to each Juno, now and on connect", async () => {
    const hub = await connect("/hub", HUB);
    hub.send(hello("boot-1"));
    await hub.nextOfType("welcome");
    const app = await connect("/app", APP);
    const day = { bucketMin: 30, battery: { p: [null, 98, 99], lo: 98, hi: 99 } };
    hub.send({ t: "day", ...day });
    expect(await app.nextOfType("day")).toMatchObject(day);
    app.close();
    const later = await connect("/app", APP);
    expect(await later.nextOfType("day")).toMatchObject(day);
    later.close();
    hub.close();
  });

  it("keeps the hub's log lines once each, with the server's own, and says how far it has", async () => {
    const hub = await connect("/hub", HUB);
    hub.send(hello("boot-log"));
    expect(await hub.nextOfType("welcome")).toMatchObject({ logsUpTo: 0 });
    const at = Math.floor(Date.now() / 1000);
    hub.send({
      t: "log",
      lines: [
        [1, at - 5, "info", "server: connected"],
        [2, at - 4, "warn", "dish: unreachable"],
      ],
    });
    hub.send({ t: "log", lines: [[2, at - 4, "warn", "dish: unreachable"]] }); // a resend: kept once
    await settle();
    const { lines } = (await (await request(`/logs?since=${at - 60}`)).json()) as {
      lines: { src: string; lvl: string; text: string }[];
    };
    const fromHub = lines.filter((l) => l.src === "hub");
    expect(fromHub.map((l) => l.text)).toEqual(["server: connected", "dish: unreachable"]);
    expect(lines.some((l) => l.src === "server" && l.text.startsWith("hub: hello (boot boot-log"))).toBe(true);
    hub.close();
    const again = await connect("/hub", HUB);
    again.send(hello("boot-log"));
    expect(await again.nextOfType("welcome")).toMatchObject({ logsUpTo: 2 });
    again.close();
  });

  it("keeps a hub health sample every 5 minutes", async () => {
    const hub = await connect("/hub", HUB);
    hub.send(hello("boot-h"));
    await hub.nextOfType("welcome");
    const at = Math.floor(Date.now() / 1000);
    hub.send({ t: "beat", at, s: {}, h: { heapKB: 97 } });
    hub.send({ t: "beat", at, s: {}, h: { heapKB: 95 } }); // within 5 min: not another sample
    await settle();
    const { samples } = (await (await request(`/health/history?since=${at - 60}`)).json()) as {
      samples: { h: { heapKB: number } }[];
    };
    expect(samples.map((s) => s.h.heapKB)).toEqual([97]);
    hub.close();
  });

  it("keeps 100 days of history", async () => {
    const hub = await connect("/hub", HUB);
    hub.send(hello("boot-1"));
    await hub.nextOfType("welcome");
    const newest = 29_500_000;
    hub.send({ t: "hist", rows: [row(newest - 101 * 24 * 60, 50), row(newest - 99 * 24 * 60, 51), row(newest, 52)] });
    await settle();
    const { rows } = (await (await request("/history?since=0")).json()) as { rows: number[][] };
    expect(rows.map((r) => r[0])).not.toContain(newest - 101 * 24 * 60);
    expect(rows.map((r) => r[0])).toContain(newest - 99 * 24 * 60);
    hub.close();
  });

  it("sends settings to a connected hub, and to a hub that reconnects with an older version", async () => {
    const hub = await connect("/hub", HUB);
    hub.send(hello("boot-1", 0));
    await hub.nextOfType("welcome");

    const put = await request("/settings", {
      method: "PUT",
      body: JSON.stringify({ propaneFullMM: 251, rules: { batteryLowSoc: 20 } }),
    });
    expect(await put.json()).toEqual({ v: 1 });
    expect(await hub.nextOfType("settings")).toMatchObject({ v: 1, propaneFullMM: 251 });
    hub.close();

    const stale = await connect("/hub", HUB);
    stale.send(hello("boot-2", 0));
    await stale.nextOfType("welcome");
    expect(await stale.nextOfType("settings")).toMatchObject({ v: 1, rules: { batteryLowSoc: 20 } });
    stale.close();

    await ring("liveOff"); // an earlier test asked for the snapshot: nobody is watching any more
    const current = await connect("/hub", HUB);
    current.send(hello("boot-2", 1));
    await current.nextOfType("welcome");
    expect(await current.quiet()).toBe(true); // already up to date
    current.close();
  });
});
