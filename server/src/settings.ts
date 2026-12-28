// The server's copy of the hub's settings, and the edits made through it (docs/MESSAGES.md, "Settings").

import type { Parts } from "./parts";

export type Kept = { v: number; notify?: Record<string, boolean>; [key: string]: unknown };

export class Settings {
  constructor(private p: Parts) {}

  now(): Kept | null {
    return this.p.get<Kept>("settings");
  }

  version(): number {
    return this.now()?.v ?? 0;
  }

  /// An edit: merged into the hub's copy (so changing one setting can't drop the others), with the next version, and sent on
  /// to the hub.
  edit(change: Record<string, unknown>): number {
    const v = this.version() + 1;
    const settings = { ...(this.now() ?? {}), ...change, v };
    this.p.put("settings", settings);
    this.p.toHub({ t: "settings", ...settings });
    this.p.log("info", `settings v${v} from Juno: ${JSON.stringify(change)}`);
    return v;
  }

  /// The hub owns its settings: keep its copy (unless one here is newer, waiting to reach it) and pass it to Juno.
  fromHub(settings: Kept): void {
    if ((settings.v ?? 0) < this.version()) return;
    this.p.put("settings", settings);
    this.p.toApps({ t: "settings", ...settings });
  }
}
