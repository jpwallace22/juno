import { env } from "cloudflare:workers";
import { afterEach, beforeEach, describe, expect, it } from "vitest";

import { outcome, pushConfig, pushRequest, signToken } from "../src/push";
import { APP, connect, HUB, hello, request, settle } from "./helpers";

const cfg = pushConfig(env as unknown as Record<string, unknown>)!;
const TOKEN_A = "a".repeat(64),
  TOKEN_B = "b".repeat(64);

const b64urlDecode = (s: string) =>
  Uint8Array.from(atob(s.replace(/-/g, "+").replace(/_/g, "/") + "===".slice((s.length + 3) % 4)), (c) =>
    c.charCodeAt(0),
  );

describe("push: the pure parts", () => {
  it("signs Apple's token with the key (ES256), verifiable with its public half", async () => {
    const jwt = await signToken(cfg, 1_800_000_000);
    const [h, c, sig] = jwt.split(".");
    expect(JSON.parse(new TextDecoder().decode(b64urlDecode(h)))).toEqual({ alg: "ES256", kid: "TESTKEY123" });
    expect(JSON.parse(new TextDecoder().decode(b64urlDecode(c)))).toEqual({ iss: "TESTTEAM12", iat: 1_800_000_000 });
    const der = Uint8Array.from(atob(cfg.keyPem.replace(/-----[^-]+-----/g, "").replace(/\s+/g, "")), (x) =>
      x.charCodeAt(0),
    );
    const priv = await crypto.subtle.importKey("pkcs8", der, { name: "ECDSA", namedCurve: "P-256" }, true, ["sign"]);
    const jwk = (await crypto.subtle.exportKey("jwk", priv)) as JsonWebKey;
    const pub = await crypto.subtle.importKey(
      "jwk",
      { kty: jwk.kty, crv: jwk.crv, x: jwk.x, y: jwk.y },
      { name: "ECDSA", namedCurve: "P-256" },
      false,
      ["verify"],
    );
    const ok = await crypto.subtle.verify(
      { name: "ECDSA", hash: "SHA-256" },
      pub,
      b64urlDecode(sig),
      new TextEncoder().encode(`${h}.${c}`),
    );
    expect(ok).toBe(true);
  });

  it("maps levels to Apple's interruption levels; updates are quiet", () => {
    const n = {
      title: "Fridge",
      body: "Fridge warm",
      level: "normal" as const,
      tap: "fridge",
      key: "fridge-warm",
      collapse: "c1",
    };
    const body = (r: ReturnType<typeof pushRequest>) => JSON.parse(r.init.body as string);
    const normal = pushRequest(cfg, "sandbox", TOKEN_A, { ...n, badge: 2 }, "jwt");
    expect(normal.url).toBe(`https://apns.test/3/device/${TOKEN_A}`);
    expect(normal.init.headers).toMatchObject({
      "apns-collapse-id": "c1",
      "apns-topic": "com.example.juno",
      "apns-priority": "10",
    });
    expect(body(normal)).toMatchObject({
      aps: { "interruption-level": "active", sound: "default", badge: 2 },
      tap: "fridge",
    });
    expect(
      body(pushRequest(cfg, "sandbox", TOKEN_A, { ...n, level: "timeSensitive" }, "jwt")).aps["interruption-level"],
    ).toBe("time-sensitive");
    const silent = body(pushRequest(cfg, "sandbox", TOKEN_A, { ...n, level: "silent" }, "jwt"));
    expect(silent.aps["interruption-level"]).toBe("passive");
    expect(silent.aps.sound).toBeUndefined();
    const update = pushRequest(cfg, "sandbox", TOKEN_A, { ...n, quiet: true }, "jwt");
    expect(body(update).aps.sound).toBeUndefined();
    expect(body(update).aps.badge).toBeUndefined();
    expect(update.init.headers["apns-priority"]).toBe("5");
  });

  it("reads Apple's answers: delivered, phone gone, failed", () => {
    expect(outcome(200, "")).toEqual({ kind: "ok" });
    expect(outcome(410, '{"reason":"Unregistered"}')).toEqual({ kind: "gone", reason: "Unregistered" });
    expect(outcome(400, '{"reason":"BadDeviceToken"}')).toEqual({ kind: "gone", reason: "BadDeviceToken" });
    expect(outcome(403, '{"reason":"InvalidProviderToken"}')).toEqual({
      kind: "failed",
      reason: "InvalidProviderToken",
    });
  });
});

