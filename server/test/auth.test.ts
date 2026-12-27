import { exports } from "cloudflare:workers";
import { describe, expect, it } from "vitest";

import { APP, HUB, request, VAN } from "./helpers";

const ws = (path: string, token?: string) =>
  exports.default.fetch(`http://van${path}`, {
    headers: { Upgrade: "websocket", ...(token ? { Authorization: `Bearer ${token}` } : {}) },
  });

describe("auth", () => {
  it("refuses requests without a token or with the wrong one", async () => {
    expect((await ws("/hub")).status).toBe(401);
    expect((await ws("/hub", "nope")).status).toBe(401);
    expect((await request("/snapshot", {}, "nope")).status).toBe(401);
  });

  it("keeps the hub and app tokens separate", async () => {
    expect((await ws("/app", HUB)).status).toBe(401);
    expect((await ws("/hub", APP)).status).toBe(401);
    expect((await request("/snapshot", {}, HUB)).status).toBe(401);
  });

  it("opens the van and the logs with the van's token only", async () => {
    const lock = { method: "POST", body: JSON.stringify({ id: "a", do: "lock" }) };
    const mine = { method: "POST", body: JSON.stringify({ src: "phone", boot: "b", lines: [] }) };
    for (const token of [APP, HUB, "old-van-token"]) {
      expect((await request("/van", lock, token)).status).toBe(401);
      expect((await request("/logs", {}, token)).status).toBe(401);
    }
    expect((await request("/van", lock, VAN)).status).toBe(400); // let in, then refused
    expect((await request("/logs", {}, VAN)).status).toBe(200);
    expect((await request("/logs", mine, APP)).status).toBe(200); // the apps still send theirs
    expect((await request("/snapshot", {}, VAN)).status).toBe(401);
  });

  it("accepts the right token", async () => {
    expect((await ws("/hub", HUB)).status).toBe(101);
    expect((await request("/snapshot")).status).toBe(200);
  });

  it("returns 404 for anything else", async () => {
    expect((await request("/admin")).status).toBe(404);
  });
});
