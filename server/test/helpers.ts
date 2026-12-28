import { runDurableObjectAlarm, runInDurableObject } from "cloudflare:test";
import { env, exports } from "cloudflare:workers";

export const HUB = "test-hub-token";
export const APP = "test-app-token";
export const VAN = "test-van-token";

type Msg = Record<string, any>;

/// Opens a WebSocket to the Worker as the hub or Juno, with a simple inbox.
export async function connect(path: "/hub" | "/app", token: string) {
  const res = await exports.default.fetch(`http://van${path}`, {
    headers: { Upgrade: "websocket", Authorization: `Bearer ${token}` },
  });
  if (res.status !== 101 || !res.webSocket) throw new Error(`upgrade failed: ${res.status}`);
  const ws = res.webSocket;
  ws.accept();
  const inbox: Msg[] = [];
  const waiters: ((m: Msg) => void)[] = [];
  ws.addEventListener("message", (e: MessageEvent) => {
    const m = JSON.parse(e.data as string) as Msg;
    const w = waiters.shift();
    if (w) w(m);
    else inbox.push(m);
  });

  const next = (timeoutMs = 2000): Promise<Msg> => {
    const queued = inbox.shift();
    if (queued) return Promise.resolve(queued);
    return new Promise((resolve, reject) => {
      const waiter = (m: Msg) => {
        clearTimeout(timer);
        resolve(m);
      };
      const timer = setTimeout(() => {
        waiters.splice(waiters.indexOf(waiter), 1);
        reject(new Error("no message"));
      }, timeoutMs);
      waiters.push(waiter);
    });
  };

  return {
    ws,
    send: (m: unknown) => ws.send(JSON.stringify(m)),
    next,
    /// Skips other messages until one of type `t` arrives.
    async nextOfType(t: string, timeoutMs = 2000): Promise<Msg> {
      for (;;) {
        const m = await next(timeoutMs);
        if (m.t === t) return m;
      }
    },
    /// True if nothing arrives within the time.
    async quiet(ms = 300): Promise<boolean> {
      try {
        await next(ms);
        return false;
      } catch {
        return true;
      }
    },
    close: () => ws.close(1000, "done"),
  };
}

/// Reading the logs takes the van's token; everything else here the app's.
const usual = (path: string, init: RequestInit) => (path.startsWith("/logs") && init.method !== "POST" ? VAN : APP);

export function request(path: string, init: RequestInit = {}, token = usual(path, init)) {
  return exports.default.fetch(`http://van${path}`, {
    ...init,
    headers: { ...(init.headers ?? {}), Authorization: `Bearer ${token}` },
  });
}

export const hello = (boot = "boot-1", cfg = 0) => ({
  t: "hello",
  boot,
  fw: "0.4.0",
  reset: "power on",
  up: 12,
  cfg,
  h: { heapLowKB: 141 },
});

/// Lets queued messages and handlers run.
export const settle = () => new Promise((r) => setTimeout(r, 50));

export const van = () => env.VAN.get(env.VAN.idFromName("van"));

/// The van's storage, asked directly.
export const query = (sql: string, ...args: unknown[]) =>
  runInDurableObject(van(), (_, state) => state.storage.sql.exec(sql, ...args).toArray() as Record<string, any>[]);

/// Its alarm, as if the time of that job (or of every one) had come.
export async function ring(job?: string): Promise<boolean> {
  if (job === undefined || job === "deliver") await query("UPDATE deliveries SET due = 1 WHERE due IS NOT NULL");
  await query("UPDATE jobs SET at = 1 WHERE name = ? OR ? IS NULL", job ?? null, job ?? null);
  return runDurableObjectAlarm(van());
}

/// What the fake Apple does with a request: an HTTP status, or no answer at all.
export type Answer = number | "timeout" | Promise<number>;
export type Pushed = { token: string; collapse: string; body: Record<string, any> };

/// Stands in for Apple: keeps every request, and answers as `answer` says for that phone (200 unless set).
export function fakeApple() {
  const real = globalThis.fetch;
  const apple = {
    sent: [] as Pushed[],
    answer: {} as Record<string, Answer>,
    restore: () => {
      globalThis.fetch = real;
    },
  };
  globalThis.fetch = (async (input: RequestInfo | URL, init?: RequestInit) => {
    const url = String(input instanceof Request ? input.url : input);
    if (!url.startsWith("https://apns.test/")) return real(input, init);
    const token = url.split("/").pop()!;
    const headers = init?.headers as Record<string, string>;
    apple.sent.push({ token, collapse: headers["apns-collapse-id"], body: JSON.parse(init?.body as string) });
    const status = await (apple.answer[token] ?? 200);
    if (status === "timeout") throw new Error("timed out");
    const reason = status === 410 ? "Unregistered" : "ServiceUnavailable";
    return new Response(status === 200 ? "" : JSON.stringify({ reason }), { status });
  }) as typeof fetch;
  return apple;
}
