// The hub's and the apps' connections (docs/MESSAGES.md, "Here, lost, not known"): which socket is the hub's, when it was last
// heard, and whether it's being asked to speak. It says so; what it means is the apps' to decide, all by one rule in JunoKit.

import type { Level, Parts } from "./parts";
import type { Can, Heard, ToApp, ToHub } from "./protocol";
import { WAITS } from "./times";

export type Role = "hub" | "app";

/// What's kept with a hub's socket while the object sleeps.
interface HubSocket {
  n: number; // goes up with each one: the highest is the hub's newest
  boot?: string;
  can?: Can[];
  asked?: number; // Unix ms since when it's been asked to speak every few seconds
}

interface Needs {
  now(): number;
  sockets(role: Role): WebSocket[];
  job: Parts["job"];
  jobAt(name: "liveOff"): number | null;
  lastSeen(): number | null; // Unix s, kept at most once a minute
  log(lvl: Level, text: string): void;
}

export class Sessions {
  private heardAt = 0; // Unix ms; 0: not since this object woke up
  private readonly wokeAt: number;

  constructor(private p: Needs) {
    this.wokeAt = p.now();
  }

  // ---- The hub's socket

  private kept(ws: WebSocket): HubSocket {
    return (ws.deserializeAttachment() as HubSocket | null) ?? { n: 0 };
  }

  private keep(ws: WebSocket, change: Partial<HubSocket>): void {
    ws.serializeAttachment({ ...this.kept(ws), ...change } satisfies HubSocket);
  }

  /// The newest: an older one can still be closing after a restart or a Starlink handover.
  hub(): WebSocket | null {
    let newest: WebSocket | null = null;
    for (const ws of this.p.sockets("hub")) if (!newest || this.kept(ws).n > this.kept(newest).n) newest = ws;
    return newest;
  }

  /// Before the socket is accepted: the ones there now make way for it.
  replaceHub(): number {
    const old = this.p.sockets("hub");
    const n = 1 + Math.max(0, ...old.map((ws) => this.kept(ws).n));
    for (const ws of old) ws.close(4000, "replaced");
    return n;
  }

  opened(ws: WebSocket, n: number): void {
    ws.serializeAttachment({ n } satisfies HubSocket);
  }

  greeted(ws: WebSocket, boot: string, can: Can[]): void {
    this.keep(ws, { boot, can });
  }

  boot(ws: WebSocket): string {
    return this.kept(ws).boot ?? "unknown";
  }

  hubCan(what: Can): boolean {
    const ws = this.hub();
    return !!ws && (this.kept(ws).can ?? []).includes(what);
  }

  heard(): void {
    this.heardAt = this.p.now();
  }

  /// What an app needs to tell whether the hub is here, lost or not known.
  state(): Heard {
    const now = this.p.now();
    const lastSeen = this.p.lastSeen();
    const heard = this.heardAt || (lastSeen ?? 0) * 1000;
    const hub = this.hub();
    const asked = hub ? this.kept(hub).asked : undefined;
    return {
      now,
      heardMs: heard ? Math.max(0, now - heard) : null,
      // What it said before this object woke up is known to the minute at best, so the asking counts from then too: a hub
      // that speaks is never taken for lost.
      askedMs: asked === undefined ? null : now - Math.max(asked, this.wokeAt),
    };
  }

  // ---- Asking the hub to speak

  send(ws: WebSocket, msg: ToHub | ToApp): void {
    try {
      ws.send(JSON.stringify(msg));
    } catch {
      // Closed under us; its close handler tidies up.
    }
  }

  private ask(on: boolean): void {
    const hub = this.hub();
    if (!hub || (this.kept(hub).asked !== undefined) === on) return;
    this.keep(hub, { asked: on ? this.p.now() : undefined });
    this.send(hub, { t: "live", on });
  }

  /// The hub has said hello: it speaks if someone's watching already.
  hubIsBack(): void {
    if (this.p.sockets("app").length || (this.p.jobAt("liveOff") ?? 0) > this.p.now()) this.ask(true);
  }

  appOpened(): void {
    this.p.job("liveOff", null);
    this.ask(true);
  }

  /// The last app's live view closed.
  appsGone(): void {
    this.p.job("liveOff", this.p.now() + WAITS.watched);
  }

  /// Someone asked for the snapshot and will again: watching, for a while after each time. Moved seldom, as each move is
  /// written.
  watched(): void {
    if (this.p.sockets("app").length) return;
    const now = this.p.now();
    if ((this.p.jobAt("liveOff") ?? 0) < now + WAITS.watched / 2) this.p.job("liveOff", now + WAITS.watched);
    this.ask(true);
  }

  /// `liveOff` is due.
  watchedEnough(): void {
    if (this.p.sockets("app").length === 0) this.ask(false);
  }
}
