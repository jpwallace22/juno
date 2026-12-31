// Copies of the hub's data, kept to show while the van is offline: the latest snapshot, history, the 24-hour graphs, health
// and everyone's log lines. Nothing here is decided by them (docs/ARCHITECTURE.md, "Who owns which data").

import type { Level, Parts } from "./parts";
import type { HistoryRow, HistorySpan, Snapshot } from "./protocol";

const KEEP_HISTORY_MIN = 100 * 24 * 60;
const SAVE_SNAPSHOT_EVERY_MS = 60_000; // live snaps arrive every 5 s; persist at most once a minute
const MAX_HISTORY_ROWS = 7 * 24 * 60;
const MAX_RESTORE_PAGE = 240; // rows per history page to the hub (it parses each in a few KB)
const KEEP_LOGS_S = 100 * 24 * 3600; // log lines and health samples: 100 days ...
const MAX_LOG_LINES = 250_000; // ... and at most this many lines
const HEALTH_EVERY_S = 5 * 60;
const MAX_LOG_TEXT = 500; // characters
const MAX_LOG_READ = 5000; // lines per GET /logs

export class Copies {
  private lastSnapshotSave = 0;
  private lastSeenSave = 0;

  constructor(private p: Parts) {}

  // ---- Logs

  /// The server's own log line (src "server"), beside the hub's.
  log(lvl: Level, text: string): void {
    this.p.sql.exec(
      "INSERT INTO logs (at, src, lvl, text) VALUES (?, 'server', ?, ?)",
      Math.floor(this.p.now() / 1000),
      lvl,
      text,
    );
    this.pruneLogs();
  }

  /// Someone else's lines, `[id, at, level, text]`: each kept once, however often it's sent.
  keepLogs(src: string, boot: string, lines: unknown[]): void {
    const now = Math.floor(this.p.now() / 1000);
    for (const l of lines) {
      if (!Array.isArray(l) || typeof l[0] !== "number") continue;
      const [id, at, lvl, text] = l;
      this.p.sql.exec(
        "INSERT OR IGNORE INTO logs (at, src, boot, id, lvl, text) VALUES (?, ?, ?, ?, ?, ?)",
        Math.min(Number(at) || now, now),
        src,
        boot,
        id,
        String(lvl),
        String(text).slice(0, MAX_LOG_TEXT),
      );
    }
    this.pruneLogs();
  }

  private pruneLogs(): void {
    this.p.sql.exec("DELETE FROM logs WHERE at < ?", Math.floor(this.p.now() / 1000) - KEEP_LOGS_S);
    this.p.sql.exec("DELETE FROM logs WHERE seq <= (SELECT MAX(seq) FROM logs) - ?", MAX_LOG_LINES);
  }

  /// The newest line it has of one hub boot, or of one app's queue.
  logsUpTo(boot: string): number {
    return this.p.sql.exec<{ m: number | null }>("SELECT MAX(id) AS m FROM logs WHERE boot = ?", boot).one().m ?? 0;
  }

  readLogs(since: number, until: number) {
    return this.p.sql
      .exec(
        "SELECT at, src, boot, lvl, text FROM logs WHERE at >= ? AND at <= ? ORDER BY at, seq LIMIT ?",
        since,
        until,
        MAX_LOG_READ,
      )
      .toArray();
  }

  // ---- The snapshot and when the hub was heard

  seen(force = false): void {
    const now = this.p.now();
    if (force || now - this.lastSeenSave >= 60_000) {
      this.lastSeenSave = now;
      this.p.put("lastSeen", Math.floor(now / 1000));
    }
  }

  lastSeen(): number | null {
    return this.p.get<number>("lastSeen");
  }