describe("push: hub to phones, against a fake Apple", () => {
  // Every request to the fake Apple, and what it answers per phone.
  let sent: { token: string; collapse: string; body: Record<string, any> }[] = [];
  let answer: Record<string, number> = {};
  const realFetch = globalThis.fetch;
  beforeEach(() => {
    sent = [];
    answer = {};
    globalThis.fetch = (async (input: RequestInfo | URL, init?: RequestInit) => {
      const url = String(input instanceof Request ? input.url : input);
      if (!url.startsWith("https://apns.test/")) return realFetch(input, init);
      const token = url.split("/").pop()!;
      const headers = init?.headers as Record<string, string>;
      sent.push({ token, collapse: headers["apns-collapse-id"], body: JSON.parse(init?.body as string) });
      const status = answer[token] ?? 200;
      return new Response(status === 200 ? "" : '{"reason":"Unregistered"}', { status });
    }) as typeof fetch;
  });
  afterEach(() => {
    globalThis.fetch = realFetch;
  });

  const register = (install: string, token: string) =>
    request("/devices", { method: "POST", body: JSON.stringify({ install, token, env: "sandbox" }) });
  const change = (id: number, episode: number, type: string, extra: Record<string, unknown> = {}) => ({
    id,
    episode,
    type,
    key: "fridge-warm",
    title: "Fridge",
    tap: "fridge",
    level: "normal",
    text: type === "cleared" ? "Fridge cold again: 38 °F" : "Fridge warm: 42.1 °F for 30 min",
    at: 1_800_000_000,
    ...extra,
  });

  it("notifies every phone once, updates the same notification when it clears, and counts badges per phone", async () => {
    expect((await register("phone-one", TOKEN_A)).status).toBe(200);
    expect((await register("phone-two", TOKEN_B)).status).toBe(200);
    const hub = await connect("/hub", HUB);
    hub.send(hello("boot-p1"));
    expect(await hub.nextOfType("welcome")).toMatchObject({ problemsUpTo: 0 });

    hub.send({ t: "problems", changes: [change(1, 1, "started")] });
    hub.send({ t: "problems", changes: [change(1, 1, "started")] }); // a resend: never twice
    await settle();
    expect(sent.map((s) => s.token).sort()).toEqual([TOKEN_A, TOKEN_B]);
    expect(sent[0].body).toMatchObject({
      aps: { alert: { title: "Fridge", body: "Fridge warm: 42.1 °F for 30 min" }, badge: 1 },
      tap: "fridge",
    });
    const collapse = sent[0].collapse;

    sent = [];
    hub.send({ t: "problems", changes: [change(2, 1, "cleared")] });
    await settle();
    expect(sent).toHaveLength(2);
    expect(sent.every((s) => s.collapse === collapse && s.body.aps.badge === undefined && !s.body.aps.sound)).toBe(
      true,
    );

    // Opening Juno on phone one: only its badge resets.
    await request("/devices/seen", { method: "POST", body: JSON.stringify({ install: "phone-one" }) });
    sent = [];
    hub.send({ t: "problems", changes: [change(3, 2, "started")] });
    await settle();
    const badge = Object.fromEntries(sent.map((s) => [s.token, s.body.aps.badge]));
    expect(badge).toEqual({ [TOKEN_A]: 1, [TOKEN_B]: 2 });

    hub.close();
    const again = await connect("/hub", HUB);
    again.send(hello("boot-p1"));
    expect(await again.nextOfType("welcome")).toMatchObject({ problemsUpTo: 3 });
    again.close();
  });

  it("doesn't notify again for a problem still open across a hub restart", async () => {
    await register("phone-three", TOKEN_A);
    const hub = await connect("/hub", HUB);
    hub.send(hello("boot-r1"));
    await hub.nextOfType("welcome");
    hub.send({ t: "problems", changes: [change(1, 1, "started", { key: "van-cold", title: "Van" })] });
    await settle();
    const first = sent.filter((s) => s.body.key === "van-cold");
    expect(first.length).toBeGreaterThan(0);
    hub.close();

    sent = [];
    const after = await connect("/hub", HUB);
    after.send(hello("boot-r2")); // restarted: the problem is found again, as a new episode
    await after.nextOfType("welcome");
    after.send({ t: "problems", changes: [change(1, 1, "started", { key: "van-cold", title: "Van" })] });
    await settle();
    expect(sent.filter((s) => s.body.key === "van-cold")).toHaveLength(0);
    after.send({ t: "problems", changes: [change(2, 1, "cleared", { key: "van-cold", title: "Van" })] });
    await settle();
    const clears = sent.filter((s) => s.body.key === "van-cold");
    expect(clears.length).toBeGreaterThan(0);
    expect(clears[0].collapse).toBe(first[0].collapse); // updates the original notification
    after.close();
  });

  it("says when a late problem happened, respects a switched-off notification, and drops phones Apple says are gone", async () => {
    await register("phone-gone", "c".repeat(64));
    answer["c".repeat(64)] = 410;
    const hub = await connect("/hub", HUB);
    hub.send(hello("boot-l1"));
    await hub.nextOfType("welcome");
    hub.send({
      t: "problems",
      changes: [
        change(1, 1, "started", {
          key: "air-bad",
          title: "Air",
          text: "Air bad: 2140 ppm for 10 min",
          late: "2:49 PM",
        }),
      ],
    });
    await settle();
    expect(sent.find((s) => s.body.key === "air-bad")?.body.aps.alert.body).toBe(
      "Air bad: 2140 ppm for 10 min (at 2:49 PM)",
    );
    expect(sent.some((s) => s.token === "c".repeat(64))).toBe(true);

    sent = [];
    await request("/settings", { method: "PUT", body: JSON.stringify({ notify: { "propane-low": false } }) });
    hub.send({ t: "problems", changes: [change(2, 2, "started", { key: "propane-low", title: "Propane" })] });
    await settle();
    expect(sent.filter((s) => s.body.key === "propane-low")).toHaveLength(0);
    expect(sent.some((s) => s.token === "c".repeat(64))).toBe(false); // the gone phone was removed
    hub.close();
  });

  it("sends a test notification to every phone, and publishes the hub's catalogue", async () => {
    await register("phone-test", TOKEN_B);
    const res = await request("/notify/test", { method: "POST" });
    expect(((await res.json()) as { sent: number }).sent).toBeGreaterThan(0);
    expect(sent.some((s) => s.body.aps.alert.body === "Test notification from Juno")).toBe(true);

    const hub = await connect("/hub", HUB);
    hub.send(hello("boot-k1"));
    await hub.nextOfType("welcome");
    hub.send({ t: "problemKinds", kinds: [{ key: "fridge-warm", title: "Fridge", level: "normal", tap: "fridge" }] });
    await settle();
    const p = (await (await request("/problems")).json()) as { kinds: { key: string }[] };
    expect(p.kinds.map((k) => k.key)).toContain("fridge-warm");
    const app = await connect("/app", APP);
    expect(await app.nextOfType("problemKinds")).toMatchObject({ kinds: [{ key: "fridge-warm" }] });
    app.close();
    sent = [];
    hub.send({ t: "notifyTest" }); // the hub screen's button
    await settle();
    expect(sent.some((s) => s.body.aps.alert.body === "Test notification from Juno")).toBe(true);
    hub.close();
  });

  it("skips a phone already told over Bluetooth, and still updates it when the problem clears", async () => {
    await register("phone-ble", "d".repeat(64));
    await register("phone-other", "e".repeat(64));
    const hub = await connect("/hub", HUB);
    hub.send(hello("boot-b1"));
    await hub.nextOfType("welcome");
    // Starlink was off: the phone showed episode 1 itself; now the hub catches the server up.
    hub.send({ t: "told", items: [{ episode: 1, install: "phone-ble" }] });
    hub.send({ t: "problems", changes: [change(1, 1, "started", { key: "fridge-warm-ble" })] });
    await settle();
    const started = sent.filter((s) => s.body.key === "fridge-warm-ble").map((s) => s.token);
    expect(started).toContain("e".repeat(64));
    expect(started).not.toContain("d".repeat(64));
    sent = [];
    hub.send({ t: "problems", changes: [change(2, 1, "cleared", { key: "fridge-warm-ble" })] });
    await settle();
    const cleared = sent.filter((s) => s.body.key === "fridge-warm-ble").map((s) => s.token);
    expect(cleared).toEqual(expect.arrayContaining(["d".repeat(64), "e".repeat(64)])); // the Bluetooth one too
    expect(sent[0].collapse).toBe("fridge-warm-ble.boot-b1.1"); // the name the phone gave its own
    hub.close();
  });

  it("refuses a malformed registration", async () => {
    expect(
      (await request("/devices", { method: "POST", body: JSON.stringify({ install: "x", token: "not hex" }) })).status,
    ).toBe(400);
  });
});
