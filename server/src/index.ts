// Juno server entry point: checks the token, then hands everything to the one Durable Object.
//   /hub          WebSocket, hub token
//   /app          WebSocket, app token
//   /snapshot     GET, app token: latest snapshot, and when the hub was last heard; ?once: not watching (widgets, complication)
//   /history      GET ?since=<minute>, app token
//   /settings     PUT, app token: rules etc., sent on to the hub
//   /devices      POST {install, token, env}, app token: a phone registering for push
//   /devices/seen POST {install}, app token: Juno opened on that phone (its badge to zero)
//   /notify/test  POST, app token: a test notification to every phone
//   /problems     GET, app token: the hub's notification catalogue and the problems open now
//   /logs         GET ?since=&until=<unix s>, van token: everyone's log lines; POST, app token: an app's own
//   /health/history GET ?since=<unix s>, app token: hub health, a sample every 5 min
//   /cmd          POST, app token: a heater command; answers with the hub's ack (for the watch:
//                 watchOS doesn't allow it WebSockets)
//   /van          POST, van token: the locks and engine, through Ram's cloud; GET ?id=: how one went
export { Van } from "./van";

// `Env` (VAN, HUB_TOKEN, APP_TOKEN, VAN_TOKEN) is generated into worker-configuration.d.ts by `wrangler types`.

/// Constant-time comparison of two secrets (hashes first, so lengths don't leak either).
async function sameSecret(a: string, b: string): Promise<boolean> {
  const enc = new TextEncoder();
  const [ha, hb] = await Promise.all([
    crypto.subtle.digest("SHA-256", enc.encode(a)),
    crypto.subtle.digest("SHA-256", enc.encode(b)),
  ]);
  return crypto.subtle.timingSafeEqual(ha, hb);
}

/// Which token opens a path. The app token goes over Bluetooth, where it could be overheard: it must not work the van's
/// locks, nor read the logs, which say when they were worked.
function tokenFor(path: string, method: string, env: Env): string {
  if (path === "/hub") return env.HUB_TOKEN;
  if (path === "/van" || (path === "/logs" && method !== "POST")) return env.VAN_TOKEN;
  return env.APP_TOKEN;
}

/// While the app token is being changed, the one before it too, until every app has the new one (README.md, "Setup").
const before = (expected: string, env: Env) =>
  expected === env.APP_TOKEN ? ((env as { APP_TOKEN_OLD?: string }).APP_TOKEN_OLD ?? "") : "";

export default {
  async fetch(request: Request, env: Env): Promise<Response> {
    const path = new URL(request.url).pathname;
    const known = [
      "/hub",
      "/app",
      "/snapshot",
      "/history",
      "/settings",
      "/cmd",
      "/logs",
      "/health/history",
      "/devices",
      "/devices/seen",
      "/notify/test",
      "/problems",
      "/van",
    ];
    if (!known.includes(path)) return new Response("not found", { status: 404 });

    const expected = tokenFor(path, request.method, env);
    const given = request.headers.get("Authorization")?.replace(/^Bearer\s+/i, "") ?? "";
    const old = before(expected, env);
    const opens = async (key: string) => !!key && !!given && (await sameSecret(given, key));
    if (!(await opens(expected)) && !(await opens(old))) {
      return new Response("unauthorized", { status: 401 });
    }
    // One van, one Durable Object.
    const van = env.VAN.get(env.VAN.idFromName("van"));
    return van.fetch(request);
  },
} satisfies ExportedHandler<Env>;
