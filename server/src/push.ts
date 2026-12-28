// Sending to Apple's push service (docs/NOTIFICATIONS.md). Pure parts (the sign-in token, the
// request, reading Apple's answer) are separate so they're tested directly; Van does the sending.
// Apple accepts only HTTP/2; a deployed Worker reaches it (docs/NOTIFICATIONS.md).

/// The account's push key and app, from Worker secrets/vars. Absent: push isn't set up yet.
export interface PushConfig {
  keyPem: string; // APNS_KEY: the .p8 file's text
  keyId: string; // APNS_KEY_ID
  teamId: string; // APNS_TEAM_ID
  topic: string; // APNS_TOPIC: the app's bundle id
  hostOverride?: string; // APNS_HOST: tests only
}

export function pushConfig(env: Record<string, unknown>): PushConfig | null {
  const s = (k: string) => (typeof env[k] === "string" && env[k] ? (env[k] as string) : undefined);
  const keyPem = s("APNS_KEY"),
    keyId = s("APNS_KEY_ID"),
    teamId = s("APNS_TEAM_ID"),
    topic = s("APNS_TOPIC");
  if (!keyPem || !keyId || !teamId || !topic) return null;
  return { keyPem, keyId, teamId, topic, hostOverride: s("APNS_HOST") };
}

/// One notification as Apple delivers it. Everything comes from the hub except the badge (per phone).
export interface Notice {
  title: string;
  body: string;
  level: "silent" | "normal" | "timeSensitive";
  tap: string; // what a tap opens in Juno
  key: string; // the problem kind
  collapse: string; // one per episode: a later notice with it replaces the earlier one
  badge?: number; // this phone's unseen count; absent leaves the badge as it is
  quiet?: boolean; // an update (a clear): no sound, no banner
}

export type Env = "sandbox" | "production";
export const apnsHost = (env: Env, cfg: PushConfig) =>
  cfg.hostOverride ?? (env === "production" ? "https://api.push.apple.com" : "https://api.sandbox.push.apple.com");

const b64url = (bytes: ArrayBuffer | Uint8Array) =>
  btoa(String.fromCharCode(...new Uint8Array(bytes)))
    .replace(/\+/g, "-")
    .replace(/\//g, "_")
    .replace(/=+$/, "");
const b64urlText = (s: string) => b64url(new TextEncoder().encode(s));

/// The sign-in token Apple asks for (ES256 JWT), valid up to an hour; reuse it, Apple limits how often
/// a new one can be made.
export async function signToken(cfg: PushConfig, nowS: number): Promise<string> {
  const der = Uint8Array.from(atob(cfg.keyPem.replace(/-----[^-]+-----/g, "").replace(/\s+/g, "")), (c) =>
    c.charCodeAt(0),
  );
  const key = await crypto.subtle.importKey("pkcs8", der, { name: "ECDSA", namedCurve: "P-256" }, false, ["sign"]);
  const signing = `${b64urlText(JSON.stringify({ alg: "ES256", kid: cfg.keyId }))}.${b64urlText(
    JSON.stringify({ iss: cfg.teamId, iat: nowS }),
  )}`;
  const sig = await crypto.subtle.sign({ name: "ECDSA", hash: "SHA-256" }, key, new TextEncoder().encode(signing));
  return `${signing}.${b64url(sig)}`; // WebCrypto's ECDSA signature is already the r||s form JWTs use
}

/// The request for one phone.
export function pushRequest(cfg: PushConfig, env: Env, deviceToken: string, n: Notice, token: string) {
  const level = n.quiet
    ? "passive"
    : n.level === "timeSensitive"
      ? "time-sensitive"
      : n.level === "silent"
        ? "passive"
        : "active";
  const aps: Record<string, unknown> = {
    alert: { title: n.title, body: n.body },
    "interruption-level": level,
    "thread-id": n.key,
  };
  if (!n.quiet && n.level !== "silent") aps.sound = "default";
  if (n.badge !== undefined) aps.badge = n.badge;
  return {
    url: `${apnsHost(env, cfg)}/3/device/${deviceToken}`,
    init: {
      method: "POST",
      headers: {
        authorization: `bearer ${token}`,
        "apns-topic": cfg.topic,
        "apns-push-type": "alert",
        "apns-priority": n.quiet || n.level === "silent" ? "5" : "10",
        "apns-collapse-id": n.collapse.slice(0, 64), // Apple's limit
      },
      body: JSON.stringify({ aps, tap: n.tap, key: n.key }),
    },
  };
}

/// Apple's answer: taken, the phone is gone (drop it), or refused. `unsure`: there was none, so Apple may have it.
export type Outcome = { kind: "ok" } | { kind: "gone" | "failed" | "unsure"; reason: string };

export function outcome(status: number, body: string): Outcome {
  if (status === 200) return { kind: "ok" };
  let reason = `HTTP ${status}`;
  try {
    reason = (JSON.parse(body) as { reason?: string }).reason ?? reason;
  } catch {
    // no JSON body
  }
  if (status === 410 || ["BadDeviceToken", "Unregistered", "DeviceTokenNotForTopic"].includes(reason))
    return { kind: "gone", reason };
  return { kind: "failed", reason };
}
