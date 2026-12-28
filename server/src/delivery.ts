// Notifications (docs/NOTIFICATIONS.md). Nothing here knows a problem by name: the hub sends its title, words, level and tap
// target; this keeps the ledger (never twice), the phones and their badges, and does the sending.

import type { Parts } from "./parts";
import type { ProblemChange } from "./protocol";
import { type Notice, type Outcome, outcome, type Env as PushEnv, pushConfig, pushRequest, signToken } from "./push";

/// A phone with Juno, registered for push.
type Phone = { install: string; token: string; env: PushEnv; badge: number };

export class Delivery {
  /// Apple's sign-in token, reused for 50 minutes (Apple limits how often a new one is made).
  private pushToken: { token: string; at: number } | null = null;

  constructor(
    private p: Parts,
    private env: Record<string, unknown>,
  ) {}

  /// A phone with Juno: its push token, registered (again) on every launch.
  register(install: string, token: string, env: PushEnv): void {
    const known = this.p.sql.exec("SELECT 1 FROM devices WHERE install = ?", install).toArray().length > 0;
    this.p.sql.exec(
      "INSERT INTO devices (install, token, env, added) VALUES (?, ?, ?, ?) ON CONFLICT (install) DO UPDATE SET token = excluded.token, env = excluded.env",
      install,
      token,
      env,
      Math.floor(this.p.now() / 1000),
    );
    if (!known) this.p.log("info", `push: phone ${install.slice(0, 8)} registered (${env})`);
  }

  /// Juno opened on this phone: its badge back to zero (each phone's own).
  opened(install: string): void {
    this.p.sql.exec("UPDATE devices SET badge = 0 WHERE install = ?", install);
  }

  /// A test notification to every phone; how many Apple took.
  test(): Promise<number> {
    return this.sendTo(this.devices(), this.testNotice(), true);
  }

  open() {
    return this.p.sql.exec("SELECT key, startedAt FROM episodes WHERE open = 1 ORDER BY startedAt").toArray();
  }

  problemsUpTo(boot: string): number {
    return this.p.get<number>(`problemsUpTo:${boot}`) ?? 0;
  }

  /// Phones that showed a problem themselves over Bluetooth while Starlink was off (sent before the problems, so the push
  /// skips them). The episode may not be known here yet.
  told(boot: string, items: { episode: number; install: string }[]): void {
    for (const t of items) {
      if (typeof t?.episode !== "number" || typeof t.install !== "string") continue;
      this.p.sql.exec(
        "INSERT OR IGNORE INTO toldOverBluetooth (boot, episode, install) VALUES (?, ?, ?)",
        boot,
        t.episode,
        t.install,
      );
      const row = this.p.sql
        .exec<{ collapse: string }>("SELECT collapse FROM episodes WHERE boot = ? AND episode = ?", boot, t.episode)
        .toArray()[0];
      if (row) this.p.sql.exec("INSERT OR IGNORE INTO told (collapse, install) VALUES (?, ?)", row.collapse, t.install);
      this.p.log("info", `problem episode ${t.episode}: phone ${t.install.slice(0, 8)} told over Bluetooth`);
    }
  }

  private testNotice(): Notice {
    return {
      title: "Juno",
      body: "Test notification from Juno",
      level: "normal",
      tap: "hub",
      key: "test",
      collapse: `test.${this.p.now()}`,
    };
  }

  private devices(): Phone[] {
    return this.p.sql.exec("SELECT install, token, env, badge FROM devices").toArray() as unknown as Phone[];
  }