  saveSnapshot(at: number, s: Snapshot, health: unknown, force: boolean): void {
    const now = this.p.now();
    if (!force && now - this.lastSnapshotSave < SAVE_SNAPSHOT_EVERY_MS) return;
    this.lastSnapshotSave = now;
    this.p.put("snapshot", s);
    this.p.put("snapshotAt", at);
    if (health !== undefined) {
      this.p.put("health", health);
      // A sample every 5 minutes, kept as long as the logs, for trends (memory, signal, uptime).
      const t = Math.floor(now / 1000);
      const last = this.p.sql.exec<{ m: number | null }>("SELECT MAX(at) AS m FROM health").one().m ?? 0;
      if (t - last >= HEALTH_EVERY_S) {
        this.p.sql.exec("INSERT OR REPLACE INTO health (at, h) VALUES (?, ?)", t, JSON.stringify(health));
        this.p.sql.exec("DELETE FROM health WHERE at < ?", t - KEEP_LOGS_S);
      }
    }
  }

  readHealth(since: number) {
    return this.p.sql
      .exec<{ at: number; h: string }>("SELECT at, h FROM health WHERE at >= ? ORDER BY at", since)
      .toArray()
      .map((r) => ({ at: r.at, h: JSON.parse(r.h) as unknown }));
  }

  // ---- History

  keepHistory(added: HistoryRow[]): void {
    for (const row of added) {
      if (!Array.isArray(row) || typeof row[0] !== "number") continue;
      this.p.sql.exec("INSERT OR REPLACE INTO history (minute, row) VALUES (?, ?)", row[0], JSON.stringify(row));
    }
    const newest = this.p.sql.exec<{ m: number | null }>("SELECT MAX(minute) AS m FROM history").one().m ?? 0;
    this.p.sql.exec("DELETE FROM history WHERE minute < ?", newest - KEEP_HISTORY_MIN);
  }

  historyUpTo(): number {
    return this.p.sql.exec<{ m: number | null }>("SELECT MAX(minute) AS m FROM history").one().m ?? 0;
  }

  readHistory(since: number): HistoryRow[] {
    return this.p.sql
      .exec<{ row: string }>(
        "SELECT row FROM history WHERE minute > ? ORDER BY minute LIMIT ?",
        since,
        MAX_HISTORY_ROWS,
      )
      .toArray()
      .map((r) => JSON.parse(r.row) as HistoryRow);
  }

  /// The last row up to each of these minutes (in order), as far back as the one before it. Null where there's none.
  rowsAt(at: number[]): (HistoryRow | null)[] {
    return at.map((minute, i) => {
      const r = this.p.sql
        .exec<{ row: string }>(
          "SELECT row FROM history WHERE minute > ? AND minute <= ? ORDER BY minute DESC LIMIT 1",
          at[i - 1] ?? 0,
          minute,
        )
        .toArray()[0];
      return r ? (JSON.parse(r.row) as HistoryRow) : null;
    });
  }

  /// One column between each two of these minutes: its lowest, highest and sum. What the column is, only the hub and the
  /// apps know. One pass over the rows, as the free plan counts each one read.
  spans(col: number, at: number[]): HistorySpan[] {
    const out: HistorySpan[] = at.slice(1).map(() => ({ n: 0 }));
    let i = 0;
    for (const { minute, v } of this.p.sql.exec<{ minute: number; v: number | null }>(
      "SELECT minute, json_extract(row, ?) AS v FROM history WHERE minute >= ? AND minute < ? ORDER BY minute",
      `$[${col}]`,
      at[0],
      at[at.length - 1],
    )) {
      if (typeof v !== "number") continue;
      while (minute >= at[i + 1]) i++;
      const s = out[i];
      if (s.lo === undefined || v < s.lo) [s.lo, s.loAt] = [v, minute];
      if (s.hi === undefined || v > s.hi) [s.hi, s.hiAt] = [v, minute];
      s.sum = (s.sum ?? 0) + v;
      s.n++;
    }
    return out;
  }

  /// A page for a hub that lost its own.
  historyPage(after: number, before: number, most: number): { rows: HistoryRow[]; more: boolean } {
    const max = Math.min(Math.max(1, most || MAX_RESTORE_PAGE), MAX_RESTORE_PAGE);
    const rows = this.p.sql
      .exec<{ row: string }>(
        "SELECT row FROM history WHERE minute > ? AND minute < ? ORDER BY minute LIMIT ?",
        after,
        before,
        max,
      )
      .toArray()
      .map((r) => JSON.parse(r.row) as HistoryRow);
    return { rows, more: rows.length === max };
  }
}
