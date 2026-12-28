// The van's Durable Object: holds the hub's and Juno's WebSockets (hibernatable), the latest
// snapshot, per-minute history, settings, problems and logs (SQLite). It relays; it makes no device
// decisions and never changes a command.

import { DurableObject } from "cloudflare:workers";
import { Copies } from "./copies";
import { Delivery } from "./delivery";
import { pressIn } from "./lock";
import { cmd, type Job, type Parts } from "./parts";
import { Presses } from "./presses";
import type { Can, Command, FromApp, FromHub, ProblemKind, Snapshot, ToApp, ToHub } from "./protocol";
import type { RamEnv } from "./ram";
import { type Kept, Settings } from "./settings";

type Role = "hub" | "app";
type HubAttachment = { boot?: string; can?: Can[] };

const LIVE_OFF_DELAY_MS = 30_000; // after the last app leaves
const CMD_WAIT_MS = 20_000; // POST /cmd: how long to wait for the hub's ack (a command takes 3-10 s)

/// The command in a message: `heater` or `fan`, untouched. Null if there's neither.
function commandIn(m: { heater?: unknown; fan?: unknown }): Command | null {
  const isObject = (v: unknown): v is Record<string, unknown> => typeof v === "object" && v !== null;
  if (isObject(m.heater)) return { heater: m.heater };
  if (isObject(m.fan)) return { fan: m.fan };
  return null;
}

/// For the log: `heater {"temp":70}` or `fan {"speed":6}`.
const describe = (c: Command) => (c.fan ? `fan ${JSON.stringify(c.fan)}` : `heater ${JSON.stringify(c.heater)}`);

export class Van extends DurableObject<Env> {
  private sql: SqlStorage;
  /// POST /cmd requests waiting for the hub's ack, by command id (in memory: the request keeps the
  /// object awake until it's answered).
  private waiting = new Map<string, (ack: Record<string, unknown>) => void>();
  private parts: Parts;
  private copies: Copies;
  private settings: Settings;
  private delivery: Delivery;
  private presses: Presses;

  constructor(ctx: DurableObjectState, env: Env) {
    super(ctx, env);
    this.sql = ctx.storage.sql;
    this.sql.exec(`
      CREATE TABLE IF NOT EXISTS kv (key TEXT PRIMARY KEY, value TEXT NOT NULL);
      CREATE TABLE IF NOT EXISTS history (minute INTEGER PRIMARY KEY, row TEXT NOT NULL);
      DROP TABLE IF EXISTS events; -- the hub's old alerts, replaced by notifications (2026-12-18)
      CREATE TABLE IF NOT EXISTS logs (
        seq INTEGER PRIMARY KEY AUTOINCREMENT, at INTEGER NOT NULL, src TEXT NOT NULL,
        boot TEXT, id INTEGER, lvl TEXT NOT NULL, text TEXT NOT NULL, UNIQUE (boot, id));
      CREATE INDEX IF NOT EXISTS logs_at ON logs (at);
      CREATE TABLE IF NOT EXISTS health (at INTEGER PRIMARY KEY, h TEXT NOT NULL);
      CREATE TABLE IF NOT EXISTS devices (
        install TEXT PRIMARY KEY, token TEXT NOT NULL, env TEXT NOT NULL,
        badge INTEGER NOT NULL DEFAULT 0, added INTEGER NOT NULL, lastOk INTEGER);
      CREATE TABLE IF NOT EXISTS problems (
        id TEXT PRIMARY KEY, -- "<hub start>.<episode>"
        key TEXT NOT NULL, collapse TEXT NOT NULL, notice TEXT NOT NULL, since INTEGER NOT NULL,
        reminded INTEGER NOT NULL DEFAULT 0, over INTEGER); -- over: when it ended, NULL while it's on
      CREATE TABLE IF NOT EXISTS deliveries (
        problem TEXT NOT NULL, install TEXT NOT NULL,
        want TEXT, -- what to show, or NULL: nothing waiting
        n INTEGER NOT NULL, -- goes up with each new want
        shown INTEGER NOT NULL, -- 1: this phone has, or may have, been shown it
        tries INTEGER NOT NULL, due INTEGER, why TEXT, -- why: the last failure, logged once
        PRIMARY KEY (problem, install));
      CREATE TABLE IF NOT EXISTS jobs (name TEXT PRIMARY KEY, at INTEGER NOT NULL);
      CREATE TABLE IF NOT EXISTS van (id TEXT PRIMARY KEY, do TEXT NOT NULL, at INTEGER NOT NULL, state TEXT NOT NULL, why TEXT);
    `);
    this.parts = {
      sql: this.sql,
      now: () => Date.now(),
      get: (key) => this.get(key),
      put: (key, value) => this.put(key, value),
      log: (lvl, text) => this.copies.log(lvl, text),
      toApps: (msg) => this.toApps(msg),
      toHub: (msg) => this.toHub(msg),
      hubCan: (what) => this.hubCan(what),
      job: (name, at) => this.job(name, at),
    };
    this.moveEpisodes();
    this.copies = new Copies(this.parts);
    this.settings = new Settings(this.parts);
    this.delivery = new Delivery(this.parts, env as unknown as Record<string, unknown>);
    this.presses = new Presses(this.parts, env as RamEnv);
  }

