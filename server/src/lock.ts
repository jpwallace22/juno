// What a press on the van's buttons means and how it's worded: plain functions, no network. The one place the server
// decides something itself, as Ram's cloud has no hub to do it (docs/MESSAGES.md, "The van").

import { type Do, RamError } from "./ram";

/// How long things may take with Ram, in milliseconds. Tests shorten them. A press that came too late: times.ts.
export const TIMES = {
  signIn: 20_000, // not on its way to Ram by then: not sent
  askFast: 1_000, // how often Ram is asked how it went ...
  fastFor: 15_000, // ... at first ...
  askSlow: 3_000, // ... and then
  giveUp: 60_000,
};
const START_S = 15 * 60; // how long a remote start runs

/// `tell`: the phone (its install id) to notify if it fails, as whoever pressed isn't looking. Missing for a tap.
export type Press = { id: string; do: Do; at: number; from: string; tell?: string };
export type State = "pending" | "done" | "failed" | "no-answer";
export type Why = "late" | "ram-down" | "ram-sign-in" | "refused";
export type Result = { state: State; why?: Why };

export const WORDS: Record<Why, string> = {
  late: "Too late",
  "ram-down": "Ram is down",
  "ram-sign-in": "Ram sign-in",
  refused: "The van refused",
};

const FAILED: Record<Do, string> = {
  start: "The engine didn't start",
  stop: "The engine didn't stop",
  lock: "The van didn't lock",
  unlock: "The van didn't unlock",
};
const UNSURE: Record<Do, string> = {
  start: "The engine may have started",
  stop: "The engine may have stopped",
  lock: "It may have locked",
  unlock: "It may have unlocked",
};
/// What the notification says of a press that didn't work.
export const failureText = (what: Do, r: Result): string =>
  r.state === "failed"
    ? `${FAILED[what]}${r.why ? `: ${WORDS[r.why]}` : ""}`
    : `No answer from the van. ${UNSURE[what]}`;

/// The press in a message; null if it isn't one.
export function pressIn(b: unknown): Press | null {
  const m = (b ?? {}) as Record<string, unknown>;
  if (typeof m.id !== "string" || !m.id || m.id.length > 64 || typeof m.at !== "number") return null;
  if (m.do !== "lock" && m.do !== "unlock" && m.do !== "start" && m.do !== "stop") return null;
  const from = typeof m.from === "string" && /^(phone|watch|siri)( [0-9a-z]{1,8})?$/i.test(m.from) ? m.from : "an app";
  const tell = typeof m.tell === "string" && m.tell && m.tell.length <= 64 ? { tell: m.tell } : {};
  return { id: m.id, do: m.do, at: m.at, from, ...tell };
}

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
