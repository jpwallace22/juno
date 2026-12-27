// What a press on the van's buttons means and how it's worded: plain functions, no network. The one place the server
// decides something itself, as Ram's cloud has no hub to do it (docs/MESSAGES.md, "The van").

import { type Do, RamError } from "./ram";

/// How long things may take, in milliseconds. Tests shorten them.
export const TIMES = {
  late: 5_000, // tapped longer ago than this: refused, so a stalled press never runs late
  signIn: 20_000, // not on its way to Ram by then: not sent
  askFast: 1_000, // how often Ram is asked how it went ...
  fastFor: 15_000, // ... at first ...
  askSlow: 3_000, // ... and then
  giveUp: 60_000,
};
const START_S = 15 * 60; // how long a remote start runs

export type Press = { id: string; do: Do; at: number; from: string };
export type State = "pending" | "done" | "failed" | "no-answer";
export type Why = "late" | "ram-down" | "ram-sign-in" | "refused";
export type Result = { state: State; why?: Why };

export const WORDS: Record<Why, string> = {
  late: "Too late",
  "ram-down": "Ram is down",
  "ram-sign-in": "Ram sign-in",
  refused: "The van refused",
};

/// The press in a message; null if it isn't one.
export function pressIn(b: unknown): Press | null {
  const m = (b ?? {}) as Record<string, unknown>;
  if (typeof m.id !== "string" || !m.id || m.id.length > 64 || typeof m.at !== "number") return null;
  if (m.do !== "lock" && m.do !== "unlock" && m.do !== "start" && m.do !== "stop") return null;
  const from = typeof m.from === "string" && /^(phone|watch)( [0-9a-z]{1,8})?$/i.test(m.from) ? m.from : "an app";
  return { id: m.id, do: m.do, at: m.at, from };
}

/// Too long ago; or ahead of the server's clock, so there's no telling how long ago.
export const isLate = (at: number, now: number): boolean => Math.abs(now - at) > TIMES.late;

/// "Failed" means it didn't happen. If that isn't certain, it's `no-answer`.
export function resultOf(e: unknown): Result {
  const kind = e instanceof RamError ? e.kind : "unsure";
  if (kind === "down") return { state: "failed", why: "ram-down" };
  if (kind === "sign-in") return { state: "failed", why: "ram-sign-in" };
  if (kind === "refused") return { state: "failed", why: "refused" };
  return { state: "no-answer" };
}

/// When a remote start ends, Unix seconds, after a command that worked at `now`. Null: none is running.
export function startEnds(what: Do, now: number, until: number | null): number | null {
  if (what === "start") return now + START_S;
  return what === "stop" ? null : until;
}