  // ---- Storage helpers

  private get<T>(key: string): T | null {
    const row = this.sql.exec<{ value: string }>("SELECT value FROM kv WHERE key = ?", key).toArray()[0];
    return row ? (JSON.parse(row.value) as T) : null;
  }

  private put(key: string, value: unknown): void {
    this.sql.exec("INSERT OR REPLACE INTO kv (key, value) VALUES (?, ?)", key, JSON.stringify(value));
  }

  /// Once: what was on before `problems` and `deliveries` replaced these tables, and who had been told.
  private moveEpisodes(): void {
    if (!this.sql.exec("SELECT 1 FROM sqlite_master WHERE name = 'episodes'").toArray().length) return;
    this.sql.exec(`
      INSERT OR IGNORE INTO problems (id, key, collapse, notice, since)
        SELECT boot || '.' || episode, key, collapse,
          json_object('title', key, 'body', '', 'level', 'silent', 'tap', 'hub'), startedAt FROM episodes WHERE open = 1;
      INSERT OR IGNORE INTO deliveries (problem, install, n, shown, tries)
        SELECT boot || '.' || episode, install, 0, 1, 0 FROM episodes JOIN told USING (collapse) WHERE open = 1;
      DROP TABLE episodes;
      DROP TABLE told;
      DROP TABLE toldOverBluetooth;
    `);
  }

  // ---- Jobs: the object has one alarm, set for whichever comes first

  private job(name: Job, at: number | null): void {
    const now = this.sql.exec<{ at: number }>("SELECT at FROM jobs WHERE name = ?", name).toArray()[0]?.at ?? null;
    if (now === at) return;
    if (at === null) this.sql.exec("DELETE FROM jobs WHERE name = ?", name);
    else this.sql.exec("INSERT OR REPLACE INTO jobs (name, at) VALUES (?, ?)", name, at);
    const first = this.sql.exec<{ at: number | null }>("SELECT MIN(at) AS at FROM jobs").one().at;
    if (first === null) void this.ctx.storage.deleteAlarm();
    else void this.ctx.storage.setAlarm(first);
  }

  async alarm(): Promise<void> {
    const due = this.sql.exec<{ name: Job }>("SELECT name FROM jobs WHERE at <= ?", Date.now()).toArray();
    for (const { name } of due) {
      this.job(name, null);
      if (name === "deliver") await this.delivery.deliver();
      else if (this.sockets("app").length === 0) this.toHub({ t: "live", on: false }); // the last app left
    }
  }

  private sockets(role: Role): WebSocket[] {
    return this.ctx.getWebSockets(role);
  }

  private send(ws: WebSocket, msg: ToHub | ToApp): void {
    try {
      ws.send(JSON.stringify(msg));
    } catch {
      // Closed under us; its close handler tidies up.
    }
  }

  private toApps(msg: ToApp): void {
    for (const ws of this.sockets("app")) this.send(ws, msg);
  }

  private toHub(msg: ToHub): boolean {
    const hub = this.sockets("hub")[0];
    if (!hub) return false;
    this.send(hub, msg);
    return true;
  }

  // ---- HTTP and WebSocket upgrades (already authenticated by the Worker)

