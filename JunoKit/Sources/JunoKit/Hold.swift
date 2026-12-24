import Foundation

/// Holding down a − or + button: one step at once, as a tap; then, held, steps that repeat until it's let go. The
/// hub screen's rule (firmware hold.h). Times are seconds since it was pressed. Tested in HoldTests.
public struct Hold: Equatable, Sendable {
    /// Held for two seconds, the timer's steps get bigger and the degrees' quicker. few: a handful of values
    /// (speed, gear), so slower.
    public enum Kind: Sendable { case timer, degrees, few }
    public struct Step: Equatable, Sendable { public let big: Bool }

    public static let wait = 0.4
    private static let long = 2.0
    private let kind: Kind
    private var next = Hold.wait
    private var repeated = false

    public init(_ kind: Kind) { self.kind = kind }

    /// Call often while it's down. Never more than one step a call: a slow moment doesn't make it jump.
    public mutating func held(_ t: Double) -> Step? {
        guard t >= next else { return nil }
        let longer = t >= Self.long
        let every = kind == .few ? 0.2 : longer && kind == .degrees ? 0.083 : 0.125
        next = max(next + every, t + every / 2)  // on the beat, without catching up after a delay
        repeated = true
        return Step(big: longer && kind == .timer)
    }

    /// Let go on the button. True if that was a tap: the step is still to be taken.
    public func release() -> Bool { !repeated }
}
