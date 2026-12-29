import { beforeEach, describe, expect, it } from "vitest";

// The same three days the hub's tests add up.
import solar from "../../firmware/test/fixtures/solar-days.json";
import { APP, connect, HUB, hello, query, request, settle, VAN } from "./helpers";

// Reading back what's kept (docs/MESSAGES.md, "Server endpoints"): the server picks rows and never says what they mean.

const START = 29_600_000; // a minute since 1970
const DAY = 1440;
const keep = (rows: (number | null)[][]) =>
  Promise.all(
    rows.map((r) =>
      query("INSERT OR REPLACE INTO history (minute, row) VALUES (?, ?)", r[0] as number, JSON.stringify(r)),
    ),
  );
const get = async (path: string) => (await request(path)).json() as Promise<any>;
const spans = async (col: number, at: number[]) => (await get(`/history/spans?col=${col}&at=${at}`)).spans;

beforeEach(async () => {
  await query("DELETE FROM history");
});

describe("rows picked by the minute", () => {
  it("gives the last one up to each, no further back than the one before", async () => {
    await keep([1, 5, 9, 30].map((m) => [START + m, m]));
    const { rows } = await get(`/history?at=${[5, 8, 12, 20, 40].map((m) => START + m)}`);
    expect(rows.map((r: number[] | null) => r?.[1] ?? null)).toEqual([5, null, 9, null, 30]);
  });

  it("refuses what isn't up to 100 minutes in order", async () => {
    const hundred = Array.from({ length: 100 }, (_, i) => START + i);
    expect((await request(`/history?at=${hundred}`)).status).toBe(200);
    for (const bad of ["", "x", "5,5", "9,5", "1.5", "-3", [...hundred, START + 200].join()])
      expect((await request(`/history?at=${bad}`)).status, bad).toBe(400);
  });
});

describe("a column's lows and highs", () => {
  it("are found between each two minutes, with when they were", async () => {
    await keep([
      [START, 50, 3],
      [START + 10, 40, null],
      [START + 20, 60, 5],
      [START + DAY - 1, 45],
      [START + DAY, 90, 1], // the next day's
      [START + 2 * DAY, 1, 1], // past the end
    ]);
    const at = [START, START + DAY, START + 2 * DAY];
    expect(await spans(1, at)).toEqual([
      { n: 4, lo: 40, loAt: START + 10, hi: 60, hiAt: START + 20, sum: 195 },
      { n: 1, lo: 90, loAt: START + DAY, hi: 90, hiAt: START + DAY, sum: 90 },
    ]);
    // Null, and a row from before the column: not counted.
    expect((await spans(2, at))[0]).toEqual({ n: 2, lo: 3, loAt: START, hi: 5, hiAt: START + 20, sum: 8 });
  });

  it("keep below 0, skip a day with nothing, and say so", async () => {
    await keep([
      [START, -20],
      [START + 1, -5],
      [START + 2 * DAY + 3, 7],
    ]);
    const at = [0, 1, 2, 3].map((d) => START + d * DAY);
    const got = await spans(1, at);
    expect(got[0]).toMatchObject({ n: 2, lo: -20, hi: -5, sum: -25 });
    expect(got[1]).toEqual({ n: 0 });
    expect(got[2]).toMatchObject({ n: 1, lo: 7, hi: 7 });
  });

  it("give each day's solar as the hub adds it up, from 3 AM to 3 AM", async () => {
    await keep(solar.rows.map(([m, v]) => [START + m, 0, 0, 0, 0, v]));
    const at = [0, 1, 2, 3].map((d) => START + d * DAY + 180);
    expect((await spans(5, at)).map((s: { hi: number }) => s.hi * 10)).toEqual(solar.dayWh);
  });

  it("refuses what it can't read", async () => {
    for (const bad of [
      "",
      "?col=1",
      `?col=1&at=${START}`,
      `?at=${START},${START + 1}`,
      `?col=x&at=${START},${START + 1}`,
    ])
      expect((await request(`/history/spans${bad}`)).status, bad).toBe(400);
  });
});

describe("today's figures", () => {
  it("are the hub's latest, or nothing yet", async () => {
    await query("DELETE FROM kv WHERE key = 'day'");
    expect(await get("/day")).toEqual({});
    const hub = await connect("/hub", HUB);
    hub.send(hello("boot-day"));
    await hub.nextOfType("welcome");
    const day = { bucketMin: 30, battery: { p: [null, 98], lo: 98, hi: 99 } };
    hub.send({ t: "day", ...day });
    await settle();
    expect(await get("/day")).toEqual(day);
    hub.close();
  });
});

it("opens to the app's key alone", async () => {
  for (const path of ["/day", `/history?at=${START}`, `/history/spans?col=1&at=${START},${START + 1}`]) {
    expect((await request(path, {}, APP)).status, path).toBe(200);
    for (const key of [HUB, VAN]) expect((await request(path, {}, key)).status, path).toBe(401);
  }
});