  async fetch(request: Request): Promise<Response> {
    const url = new URL(request.url);
    const path = url.pathname;

    if (path === "/hub" || path === "/app") {
      if (request.headers.get("Upgrade")?.toLowerCase() !== "websocket") {
        return new Response("expected a WebSocket", { status: 426 });
      }
      const pair = new WebSocketPair();
      const [client, server] = [pair[0], pair[1]];
      if (path === "/hub") this.openHub(server);
      else this.openApp(server);
      return new Response(null, { status: 101, webSocket: client });
    }

    if (path === "/snapshot" && request.method === "GET") {
      return Response.json({
        snapshot: this.get<Snapshot>("snapshot"),
        at: this.get<number>("snapshotAt"),
        lastSeen: this.copies.lastSeen(),
        hubOnline: this.sockets("hub").length > 0,
        health: this.get("health"),
      });
    }

    if (path === "/history" && request.method === "GET") {
      const since = Number(url.searchParams.get("since") ?? 0) || 0;
      return Response.json({ rows: this.copies.readHistory(since) });
    }

    if (path === "/logs" && request.method === "GET") {
      const since = Number(url.searchParams.get("since") ?? 0) || 0;
      const until = Number(url.searchParams.get("until") ?? 0) || 2 ** 31;
      return Response.json({ lines: this.copies.readLogs(since, until) });
    }

    if (path === "/logs" && request.method === "POST") {
      // What the apps logged: they have no other way to say what went wrong on their side.
      const b = (await request.json().catch(() => null)) as { src?: unknown; boot?: unknown; lines?: unknown } | null;
      if (
        (b?.src !== "phone" && b?.src !== "watch") ||
        typeof b.boot !== "string" ||
        !b.boot ||
        !Array.isArray(b.lines)
      )
        return new Response("expected src, boot, lines", { status: 400 });
      this.copies.keepLogs(b.src, b.boot, b.lines);
      return Response.json({ upTo: this.copies.logsUpTo(b.boot) });
    }

    if (path === "/health/history" && request.method === "GET") {
      const since = Number(url.searchParams.get("since") ?? 0) || 0;
      return Response.json({ samples: this.copies.readHealth(since) });
    }

    if (path === "/cmd" && request.method === "POST") {
      // The same command path as Juno's WebSocket, for the watch (watchOS allows it no WebSockets):
      // passed to the hub exactly as sent; the reply is the hub's ack.
      let body: { id?: unknown; heater?: unknown; fan?: unknown };
      try {
        body = (await request.json()) as { id?: unknown; heater?: unknown; fan?: unknown };
      } catch {
        return new Response("expected JSON", { status: 400 });
      }
      const command = commandIn(body ?? {});
      if (!command) return new Response("expected heater or fan", { status: 400 });
      const id = typeof body.id === "string" && body.id ? body.id : crypto.randomUUID();
      if (!this.toHub({ t: "cmd", id, ...command })) {
        this.copies.log("warn", `${cmd(id)}: ${describe(command)} from the watch: the hub is offline`);
        return Response.json({ t: "ack", id, ok: false, why: "van-offline", lastSeen: this.copies.lastSeen() });
      }
      this.copies.log("info", `${cmd(id)}: ${describe(command)} from the watch, to the hub`);
      const ack = await new Promise<Record<string, unknown>>((resolve) => {
        this.waiting.set(id, resolve);
        setTimeout(() => {
          if (!this.waiting.delete(id)) return;
          this.copies.log("warn", `${cmd(id)}: no answer from the hub in ${CMD_WAIT_MS / 1000} s`);
          resolve({ t: "ack", id, ok: false, why: "no-answer" });
        }, CMD_WAIT_MS);
      });
      return Response.json(ack);
    }

    if (path === "/van" && request.method === "GET") return Response.json(this.presses.now(url.searchParams.get("id")));

    if (path === "/van" && request.method === "POST") {
      const press = pressIn(await request.json().catch(() => null));
      if (!press) return new Response("expected id, do and at", { status: 400 });
      return this.presses.press(press);
    }

    if (path === "/devices" && request.method === "POST") {
      // A phone with Juno: its push token, registered (again) on every launch.
      const b = (await request.json().catch(() => null)) as {
        install?: unknown;
        token?: unknown;
        env?: unknown;
      } | null;
      if (
        !b ||
        typeof b.install !== "string" ||
        typeof b.token !== "string" ||
        !b.install ||
        !/^[0-9a-f]{16,200}$/i.test(b.token)
      )
        return new Response("expected install, token", { status: 400 });
      const env = b.env === "production" ? "production" : "sandbox";
      this.delivery.register(b.install, b.token, env);
      return Response.json({ ok: true });
    }

    if (path === "/devices/seen" && request.method === "POST") {
      // Juno opened on this phone: its badge back to zero (each phone's own).
      const b = (await request.json().catch(() => null)) as { install?: unknown } | null;
      if (!b || typeof b.install !== "string") return new Response("expected install", { status: 400 });
      this.delivery.opened(b.install);
      return Response.json({ ok: true });
    }

    if (path === "/notify/test" && request.method === "POST") {
      return Response.json({ sent: await this.delivery.test() });
    }

    if (path === "/problems" && request.method === "GET") {
      // The catalogue (for Juno's switches) and what's open now.
      return Response.json({ kinds: this.get("problemKinds") ?? [], open: this.delivery.open() });
    }

    if (path === "/settings" && request.method === "PUT") {
      let body: Record<string, unknown>;
      try {
        body = (await request.json()) as Record<string, unknown>;
      } catch {
        return new Response("expected JSON", { status: 400 });
      }
      if (typeof body !== "object" || !body) return new Response("expected an object", { status: 400 });
      return Response.json({ v: this.settings.edit(body) });
    }

    return new Response("not found", { status: 404 });
  }

