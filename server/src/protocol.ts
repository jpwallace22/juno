// Messages between the hub, the server and Juno (docs/HUB.md §8). JSON over WebSockets.
// Times are Unix seconds unless named otherwise.

/// One card per device; each has `age` in seconds (null = never heard). Built by the hub.
export type Snapshot = Record<string, unknown>;

/// A per-minute history row from the hub:
/// [minute, soc, centiV, deciA, solarW, yieldDaWh, fridgeDeciF, propaneMM, heaterRoom,
///  heaterState, heaterFlags, dishState, dishLatencyMs, co2Ppm]; minute = Unix seconds / 60; null = unknown.
///  (co2Ppm from the new hub only: older rows end at dishLatencyMs.)
export type HistoryRow = (number | null)[];

export type Level = "info" | "warning" | "urgent";

/// One notification in the hub's catalogue, and where its switch sits.
export interface ProblemKind {
  key: string;
  title: string;
  level: string;
  tap: string;
  group?: string;
  groupTitle?: string;
  name?: string;
}

/// One change to a problem, as the hub sends it. `late`: the van's time it happened, when it's sent late.
export interface ProblemChange {
  id: number; // per hub boot
  episode: number; // per hub boot: one start-to-clear
  type: "started" | "cleared" | "reminder";
  key: string;
  title: string;
  tap: string;
  level: "silent" | "normal" | "timeSensitive";
  text: string;
  at: number;
  late?: string;
}

export interface HubEvent {
  id: number; // per hub boot
  at: number;
  lvl: Level;
  rule: string;
  text: string;
}

export type FromHub =
  | { t: "hello"; boot: string; fw: string; reset: string; up: number; cfg: number; h?: unknown }
  | { t: "beat"; at: number; s: Snapshot; h?: unknown }
  | { t: "snap"; at: number; s: Snapshot; h?: unknown }
  | { t: "hist"; rows: HistoryRow[] }
  /// The hub restoring its history after a restart: rows with after < minute < before, oldest first,
  /// up to `max` (capped). Older hubs don't send it.
  | { t: "histReq"; after: number; before: number; max?: number }
  | ({ t: "event" } & HubEvent)
  /// The problem catalogue (the notification switches), once per connection.
  | { t: "problemKinds"; kinds: ProblemKind[] }
  /// The hub screen's "Send test notification".
  | { t: "notifyTest" }
  /// Phones that showed these problem episodes themselves over Bluetooth (Starlink was off).
  | { t: "told"; items: { episode: number; install: string }[] }
  /// Problem changes (docs/NOTIFICATIONS-PLAN.md): started, cleared, reminder. The hub's words and level.
  | { t: "problems"; changes: ProblemChange[] }
  /// Log lines (`task logs`): [id (per boot), at, level, text], oldest first. Older hubs don't send them.
  | { t: "log"; lines: [number, number, string, string][] }
  | { t: "ack"; id: string; ok: boolean; why?: string; heater?: unknown }
  /// The last 24 hours for Juno's sparklines (the hub's series, lows and highs): after welcome and each
  /// time it changes, about once a minute. Older hubs don't send it.
  | { t: "day"; [key: string]: unknown }
  /// The hub's settings (it owns them): sent on connect and after any change. Older hubs don't send it.
  | { t: "settings"; v: number; [key: string]: unknown };

export type FromApp = { t: "cmd"; id: string; heater: Record<string, unknown> };

export type ToHub =
  | { t: "welcome"; histUpTo: number; eventsUpTo: number; cfg: number; logsUpTo: number; problemsUpTo: number }
  | { t: "live"; on: boolean }
  | { t: "cmd"; id: string; heater: Record<string, unknown> }
  | { t: "settings"; v: number; [key: string]: unknown }
  /// A page of history for a histReq; `more`: there may be more after the last row (ask again).
  | { t: "history"; rows: HistoryRow[]; more: boolean };

export type ToApp =
  | { t: "state"; snapshot: Snapshot | null; at: number | null; lastSeen: number | null; hubOnline: boolean; health: unknown }
  | { t: "snap"; at: number; s: Snapshot; h?: unknown }
  | { t: "hub"; online: boolean; lastSeen: number | null }
  | ({ t: "event"; boot: string } & HubEvent)
  | { t: "ack"; id: string; ok: boolean; why?: string; heater?: unknown; lastSeen?: number | null }
  | { t: "settings"; v: number; [key: string]: unknown }
  /// The hub's last `day` (kept, so a Juno that connects gets it straight away).
  | { t: "day"; [key: string]: unknown }
  /// The hub's notification catalogue (kept, sent on connect): Juno builds its switches from it.
  | { t: "problemKinds"; kinds: ProblemKind[] };
