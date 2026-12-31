// Messages between the hub, the server and Juno (docs/MESSAGES.md). JSON over WebSockets.
// Times are Unix seconds unless named otherwise.

import type { State, Why } from "./lock";

/// One card per device; each has `age` in seconds (null = never heard). Built by the hub.
export type Snapshot = Record<string, unknown>;

/// A per-minute history row from the hub:
/// [minute, soc, centiV, deciA, solarW, yieldDaWh, fridgeDeciF, propaneMM, heaterRoom,
///  heaterState, heaterFlags, dishState, dishLatencyMs, co2Ppm, fanSpeed, fanMode,
///  usedW, chargerState, dishDeciW, fanDeciW]; minute = Unix seconds / 60; null = unknown.
///  (Newer values are added at the end: older rows are shorter.)
export type HistoryRow = (number | null)[];
/// One column of history over a while: how many rows had it, its lowest and highest with their minutes, and its sum.
export type HistorySpan = { n: number; lo?: number; loAt?: number; hi?: number; hiAt?: number; sum?: number };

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

/// A problem that's on now, as a hub with `problemsNow` lists it. `id` is its own for its whole life, through restarts.
export interface ProblemOn extends Pick<ProblemChange, "key" | "title" | "tap" | "level" | "text" | "late"> {
  id: string;
  since: number;
  reminded: number; // how often it has reminded
}

/// Something that happened and was over at once, such as a crash.
export interface Happened extends Pick<ProblemChange, "key" | "title" | "tap" | "level" | "text" | "late"> {
  id: string;
  at: number;
}

/// What a side understands beyond the first version of these messages, in `hello` and `welcome`. Missing: none of it.
export type Can = "settingsAt" | "problemsNow";

export type FromHub =
  | { t: "hello"; boot: string; fw: string; reset: string; up: number; cfg: number; can?: Can[]; h?: unknown }
  | { t: "beat"; at: number; s: Snapshot; h?: unknown }
  /// `keep`: a press moved on, so it's saved at once.
  | { t: "snap"; at: number; s: Snapshot; h?: unknown; keep?: boolean }
  | { t: "hist"; rows: HistoryRow[] }
  /// The hub restoring its history after a restart: rows with after < minute < before, oldest first,
  /// up to `max` (capped).
  | { t: "histReq"; after: number; before: number; max?: number }
  /// The problem catalogue (the notification switches), once per connection.
  | { t: "problemKinds"; kinds: ProblemKind[] }
  /// The hub screen's "Send test notification".
  | { t: "notifyTest" }
  /// Phones that showed these problem episodes themselves over Bluetooth (Starlink was off).
  | { t: "told"; items: { id?: string; episode?: number; install: string }[] }
  /// Problem changes (docs/NOTIFICATIONS.md): started, cleared, reminder. The hub's words and level.
  | { t: "problems"; changes: ProblemChange[] }
  /// In place of `problems`, from a hub that can: everything that's on, and what's over since the server last had the list.
  | { t: "problemsNow"; on: ProblemOn[]; over: { id: string; text: string }[]; happened: Happened[] }
  /// Log lines (`task logs`): [id (per boot), at, level, text], oldest first.
  | { t: "log"; lines: [number, number, string, string][] }
  | AskClock
  /// The last 24 hours for Juno's sparklines (the hub's series, lows and highs): after welcome and each
  /// time it changes, about once a minute.
  | { t: "day"; [key: string]: unknown }
  /// The hub's settings (it owns them): sent on connect and after any change.
  | { t: "settings"; v: number; [key: string]: unknown };

/// What a command asks of a device, passed on exactly as sent: the heater or the fan.
export interface Command {
  heater?: Record<string, unknown>;
  fan?: Record<string, unknown>;
}

/// `made`: when, in the server's clock, Unix ms. Missing from an old app.
type Cmd = { t: "cmd"; id: string; made?: number } & Command;

/// What's the time there? Answered at once with `mine` as it was sent, and `now`, Unix ms.
type AskClock = { t: "clock"; mine: number };
type Clock = AskClock & { now: number };

export type FromApp = Cmd | AskClock;

export type ToHub =
  | { t: "welcome"; histUpTo: number; cfg: number; logsUpTo: number; problemsUpTo: number; can: Can[] }
  /// The `over` and `happened` it has from `problemsNow`, by id: the hub can forget them.
  | { t: "problemsHad"; ids: string[] }
  | { t: "live"; on: boolean }
  | Cmd
  | Clock
  | { t: "settings"; v: number; [key: string]: unknown }
  /// A page of history for a histReq; `more`: there may be more after the last row (ask again).
  | { t: "history"; rows: HistoryRow[]; more: boolean };

/// For telling whether the hub is here, lost or not known (JunoKit's rule). In ms, by the server's clock.
export interface Heard {
  now: number;
  heardMs: number | null; // how long ago the hub was last heard; null: never
  askedMs: number | null; // how long it's been asked to speak every few seconds; null: it isn't, or isn't connected
}

export type ToApp =
  | ({
      t: "state";
      snapshot: Snapshot | null;
      at: number | null;
      lastSeen: number | null;
      hubOnline: boolean;
      health: unknown;
    } & Heard)
  | Clock
  | { t: "snap"; at: number; s: Snapshot; h?: unknown }
  | { t: "hub"; online: boolean; lastSeen: number | null }
  /// A press it can't pass on, so it never happens.
  | { t: "refused"; id: string; why: string; lastSeen?: number | null }
  | { t: "settings"; v: number; [key: string]: unknown }
  /// The hub's last `day` (kept, so a Juno that connects gets it straight away).
  | { t: "day"; [key: string]: unknown }
  /// The hub's notification catalogue (kept, sent on connect): Juno builds its switches from it.
  | { t: "problemKinds"; kinds: ProblemKind[] };

/// GET /van, and in a `vanAck`: what the server knows of the van.
export interface VanNow {
  /// The server's clock, Unix ms: the app sends `at` by it.
  now: number;
  /// When a remote start from Juno ends, Unix seconds. Missing when there's none.
  until?: number;
  /// The press asked about.
  last?: { id: string; do: string; at: number; state: State; why?: Why; words?: string };
}

/// The answer to POST /van: two lines, or only the second if it's settled already.
export type ToPresser = { t: "vanTaken"; id: string } | { t: "vanAck"; id: string; ok: boolean; van: VanNow };
