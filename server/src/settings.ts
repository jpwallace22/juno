// The server's copy of the hub's settings, and the edits made through it (docs/MESSAGES.md, "Settings").
// `combine` and `edited` are written twice, here and in firmware/lib/core/src/hub_settings.cpp. Both are tested from
// firmware/test/fixtures/settings.json.

import type { Parts } from "./parts";

export type Kept = {
  v: number;
  notify?: Record<string, boolean>;
  times?: Record<string, number>; // when each setting was last changed, Unix seconds; 0: on the hub, without the time
  timesV?: number; // the version `times` belongs to
  [key: string]: unknown;
};

const SWITCH = "notify/"; // each notification switch is a setting of its own: "notify/<key>"
const OWN = ["t", "v", "times", "timesV", "notify", "notifySet"]; // not settings themselves

/// Whether its times can be trusted. An older version changes `v` and leaves `timesV`.
const dated = (c: Kept) => (c.timesV ?? 0) === c.v;

function names(c: Kept): string[] {
  const off = Object.entries(c.notify ?? {}).filter(([, on]) => on === false);
  return [
    ...Object.keys(c).filter((k) => !OWN.includes(k)),
    ...off.map(([k]) => SWITCH + k),
    ...Object.keys(c.times ?? {}),
  ];
}

/// A setting's value; undefined: the default. For a switch, that's on.
function value(c: Kept, name: string): unknown {
  if (!name.startsWith(SWITCH)) return c[name] ?? undefined;
  return c.notify?.[name.slice(SWITCH.length)] === false ? false : undefined;
}

function build(values: Map<string, unknown>, v: number, times?: Record<string, number>): Kept {
  const out: Kept = { v };
  const notify: Record<string, boolean> = {};
  for (const [name, x] of values) {
    if (x === undefined) continue;
    if (name.startsWith(SWITCH)) notify[name.slice(SWITCH.length)] = false;
    else out[name] = x;
  }
  if (Object.keys(notify).length) out.notify = notify;
  return times ? { ...out, times, timesV: v } : out;
}

/// The same whatever order the fields are in.
function same(a: unknown, b: unknown): boolean {
  if (a === b) return true;
  if (typeof a !== "object" || typeof b !== "object" || !a || !b || Array.isArray(a) !== Array.isArray(b)) return false;
  const [x, y] = [a as Record<string, unknown>, b as Record<string, unknown>];
  const keys = Object.keys(x);
  return keys.length === Object.keys(y).length && keys.every((k) => k in y && same(x[k], y[k]));
}

const sameSettings = (a: Kept, b: Kept) =>
  [...names(a), ...names(b)].every((n) => a.times?.[n] === b.times?.[n] && same(value(a, n), value(b, n)));

/// One copy from the hub's and the server's: for each setting the later change, and on a tie the hub's. Doing it again with
/// either changes nothing.
export function combine(hub: Kept, server: Kept, now: number): Kept {
  const all = new Set([...names(hub), ...names(server)]);
  const newer = Math.max(hub.v, server.v);
  const values = new Map<string, unknown>();
  const at: Record<string, number> = {};

  if (!dated(hub) || !dated(server)) {
    // One was changed by a version that keeps no times: the higher version wins whole, and has times from now on. What only
    // the other had gets one too, or it would come back.
    const won = hub.v >= server.v ? hub : server;
    if (dated(won)) return won;
    for (const n of all) {
      values.set(n, value(won, n));
      at[n] = now;
    }
    return build(values, newer + 1, at);
  }

  for (const n of all) {
    const [h, s] = [hub.times?.[n], server.times?.[n]];
    const hubs = s === undefined || h === 0 || (h !== undefined && h >= s);
    values.set(n, value(hubs ? hub : server, n));
    let time = hubs ? h : s;
    if (h === 0) time = s && same(value(hub, n), value(server, n)) ? s : now; // someone was at the van
    if (time !== undefined) at[n] = time;
  }
  const out = build(values, newer, at);
  // A new version, unless this is what the one that's ahead has already.
  const [isHubs, isServers] = [sameSettings(out, hub), sameSettings(out, server)];
  if ((isHubs && isServers) || (isHubs && hub.v > server.v) || (isServers && server.v > hub.v)) return out;
  return build(values, newer + 1, at);
}

/// A copy with a change made to it. A whole `notify` map changes the switches that differ; `notifySet` the ones it names.
export function edited(from: Kept, change: Record<string, unknown>, now: number): Kept {
  const values = new Map(names(from).map((n) => [n, value(from, n)]));
  const changed = new Map<string, unknown>();
  for (const [k, x] of Object.entries(change)) if (!OWN.includes(k)) changed.set(k, x ?? undefined);
  if ("notify" in change) {
    const map = (change.notify ?? {}) as Record<string, boolean>;
    const off = (k: string) => (map[k] === false ? false : undefined);
    for (const k of new Set([...Object.keys(from.notify ?? {}), ...Object.keys(map)]))
      if (off(k) !== value(from, SWITCH + k)) changed.set(SWITCH + k, off(k));
  }
  for (const [k, on] of Object.entries((change.notifySet ?? {}) as Record<string, boolean>))
    changed.set(SWITCH + k, on === false ? false : undefined);

  const at = { ...from.times };
  for (const [n, x] of changed) {
    values.set(n, x);
    // Later than what it replaces, whatever the other side's clock said: whoever made it saw that.
    at[n] = Math.max(now, (at[n] ?? 0) + 1);
  }
  return build(values, from.v + 1, dated(from) ? at : undefined);
}

export class Settings {
  constructor(private p: Parts) {}

  now(): Kept | null {
    return this.p.get<Kept>("settings");
  }

  version(): number {
    return this.now()?.v ?? 0;
  }

  private nowS(): number {
    return Math.floor(this.p.now() / 1000);
  }

  /// To the hub. One that doesn't keep the times doesn't get them: it would pass them on after changing something.
  send(settings: Kept): void {
    if (this.p.hubCan("settingsAt")) {
      this.p.toHub({ t: "settings", ...settings });
      return;
    }
    const { times: _times, timesV: _timesV, ...rest } = settings;
    this.p.toHub({ t: "settings", ...rest });
  }

  /// An edit from an app, made to this copy and sent on to the hub.
  edit(change: Record<string, unknown>): number {
    const settings = edited(this.now() ?? { v: 0 }, change, this.nowS());
    this.p.put("settings", settings);
    this.send(settings);
    this.p.log("info", `settings v${settings.v} from Juno: ${JSON.stringify(change)}`);
    return settings.v;
  }

  /// The hub's copy, after `welcome` and on any change. It owns them: the result is what it says, but for what was changed
  /// here later, which it's sent.
  fromHub(settings: Kept): void {
    const theirs = { ...settings, v: settings.v ?? 0 };
    if (!this.p.hubCan("settingsAt")) {
      // No times: the higher version wins, whole.
      if (theirs.v < this.version()) return;
      this.p.put("settings", theirs);
      this.p.toApps({ t: "settings", ...theirs });
      return;
    }
    const all = combine(theirs, this.now() ?? { v: 0 }, this.nowS());
    this.p.put("settings", all);
    this.p.toApps({ t: "settings", ...all });
    if (all.v === theirs.v && sameSettings(all, theirs)) return;
    this.p.log("info", `settings v${all.v}: the hub's v${theirs.v} combined with what was here`);
    this.send(all);
  }
}
