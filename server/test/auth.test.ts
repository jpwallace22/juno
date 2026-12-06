import { exports } from "cloudflare:workers";
import { describe, expect, it } from "vitest";

import { APP, HUB, request } from "./helpers";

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

  it("accepts the right token", async () => {
    expect((await ws("/hub", HUB)).status).toBe(101);
    expect((await request("/snapshot")).status).toBe(200);
  });

  it("returns 404 for anything else", async () => {
    expect((await request("/admin")).status).toBe(404);
  });
});
