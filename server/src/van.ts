// The van's Durable Object: holds the hub's and Juno's WebSockets (hibernatable), the latest
// snapshot, per-minute history, events and settings (SQLite). It relays; it makes no device
// decisions and never changes a command.
import { type Env as PushEnv, type Notice, type Outcome, outcome, pushConfig, pushRequest, signToken } from "./push";
import { DurableObject } from "cloudflare:workers";

import type { FromApp, FromHub, HistoryRow, ProblemChange, ProblemKind, Snapshot, ToApp, ToHub } from "./protocol";

type Role = "hub" | "app";
type HubAttachment = { boot?: string };

const LIVE_OFF_DELAY_MS = 30_000; // after the last app leaves
const KEEP_HISTORY_MIN = 30 * 24 * 60;
const KEEP_EVENTS_S = 90 * 24 * 3600;
const SAVE_SNAPSHOT_EVERY_MS = 60_000; // live snaps arrive every 5 s; persist at most once a minute
const MAX_HISTORY_ROWS = 7 * 24 * 60;
const MAX_RESTORE_PAGE = 240; // rows per history page to the hub (it parses each in a few KB)
const MAX_EVENTS = 500;
const KEEP_LOGS_S = 14 * 24 * 3600; // log lines and health samples: 14 days ...
const MAX_LOG_LINES = 50_000; // ... and at most this many lines
const HEALTH_EVERY_S = 5 * 60;
const MAX_LOG_READ = 5000; // lines per GET /logs
const CMD_WAIT_MS = 20_000; // POST /cmd: how long to wait for the hub's ack (a command takes 3-10 s)

/// A phone with Juno, registered for push.
type Phone = { install: string; token: string; env: PushEnv; badge: number };

export class Van extends DurableObject<Env> {
  private sql: SqlStorage;
  private lastSnapshotSave = 0;
  /// POST /cmd requests waiting for the hub's ack, by command id (in memory: the request keeps the
  /// object awake until it's answered).
  private waiting = new Map<string, (ack: Record<string, unknown>) => void>();
  private lastSeenSave = 0;
  /// Apple's sign-in token, reused for 50 minutes (Apple limits how often a new one is made).
  private pushToken: { token: string; at: number } | null = null;

  constructor(ctx: DurableObjectState, env: Env) {
    super(ctx, env);
    this.sql = ctx.storage.sql;
    this.sql.exec(`
      CREATE TABLE IF NOT EXISTS kv (key TEXT PRIMARY KEY, value TEXT NOT NULL);
      CREATE TABLE IF NOT EXISTS history (minute INTEGER PRIMARY KEY, row TEXT NOT NULL);
      CREATE TABLE IF NOT EXISTS events (
        boot TEXT NOT NULL, id INTEGER NOT NULL, at INTEGER NOT NULL,
        lvl TEXT NOT NULL, rule TEXT NOT NULL, text TEXT NOT NULL,
        PRIMARY KEY (boot, id));
      CREATE TABLE IF NOT EXISTS logs (
        seq INTEGER PRIMARY KEY AUTOINCREMENT, at INTEGER NOT NULL, src TEXT NOT NULL,
        boot TEXT, id INTEGER, lvl TEXT NOT NULL, text TEXT NOT NULL, UNIQUE (boot, id));
      CREATE INDEX IF NOT EXISTS logs_at ON logs (at);
      CREATE TABLE IF NOT EXISTS health (at INTEGER PRIMARY KEY, h TEXT NOT NULL);
      CREATE TABLE IF NOT EXISTS devices (
        install TEXT PRIMARY KEY, token TEXT NOT NULL, env TEXT NOT NULL,
        badge INTEGER NOT NULL DEFAULT 0, added INTEGER NOT NULL, lastOk INTEGER);
      CREATE TABLE IF NOT EXISTS episodes (
        boot TEXT NOT NULL, episode INTEGER NOT NULL, key TEXT NOT NULL, collapse TEXT NOT NULL,
        open INTEGER NOT NULL, notified INTEGER NOT NULL, startedAt INTEGER NOT NULL,
        PRIMARY KEY (boot, episode));
      CREATE TABLE IF NOT EXISTS told (collapse TEXT NOT NULL, install TEXT NOT NULL, PRIMARY KEY (collapse, install));
      CREATE TABLE IF NOT EXISTS toldOverBluetooth (
        boot TEXT NOT NULL, episode INTEGER NOT NULL, install TEXT NOT NULL, PRIMARY KEY (boot, episode, install));
    `);
  }

