import { exports } from "cloudflare:workers";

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