  private bootOf(hub: WebSocket): string {
    return (hub.deserializeAttachment() as HubAttachment | null)?.boot ?? "unknown";
  }

  private hubCan(what: Can): boolean {
    const hub = this.sockets("hub")[0];
    return ((hub?.deserializeAttachment() as HubAttachment | null)?.can ?? []).includes(what);
  }

  private openHub(ws: WebSocket): void {
    // Newest hub connection wins (a reconnect after a Starlink handover can beat the old close).
    for (const old of this.sockets("hub")) old.close(4000, "replaced");
    this.ctx.acceptWebSocket(ws, ["hub"]);
    this.copies.log("info", "hub connected");
  }

  private openApp(ws: WebSocket): void {
    this.ctx.acceptWebSocket(ws, ["app"]);
    this.copies.log("info", `Juno connected (${this.sockets("app").length} open)`);
    const hubOnline = this.sockets("hub").length > 0;
    this.send(ws, {
      t: "state",
      snapshot: this.get<Snapshot>("snapshot"),
      at: this.get<number>("snapshotAt"),
      lastSeen: this.copies.lastSeen(),
      hubOnline,
      health: this.get("health"),
    });
    const settings = this.settings.now();
    if (settings) this.send(ws, { t: "settings", ...settings });
    const day = this.get<Record<string, unknown>>("day");
    if (day) this.send(ws, { t: "day", ...day });
    const kinds = this.get<ProblemKind[]>("problemKinds");
    if (kinds) this.send(ws, { t: "problemKinds", kinds });
    if (hubOnline) this.toHub({ t: "live", on: true });
    this.job("liveOff", null);
  }

  // ---- Messages

  async webSocketMessage(ws: WebSocket, data: string | ArrayBuffer): Promise<void> {
    const role = this.ctx.getTags(ws)[0] as Role;
    let msg: FromHub | FromApp;
    try {
      msg = JSON.parse(typeof data === "string" ? data : new TextDecoder().decode(data));
    } catch {
      return this.copies.log("warn", `${role === "hub" ? "hub" : "Juno"}: a message that isn't JSON: dropped`);
    }
    if (role === "hub") await this.fromHub(ws, msg as FromHub);
    else this.fromApp(ws, msg as FromApp);
  }