  // ---- Storage helpers

  private get<T>(key: string): T | null {
    const row = this.sql.exec<{ value: string }>("SELECT value FROM kv WHERE key = ?", key).toArray()[0];
    return row ? (JSON.parse(row.value) as T) : null;
  }

  private put(key: string, value: unknown): void {
    this.sql.exec("INSERT OR REPLACE INTO kv (key, value) VALUES (?, ?)", key, JSON.stringify(value));
  }

  /// The server's own log line (src "server"), beside the hub's.
  private log(lvl: "info" | "warn" | "error", text: string): void {
    this.sql.exec("INSERT INTO logs (at, src, lvl, text) VALUES (?, 'server', ?, ?)", Math.floor(Date.now() / 1000), lvl, text);
    this.pruneLogs();
  }

  private pruneLogs(): void {
    this.sql.exec("DELETE FROM logs WHERE at < ?", Math.floor(Date.now() / 1000) - KEEP_LOGS_S);
    this.sql.exec("DELETE FROM logs WHERE seq <= (SELECT MAX(seq) FROM logs) - ?", MAX_LOG_LINES);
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

  private seen(force = false): void {
    const now = Date.now();
    if (force || now - this.lastSeenSave >= 60_000) {
      this.lastSeenSave = now;
      this.put("lastSeen", Math.floor(now / 1000));
    }
  }

  private lastSeen(): number | null {
    return this.get<number>("lastSeen");
  }

  private settingsVersion(): number {
    return this.get<{ v: number }>("settings")?.v ?? 0;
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
        lastSeen: this.lastSeen(),
        hubOnline: this.sockets("hub").length > 0,
        health: this.get("health"),
      });
    }

    if (path === "/history" && request.method === "GET") {
      const since = Number(url.searchParams.get("since") ?? 0) || 0;
      const rows = this.sql
        .exec<{ row: string }>(
          "SELECT row FROM history WHERE minute > ? ORDER BY minute LIMIT ?",
          since,
          MAX_HISTORY_ROWS,
        )
        .toArray()
        .map((r) => JSON.parse(r.row) as HistoryRow);
      return Response.json({ rows });
    }

    if (path === "/events" && request.method === "GET") {
      const since = Number(url.searchParams.get("since") ?? 0) || 0;
      const events = this.sql
        .exec("SELECT boot, id, at, lvl, rule, text FROM events WHERE at > ? ORDER BY at, boot, id LIMIT ?", since, MAX_EVENTS)
        .toArray();
      return Response.json({ events });
    }

    if (path === "/logs" && request.method === "GET") {
      const since = Number(url.searchParams.get("since") ?? 0) || 0;
      const until = Number(url.searchParams.get("until") ?? 0) || 2 ** 31;
      const lines = this.sql
        .exec("SELECT at, src, boot, lvl, text FROM logs WHERE at >= ? AND at <= ? ORDER BY at, seq LIMIT ?", since, until, MAX_LOG_READ)
        .toArray();
      return Response.json({ lines });
    }

    if (path === "/health/history" && request.method === "GET") {
      const since = Number(url.searchParams.get("since") ?? 0) || 0;
      const samples = this.sql
        .exec<{ at: number; h: string }>("SELECT at, h FROM health WHERE at >= ? ORDER BY at", since)
        .toArray()
        .map((r) => ({ at: r.at, h: JSON.parse(r.h) as unknown }));
      return Response.json({ samples });
    }

    if (path === "/cmd" && request.method === "POST") {
      // The same command path as Juno's WebSocket, for the watch (watchOS allows it no WebSockets):
      // passed to the hub exactly as sent; the reply is the hub's ack.
      let body: { id?: unknown; heater?: unknown };
      try {
        body = (await request.json()) as { id?: unknown; heater?: unknown };
      } catch {
        return new Response("expected JSON", { status: 400 });
      }
      if (typeof body.heater !== "object" || body.heater === null) return new Response("expected heater", { status: 400 });
      const id = typeof body.id === "string" && body.id ? body.id : crypto.randomUUID();
      if (!this.toHub({ t: "cmd", id, heater: body.heater as Record<string, unknown> })) {
        this.log("warn", `command ${JSON.stringify(body.heater)} (watch): hub offline`);
        return Response.json({ t: "ack", id, ok: false, why: "van-offline", lastSeen: this.lastSeen() });
      }
      const ack = await new Promise<Record<string, unknown>>((resolve) => {
        this.waiting.set(id, resolve);
        setTimeout(() => {
          if (this.waiting.delete(id)) resolve({ t: "ack", id, ok: false, why: "no-answer" });
        }, CMD_WAIT_MS);
      });
      this.log(ack.ok ? "info" : "warn", `command ${JSON.stringify(body.heater)} (watch): ${ack.ok ? "done" : `failed (${String(ack.why ?? "?")})`}`);
      return Response.json(ack);
    }

    if (path === "/devices" && request.method === "POST") {
      // A phone with Juno: its push token, registered (again) on every launch.
      const b = (await request.json().catch(() => null)) as { install?: unknown; token?: unknown; env?: unknown } | null;
      if (!b || typeof b.install !== "string" || typeof b.token !== "string" || !b.install || !/^[0-9a-f]{16,200}$/i.test(b.token))
        return new Response("expected install, token", { status: 400 });
      const env = b.env === "production" ? "production" : "sandbox";
      const known = this.sql.exec("SELECT 1 FROM devices WHERE install = ?", b.install).toArray().length > 0;
      this.sql.exec(
        "INSERT INTO devices (install, token, env, added) VALUES (?, ?, ?, ?) ON CONFLICT (install) DO UPDATE SET token = excluded.token, env = excluded.env",
        b.install,
        b.token,
        env,
        Math.floor(Date.now() / 1000),
      );
      if (!known) this.log("info", `push: phone ${b.install.slice(0, 8)} registered (${env})`);
      return Response.json({ ok: true });
    }

    if (path === "/devices/seen" && request.method === "POST") {
      // Juno opened on this phone: its badge back to zero (each phone's own).
      const b = (await request.json().catch(() => null)) as { install?: unknown } | null;
      if (!b || typeof b.install !== "string") return new Response("expected install", { status: 400 });
      this.sql.exec("UPDATE devices SET badge = 0 WHERE install = ?", b.install);
      return Response.json({ ok: true });
    }

    if (path === "/notify/test" && request.method === "POST") {
      return Response.json({ sent: await this.sendTo(this.devices(), this.testNotice(), true) });
    }

    if (path === "/problems" && request.method === "GET") {
      // The catalogue (for Juno's switches) and what's open now.
      const open = this.sql.exec("SELECT key, startedAt FROM episodes WHERE open = 1 ORDER BY startedAt").toArray();
      return Response.json({ kinds: this.get("problemKinds") ?? [], open });
    }

    if (path === "/settings" && request.method === "PUT") {
      let body: Record<string, unknown>;
      try {
        body = (await request.json()) as Record<string, unknown>;
      } catch {
        return new Response("expected JSON", { status: 400 });
      }
      // An edit: merged into the hub's copy (so changing one setting can't drop the others), with the
      // next version, and sent on to the hub.
      const v = this.settingsVersion() + 1;
      const settings = { ...(this.get<Record<string, unknown>>("settings") ?? {}), ...body, v };
      this.put("settings", settings);
      this.toHub({ t: "settings", ...settings });
      this.log("info", `settings v${v} from Juno: ${JSON.stringify(body)}`);
      return Response.json({ v });
    }

    return new Response("not found", { status: 404 });
  }

  private openHub(ws: WebSocket): void {
    // Newest hub connection wins (a reconnect after a Starlink handover can beat the old close).
    for (const old of this.sockets("hub")) old.close(4000, "replaced");
    this.ctx.acceptWebSocket(ws, ["hub"]);
    this.log("info", "hub connected");
  }

  private openApp(ws: WebSocket): void {
    this.ctx.acceptWebSocket(ws, ["app"]);
    this.log("info", `Juno connected (${this.sockets("app").length} open)`);
    const hubOnline = this.sockets("hub").length > 0;
    this.send(ws, {
      t: "state",
      snapshot: this.get<Snapshot>("snapshot"),
      at: this.get<number>("snapshotAt"),
      lastSeen: this.lastSeen(),
      hubOnline,
      health: this.get("health"),
    });
    const settings = this.get<{ v: number }>("settings");
    if (settings) this.send(ws, { t: "settings", ...settings });
    const day = this.get<Record<string, unknown>>("day");
    if (day) this.send(ws, { t: "day", ...day });
    const kinds = this.get<ProblemKind[]>("problemKinds");
    if (kinds) this.send(ws, { t: "problemKinds", kinds });
    if (hubOnline) this.toHub({ t: "live", on: true });
    void this.ctx.storage.deleteAlarm();
  }

  // ---- Messages

  async webSocketMessage(ws: WebSocket, data: string | ArrayBuffer): Promise<void> {
    const role = this.ctx.getTags(ws)[0] as Role;
    let msg: FromHub | FromApp;
    try {
      msg = JSON.parse(typeof data === "string" ? data : new TextDecoder().decode(data));
    } catch {
      return; // not JSON: ignore
    }
    if (role === "hub") await this.fromHub(ws, msg as FromHub);
    else this.fromApp(ws, msg as FromApp);
  }

  private async fromHub(ws: WebSocket, msg: FromHub): Promise<void> {
    this.seen(msg.t === "hello");
    switch (msg.t) {
      case "hello": {
        ws.serializeAttachment({ boot: msg.boot } satisfies HubAttachment);
        this.put("hub", { boot: msg.boot, fw: msg.fw, reset: msg.reset, up: msg.up });
        if (msg.h !== undefined) this.put("health", msg.h);
        const histUpTo = this.sql.exec<{ m: number | null }>("SELECT MAX(minute) AS m FROM history").one().m ?? 0;
        const eventsUpTo =
          this.sql.exec<{ m: number | null }>("SELECT MAX(id) AS m FROM events WHERE boot = ?", msg.boot).one().m ?? 0;
        const logsUpTo =
          this.sql.exec<{ m: number | null }>("SELECT MAX(id) AS m FROM logs WHERE boot = ?", msg.boot).one().m ?? 0;
        const cfg = this.settingsVersion();
        this.log("info", `hub: hello (boot ${msg.boot}, firmware ${msg.fw}, reset ${msg.reset}, up ${msg.up} s)`);
        const problemsUpTo = this.get<number>(`problemsUpTo:${msg.boot}`) ?? 0;
        this.send(ws, { t: "welcome", histUpTo, eventsUpTo, cfg, logsUpTo, problemsUpTo });
        if (cfg > (msg.cfg ?? 0)) this.send(ws, { t: "settings", ...this.get<{ v: number }>("settings")! });
        if (this.sockets("app").length > 0) this.send(ws, { t: "live", on: true });
        this.toApps({ t: "hub", online: true, lastSeen: this.lastSeen() });
        break;
      }
      case "log": {
        const boot = (ws.deserializeAttachment() as HubAttachment | null)?.boot ?? "unknown";
        for (const l of msg.lines ?? []) {
          if (!Array.isArray(l) || typeof l[0] !== "number") continue;
          const [id, at, lvl, text] = l;
          this.sql.exec(
            "INSERT OR IGNORE INTO logs (at, src, boot, id, lvl, text) VALUES (?, 'hub', ?, ?, ?, ?)",
            Number(at) || Math.floor(Date.now() / 1000),
            boot,
            id,
            String(lvl),
            String(text),
          );
        }
        this.pruneLogs();
        break;
      }
      case "histReq": {
        const max = Math.min(Math.max(1, Number(msg.max) || MAX_RESTORE_PAGE), MAX_RESTORE_PAGE);
        const rows = this.sql
          .exec<{ row: string }>(
            "SELECT row FROM history WHERE minute > ? AND minute < ? ORDER BY minute LIMIT ?",
            Number(msg.after) || 0,
            Number(msg.before) || 0,
            max,
          )
          .toArray()
          .map((r) => JSON.parse(r.row) as HistoryRow);
        this.send(ws, { t: "history", rows, more: rows.length === max });
        break;
      }
      case "beat":
        this.saveSnapshot(msg.at, msg.s, msg.h, true);
        this.toApps({ t: "snap", at: msg.at, s: msg.s, h: msg.h });
        break;
      case "snap":
        this.saveSnapshot(msg.at, msg.s, msg.h, false);
        this.toApps({ t: "snap", at: msg.at, s: msg.s, h: msg.h });
        break;
      case "hist": {
        for (const row of msg.rows ?? []) {
          if (!Array.isArray(row) || typeof row[0] !== "number") continue;
          this.sql.exec("INSERT OR REPLACE INTO history (minute, row) VALUES (?, ?)", row[0], JSON.stringify(row));
        }
        const newest = this.sql.exec<{ m: number | null }>("SELECT MAX(minute) AS m FROM history").one().m ?? 0;
        this.sql.exec("DELETE FROM history WHERE minute < ?", newest - KEEP_HISTORY_MIN);
        break;
      }
      case "event": {
        const boot = (ws.deserializeAttachment() as HubAttachment | null)?.boot ?? "unknown";
        const inserted = this.sql.exec(
          "INSERT OR IGNORE INTO events (boot, id, at, lvl, rule, text) VALUES (?, ?, ?, ?, ?, ?)",
          boot,
          msg.id,
          msg.at,
          msg.lvl,
          msg.rule,
          msg.text,
        ).rowsWritten;
        this.sql.exec("DELETE FROM events WHERE at < ?", Math.floor(Date.now() / 1000) - KEEP_EVENTS_S);
        if (inserted) {
          this.toApps({ t: "event", boot, id: msg.id, at: msg.at, lvl: msg.lvl, rule: msg.rule, text: msg.text });
          // Phase 9: send to APNs here.
        }
        break;
      }
      case "problemKinds":
        this.put("problemKinds", msg.kinds);
        this.toApps({ t: "problemKinds", kinds: msg.kinds });
        break;
      case "told": {
        // Phones that showed a problem themselves over Bluetooth while Starlink was off (sent before
        // the problems, so the push skips them). The episode may not be known here yet.
        const boot = (ws.deserializeAttachment() as HubAttachment | null)?.boot ?? "unknown";
        for (const t of msg.items ?? []) {
          if (typeof t?.episode !== "number" || typeof t.install !== "string") continue;
          this.sql.exec("INSERT OR IGNORE INTO toldOverBluetooth (boot, episode, install) VALUES (?, ?, ?)", boot, t.episode, t.install);
          const row = this.sql.exec<{ collapse: string }>("SELECT collapse FROM episodes WHERE boot = ? AND episode = ?", boot, t.episode).toArray()[0];
          if (row) this.sql.exec("INSERT OR IGNORE INTO told (collapse, install) VALUES (?, ?)", row.collapse, t.install);
          this.log("info", `problem episode ${t.episode}: phone ${t.install.slice(0, 8)} told over Bluetooth`);
        }
        break;
      }
      case "notifyTest":
        // The hub screen's "Send test notification".
        await this.sendTo(this.devices(), this.testNotice(), true);
        break;
      case "problems": {
        const boot = (ws.deserializeAttachment() as HubAttachment | null)?.boot ?? "unknown";
        for (const c of msg.changes ?? []) await this.problemChange(boot, c);
        break;
      }
      case "day": {
        // The hub's series for the sparklines: keep the latest, pass it on. Nothing worked out here.
        const { t: _t, ...day } = msg;
        this.put("day", day);
        this.toApps({ t: "day", ...day });
        break;
      }
      case "settings": {
        // The hub owns its settings: keep its copy (unless one here is newer, waiting to reach it)
        // and pass it to Juno.
        const { t: _t, ...settings } = msg;
        if ((settings.v ?? 0) >= this.settingsVersion()) {
          this.put("settings", settings);
          this.toApps({ t: "settings", ...settings });
        }
        break;
      }
      case "ack": {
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
    // Passed through exactly as Juno sent it. If the van is offline, say so now rather than
    // queueing it to fire hours later.
    if (!this.toHub({ t: "cmd", id: msg.id, heater: msg.heater })) {
      this.log("warn", `command ${JSON.stringify(msg.heater)} (Juno): hub offline`);
      this.send(ws, { t: "ack", id: msg.id, ok: false, why: "van-offline", lastSeen: this.lastSeen() });
    } else {
      this.log("info", `command ${JSON.stringify(msg.heater)} (Juno): sent to the hub`);
    }
  }

  private saveSnapshot(at: number, s: Snapshot, health: unknown, force: boolean): void {
    const now = Date.now();
    if (!force && now - this.lastSnapshotSave < SAVE_SNAPSHOT_EVERY_MS) return;
    this.lastSnapshotSave = now;
    this.put("snapshot", s);
    this.put("snapshotAt", at);
    if (health !== undefined) {
      this.put("health", health);
      // A sample every 5 minutes, kept as long as the logs, for trends (memory, signal, uptime).
      const t = Math.floor(now / 1000);
      const last = this.sql.exec<{ m: number | null }>("SELECT MAX(at) AS m FROM health").one().m ?? 0;
      if (t - last >= HEALTH_EVERY_S) {
        this.sql.exec("INSERT OR REPLACE INTO health (at, h) VALUES (?, ?)", t, JSON.stringify(health));
        this.sql.exec("DELETE FROM health WHERE at < ?", t - KEEP_LOGS_S);
      }
    }
  }

  // ---- Notifications (docs/NOTIFICATIONS-PLAN.md §3). Nothing here knows a problem by name: the hub
  // sends its title, words, level and tap target; this keeps the ledger (never twice) and the badges.

  private testNotice(): Notice {
    return { title: "Juno", body: "Test notification from Juno", level: "normal", tap: "hub", key: "test", collapse: `test.${Date.now()}` };
  }

  private devices(): Phone[] {
    return this.sql.exec("SELECT install, token, env, badge FROM devices").toArray() as unknown as Phone[];
  }

  private async problemChange(boot: string, c: ProblemChange): Promise<void> {
    if (typeof c?.episode !== "number" || typeof c.key !== "string") return;
    const upTo = this.get<number>(`problemsUpTo:${boot}`) ?? 0;
    if (c.id > upTo) this.put(`problemsUpTo:${boot}`, c.id);
    const notify = (this.get<{ notify?: Record<string, boolean> }>("settings")?.notify ?? {})[c.key] !== false;
    const body = c.late ? `${c.text} (at ${c.late})` : c.text;
    const row = this.sql
      .exec<{ collapse: string; open: number; notified: number }>(
        "SELECT collapse, open, notified FROM episodes WHERE boot = ? AND episode = ?",
        boot,
        c.episode,
      )
      .toArray()[0];
    const notice = (collapse: string): Notice => ({ title: c.title, body, level: c.level, tap: c.tap, key: c.key, collapse });

    if (c.type === "started") {
      if (row) return; // a resend
      // Still open from before the hub restarted: the same problem continuing, not a new one.
      const prior = this.sql
        .exec<{ boot: string; episode: number; collapse: string; notified: number }>(
          "SELECT boot, episode, collapse, notified FROM episodes WHERE key = ? AND open = 1",
          c.key,
        )
        .toArray()[0];
      if (prior) {
        this.sql.exec("UPDATE episodes SET open = 0 WHERE boot = ? AND episode = ?", prior.boot, prior.episode);
        this.sql.exec(
          "INSERT INTO episodes (boot, episode, key, collapse, open, notified, startedAt) VALUES (?, ?, ?, ?, 1, ?, ?)",
          boot, c.episode, c.key, prior.collapse, prior.notified, c.at,
        );
        this.log("info", `problem ${c.key}: continues after a hub restart (not notified again)`);
        return;
      }
      const collapse = `${c.key}.${boot}.${c.episode}`;
      this.sql.exec(
        "INSERT INTO episodes (boot, episode, key, collapse, open, notified, startedAt) VALUES (?, ?, ?, ?, 1, 0, ?)",
        boot, c.episode, c.key, collapse, c.at,
      );
      // Phones that already showed it over Bluetooth (told before the problem itself arrived).
      this.sql.exec(
        "INSERT OR IGNORE INTO told (collapse, install) SELECT ?, install FROM toldOverBluetooth WHERE boot = ? AND episode = ?",
        collapse, boot, c.episode,
      );
      if (this.sql.exec("SELECT 1 FROM told WHERE collapse = ?", collapse).toArray().length)
        this.sql.exec("UPDATE episodes SET notified = 1 WHERE boot = ? AND episode = ?", boot, c.episode);
      if (!notify) return this.log("info", `problem ${c.key}: started (notifications off for it)`);
      const sent = await this.sendTo(this.untold(collapse), notice(collapse), true);
      if (sent) this.sql.exec("UPDATE episodes SET notified = 1 WHERE boot = ? AND episode = ?", boot, c.episode);
      return;
    }
    if (!row || !row.open) return; // unknown, or already over
    if (c.type === "reminder") {
      if (notify) await this.sendTo(this.devices(), notice(row.collapse), true);
      return;
    }
    // cleared: the same notification, updated quietly, on the phones that were told
    this.sql.exec("UPDATE episodes SET open = 0 WHERE boot = ? AND episode = ?", boot, c.episode);
    if (!row.notified) return;
    const told = this.sql
      .exec<{ install: string }>("SELECT install FROM told WHERE collapse = ?", row.collapse)
      .toArray()
      .map((r) => r.install);
    await this.sendTo(this.devices().filter((d) => told.includes(d.install)), { ...notice(row.collapse), quiet: true }, false);
  }

  /// Phones not yet told about this episode (over Bluetooth, or a push already).
  private untold(collapse: string) {
    const told = new Set(
      this.sql.exec<{ install: string }>("SELECT install FROM told WHERE collapse = ?", collapse).toArray().map((r) => r.install),
    );
    return this.devices().filter((d) => !told.has(d.install));
  }

  /// Sends to each phone; returns how many Apple accepted. `count`: a new notification (the badge goes
  /// up); an update (a clear) leaves it.
  private async sendTo(
    devices: Phone[],
    n: Notice,
    count: boolean,
  ): Promise<number> {
    if (devices.length === 0) return 0;
    const cfg = pushConfig(this.env as unknown as Record<string, unknown>);
    if (!cfg) {
      this.log("warn", `push: not set up (no Apple key): "${n.body}" not sent`);
      return 0;
    }
    const nowS = Math.floor(Date.now() / 1000);
    if (!this.pushToken || nowS - this.pushToken.at > 50 * 60) this.pushToken = { token: await signToken(cfg, nowS), at: nowS };
    let sent = 0;
    for (const d of devices) {
      const badge = count ? d.badge + 1 : undefined;
      const { url, init } = pushRequest(cfg, d.env, d.token, { ...n, badge }, this.pushToken.token);
      let o: Outcome;
      try {
        const res = await fetch(url, init);
        o = outcome(res.status, await res.text());
      } catch (e) {
        o = { kind: "failed", reason: String(e) };
      }
      const who = d.install.slice(0, 8);
      if (o.kind === "ok") {
        sent++;
        this.sql.exec("INSERT OR IGNORE INTO told (collapse, install) VALUES (?, ?)", n.collapse, d.install);
        this.sql.exec("UPDATE devices SET lastOk = ?, badge = ? WHERE install = ?", nowS, badge ?? d.badge, d.install);
        this.log("info", `push to ${who}: "${n.body}"${n.quiet ? " (update)" : ""}`);
      } else if (o.kind === "gone") {
        this.sql.exec("DELETE FROM devices WHERE install = ?", d.install);
        this.sql.exec("DELETE FROM told WHERE install = ?", d.install);
        this.log("info", `push: phone ${who} gone (${o.reason}), removed`);
      } else {
        this.log("warn", `push to ${who} failed: ${o.reason}`);
      }
    }
    return sent;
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
      if (newer || code === 4000) this.log("info", `previous hub connection closed (code ${code})`);
      else this.log("warn", `hub disconnected (code ${code})`);
      if (this.sockets("hub").filter((s) => s !== ws).length === 0) {
        this.toApps({ t: "hub", online: false, lastSeen: this.lastSeen() });
      }
    } else {
      this.log("info", `Juno disconnected (${this.sockets("app").filter((s) => s !== ws).length} open)`);
      if (this.sockets("app").filter((s) => s !== ws).length === 0) await this.ctx.storage.setAlarm(Date.now() + LIVE_OFF_DELAY_MS);
    }
  }

  async webSocketError(ws: WebSocket): Promise<void> {
    await this.webSocketClose(ws, 1011);
  }

  /// Fires 30 s after the last app left: tell the hub to stop the live stream.
  async alarm(): Promise<void> {
    if (this.sockets("app").length === 0) this.toHub({ t: "live", on: false });
  }
}