  async problemChange(boot: string, c: ProblemChange): Promise<void> {
    if (typeof c?.episode !== "number" || typeof c.key !== "string") return;
    const upTo = this.p.get<number>(`problemsUpTo:${boot}`) ?? 0;
    if (c.id > upTo) this.p.put(`problemsUpTo:${boot}`, c.id);
    const notify = this.p.get<{ notify?: Record<string, boolean> }>("settings")?.notify?.[c.key] !== false;
    const body = c.late ? `${c.text} (at ${c.late})` : c.text;
    const row = this.p.sql
      .exec<{ collapse: string; open: number; notified: number }>(
        "SELECT collapse, open, notified FROM episodes WHERE boot = ? AND episode = ?",
        boot,
        c.episode,
      )
      .toArray()[0];
    const notice = (collapse: string): Notice => ({
      title: c.title,
      body,
      level: c.level,
      tap: c.tap,
      key: c.key,
      collapse,
    });

    if (c.type === "started") {
      if (row) return; // a resend
      // Still open from before the hub restarted: the same problem continuing, not a new one.
      const prior = this.p.sql
        .exec<{ boot: string; episode: number; collapse: string; notified: number }>(
          "SELECT boot, episode, collapse, notified FROM episodes WHERE key = ? AND open = 1",
          c.key,
        )
        .toArray()[0];
      if (prior) {
        this.p.sql.exec("UPDATE episodes SET open = 0 WHERE boot = ? AND episode = ?", prior.boot, prior.episode);
        this.p.sql.exec(
          "INSERT INTO episodes (boot, episode, key, collapse, open, notified, startedAt) VALUES (?, ?, ?, ?, 1, ?, ?)",
          boot,
          c.episode,
          c.key,
          prior.collapse,
          prior.notified,
          c.at,
        );
        this.p.log("info", `problem ${c.key}: continues after a hub restart (not notified again)`);
        return;
      }
      const collapse = `${c.key}.${boot}.${c.episode}`;
      this.p.sql.exec(
        "INSERT INTO episodes (boot, episode, key, collapse, open, notified, startedAt) VALUES (?, ?, ?, ?, 1, 0, ?)",
        boot,
        c.episode,
        c.key,
        collapse,
        c.at,
      );
      // Phones that already showed it over Bluetooth (told before the problem itself arrived).
      this.p.sql.exec(
        "INSERT OR IGNORE INTO told (collapse, install) SELECT ?, install FROM toldOverBluetooth WHERE boot = ? AND episode = ?",
        collapse,
        boot,
        c.episode,
      );
      if (this.p.sql.exec("SELECT 1 FROM told WHERE collapse = ?", collapse).toArray().length)
        this.p.sql.exec("UPDATE episodes SET notified = 1 WHERE boot = ? AND episode = ?", boot, c.episode);
      if (!notify) return this.p.log("info", `problem ${c.key}: started (notifications off for it)`);
      const sent = await this.sendTo(this.untold(collapse), notice(collapse), true);
      if (sent) this.p.sql.exec("UPDATE episodes SET notified = 1 WHERE boot = ? AND episode = ?", boot, c.episode);
      return;
    }
    if (!row?.open) return; // unknown, or already over
    if (c.type === "reminder") {
      if (notify) await this.sendTo(this.devices(), notice(row.collapse), true);
      return;
    }
    // cleared: the same notification, updated quietly, on the phones that were told
    this.p.sql.exec("UPDATE episodes SET open = 0 WHERE boot = ? AND episode = ?", boot, c.episode);
    if (!row.notified) return;
    const told = this.p.sql
      .exec<{ install: string }>("SELECT install FROM told WHERE collapse = ?", row.collapse)
      .toArray()
      .map((r) => r.install);
    await this.sendTo(
      this.devices().filter((d) => told.includes(d.install)),
      { ...notice(row.collapse), quiet: true },
      false,
    );
  }

  /// Phones not yet told about this episode (over Bluetooth, or a push already).
  private untold(collapse: string) {
    const told = new Set(
      this.p.sql
        .exec<{ install: string }>("SELECT install FROM told WHERE collapse = ?", collapse)
        .toArray()
        .map((r) => r.install),
    );
    return this.devices().filter((d) => !told.has(d.install));
  }

  /// Sends to each phone; returns how many Apple accepted. `count`: a new notification (the badge goes
  /// up); an update (a clear) leaves it.
  private async sendTo(devices: Phone[], n: Notice, count: boolean): Promise<number> {
    if (devices.length === 0) return 0;
    const cfg = pushConfig(this.env);
    if (!cfg) {
      this.p.log("warn", `push: not set up (no Apple key): "${n.body}" not sent`);
      return 0;
    }
    const nowS = Math.floor(this.p.now() / 1000);
    if (!this.pushToken || nowS - this.pushToken.at > 50 * 60)
      this.pushToken = { token: await signToken(cfg, nowS), at: nowS };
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
        this.p.sql.exec("INSERT OR IGNORE INTO told (collapse, install) VALUES (?, ?)", n.collapse, d.install);
        this.p.sql.exec(
          "UPDATE devices SET lastOk = ?, badge = ? WHERE install = ?",
          nowS,
          badge ?? d.badge,
          d.install,
        );
        this.p.log("info", `push to ${who}: "${n.body}"${n.quiet ? " (update)" : ""}`);
      } else if (o.kind === "gone") {
        this.p.sql.exec("DELETE FROM devices WHERE install = ?", d.install);
        this.p.sql.exec("DELETE FROM told WHERE install = ?", d.install);
        this.p.log("info", `push: phone ${who} gone (${o.reason}), removed`);
      } else {
        this.p.log("warn", `push to ${who} failed: ${o.reason}`);
      }
    }
    return sent;
  }
}