  private async fromHub(ws: WebSocket, msg: FromHub): Promise<void> {
    this.copies.seen(msg.t === "hello");
    switch (msg.t) {
      case "hello": {
        ws.serializeAttachment({ boot: msg.boot, can: msg.can ?? [] } satisfies HubAttachment);
        this.put("hub", { boot: msg.boot, fw: msg.fw, reset: msg.reset, up: msg.up });
        if (msg.h !== undefined) this.put("health", msg.h);
        const cfg = this.settings.version();
        this.delivery.tidy();
        this.copies.log(
          "info",
          `hub: hello (boot ${msg.boot}, firmware ${msg.fw}, reset ${msg.reset}, up ${msg.up} s)`,
        );
        this.send(ws, {
          t: "welcome",
          histUpTo: this.copies.historyUpTo(),
          cfg,
          logsUpTo: this.copies.logsUpTo(msg.boot),
          problemsUpTo: this.delivery.problemsUpTo(msg.boot),
          can: ["settingsAt", "problemsNow"],
        });
        const settings = this.settings.now();
        // One that keeps their times sends its own copy first, and they're combined.
        if (settings && cfg > (msg.cfg ?? 0) && !this.hubCan("settingsAt")) this.settings.send(settings);
        if (this.sockets("app").length > 0) this.send(ws, { t: "live", on: true });
        this.toApps({ t: "hub", online: true, lastSeen: this.copies.lastSeen() });
        break;
      }
      case "log": {
        this.copies.keepLogs("hub", this.bootOf(ws), msg.lines ?? []);
        break;
      }
      case "histReq": {
        const page = this.copies.historyPage(Number(msg.after) || 0, Number(msg.before) || 0, Number(msg.max));
        this.send(ws, { t: "history", ...page });
        break;
      }
      case "beat":
        this.copies.saveSnapshot(msg.at, msg.s, msg.h, true);
        this.toApps({ t: "snap", at: msg.at, s: msg.s, h: msg.h });
        break;
      case "snap":
        this.copies.saveSnapshot(msg.at, msg.s, msg.h, false);
        this.toApps({ t: "snap", at: msg.at, s: msg.s, h: msg.h });
        break;
      case "hist":
        this.copies.keepHistory(msg.rows ?? []);
        break;
      case "problemKinds":
        this.put("problemKinds", msg.kinds);
        this.toApps({ t: "problemKinds", kinds: msg.kinds });
        break;
      case "told":
        this.delivery.told(this.bootOf(ws), msg.items ?? []);
        break;
      case "notifyTest":
        // The hub screen's "Send test notification".
        await this.delivery.test();
        break;
      case "problems":
        for (const c of msg.changes ?? []) this.delivery.change(this.bootOf(ws), c);
        await this.delivery.deliver();
        break;
      case "problemsNow":
        this.send(ws, { t: "problemsHad", ids: this.delivery.listed(msg) });
        await this.delivery.deliver();
        break;
      case "day": {
        // The hub's series for the sparklines: keep the latest, pass it on. Nothing worked out here.
        const { t: _t, ...day } = msg;
        this.put("day", day);
        this.toApps({ t: "day", ...day });
        break;
      }
      case "settings": {
        const { t: _t, ...settings } = msg;
        this.settings.fromHub(settings as Kept);
        break;
      }
      case "ack": {
        this.copies.log(
          msg.ok ? "info" : "warn",
          `${cmd(msg.id)}: the hub answered: ${msg.ok ? "ok" : String(msg.why ?? "failed")}`,
        );
        const waiter = this.waiting.get(msg.id);
        if (waiter) {
          this.waiting.delete(msg.id);
          waiter(msg);
        }
        this.toApps(msg);
        break;
      }
    }
  }

  private fromApp(ws: WebSocket, msg: FromApp): void {
    if (msg.t !== "cmd") return;
    const command = commandIn(msg);
    if (!command) {
      this.copies.log("warn", `${cmd(msg.id)}: from the phone, with no heater or fan in it: dropped`);
      return;
    }
    // Passed through exactly as Juno sent it. If the van is offline, say so now rather than
    // queueing it to fire hours later.
    if (!this.toHub({ t: "cmd", id: msg.id, ...command })) {
      this.copies.log("warn", `${cmd(msg.id)}: ${describe(command)} from the phone: the hub is offline`);
      this.send(ws, { t: "ack", id: msg.id, ok: false, why: "van-offline", lastSeen: this.copies.lastSeen() });
    } else {
      this.copies.log("info", `${cmd(msg.id)}: ${describe(command)} from the phone, to the hub`);
    }
  }

  // ---- Disconnects and the live switch

  async webSocketClose(ws: WebSocket, code: number): Promise<void> {
    const role = this.ctx.getTags(ws)[0] as Role;
    try {
      ws.close(code === 1005 ? 1000 : code, "closing");
    } catch {
      // already closed
    }
    if (role === "hub") {
      // A newer connection already open: this is the old one closing (after a restart or a handover).
      const newer = this.sockets("hub").some((s) => s !== ws);
      if (newer || code === 4000) this.copies.log("info", `previous hub connection closed (code ${code})`);
      else this.copies.log("warn", `hub disconnected (code ${code})`);
      if (this.sockets("hub").filter((s) => s !== ws).length === 0) {
        this.toApps({ t: "hub", online: false, lastSeen: this.copies.lastSeen() });
      }
    } else {
      this.copies.log("info", `Juno disconnected (${this.sockets("app").filter((s) => s !== ws).length} open)`);
      if (this.sockets("app").filter((s) => s !== ws).length === 0) this.job("liveOff", Date.now() + LIVE_OFF_DELAY_MS);
    }
  }

  async webSocketError(ws: WebSocket): Promise<void> {
    await this.webSocketClose(ws, 1011);
  }
}
