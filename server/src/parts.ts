// What the van's modules share. The Durable Object (van.ts) makes it and gives it to each: the storage, the clock and the
// ways to send. So each can be tested without the object.

import type { Can, ToApp, ToHub } from "./protocol";

export type Level = "info" | "warn" | "error";

/// What the object wakes up for (van.ts, "Jobs").
export type Job = "liveOff" | "deliver" | "presses";

export interface Parts {
  sql: SqlStorage;
  now(): number; // Unix ms
  get<T>(key: string): T | null; // single values by name (the `kv` table)
  put(key: string, value: unknown): void;
  log(lvl: Level, text: string): void; // the server's own line, beside the hub's
  toApps(msg: ToApp): void;
  toHub(msg: ToHub): boolean; // false: the hub isn't connected
  hubCan(what: Can): boolean; // whether the connected hub understands it
  tell(install: string, id: string, text: string): void; // a notification to one phone, about a press on the van's buttons
  job(name: Job, at: number | null): void; // when the object is to wake up for it, Unix ms; null: not at all
}

/// How every log line about a command starts, on every side, so `task trace` can follow it (docs/HUB.md,
/// "Seeing what happened"): the first 8 letters and digits of its id.
export const cmd = (id: unknown) =>
  `cmd ${
    String(id ?? "")
      .toLowerCase()
      .replace(/[^a-z0-9]/g, "")
      .slice(0, 8) || "no-id"
  }`;
