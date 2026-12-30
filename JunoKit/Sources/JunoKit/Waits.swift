import Foundation

/// How long things wait, for everything between the apps, the hub and the server (docs/MESSAGES.md).
public enum Waits {
    /// A press may take this long to reach whoever carries it out. Later than that, it's refused.
    public static let reach: TimeInterval = 5
    /// `made` and `now`: by `Ticks`.
    public static func isLate(_ made: Int64, now: Int64 = Ticks.now()) -> Bool { now - made > Int64(reach * 1000) }
    /// The hub speaks every 5 s while asked to. Two missed, and a little over.
    static let heardLately: TimeInterval = 12
    /// `POST /cmd` is answered within 20 s.
    public static let answer: TimeInterval = 25
}

/// Milliseconds on this device's own clock: it never jumps, and goes on while the device sleeps.
public enum Ticks {
    public static func now() -> Int64 { Int64(clock_gettime_nsec_np(CLOCK_MONOTONIC) / 1_000_000) }
}
