// How long things wait, for everything between the apps, the server and the hub (docs/MESSAGES.md).

export const WAITS = {
  /// A press may take this long to reach whoever carries it out. Later than that, it's refused.
  reach: 5_000,
  /// POST /cmd: how long it waits for the hub's ack. Reaching a device takes 3-10 s.
  ack: 20_000,
  /// The hub goes on speaking this long after the last sign that someone is watching.
  watched: 30_000,
};

/// Made too long ago; or ahead of this clock, so there's no telling how long ago.
export const isLate = (made: number, now: number): boolean => Math.abs(now - made) > WAITS.reach;
