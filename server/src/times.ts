// How long things wait, for everything between the apps, the server and the hub (docs/MESSAGES.md).

export const WAITS = {
  /// A press may take this long to reach whoever carries it out. Later than that, it's refused.
  reach: 5_000,
  /// The hub goes on speaking this long after the last sign that someone is watching.
  watched: 30_000,
  /// When a press that's to be told of is looked at again, in case a restart cut it off: after the longest one takes ...
  pressOver: 120_000,
  /// ... and again, while one is still under way.
  pressAgain: 30_000,
};

/// Made too long ago; or ahead of this clock, so there's no telling how long ago.
export const isLate = (made: number, now: number): boolean => Math.abs(now - made) > WAITS.reach;
