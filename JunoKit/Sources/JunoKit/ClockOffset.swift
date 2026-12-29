import Foundation

/// How far another side's clock is from ours (docs/MESSAGES.md, "A press's time"): ask, and take the middle of the time the
/// answer took. That's wrong by at most half of it, so of the last few the quickest counts. As the hub's `clock_offset.h`.
public struct ClockOffset: Equatable, Sendable {
    private struct Sample: Equatable { var took: Int64, offset: Int64 }
    private var last: [Sample] = []
    private let slowest: Int64

    /// `slowest`: an answer that took longer, in ms, isn't used.
    public init(slowest: Int64 = 2000) { self.slowest = slowest }

    /// It answered `theirs` to what was asked at `asked`, both by our clock but the answer.
    public mutating func answered(asked: Int64, theirs: Int64, now: Int64 = Ticks.now()) {
        guard now >= asked, now - asked <= slowest else { return }
        last.append(.init(took: now - asked, offset: theirs - (asked + (now - asked) / 2)))
        if last.count > 4 { last.removeFirst() }
    }

    private var offset: Int64? { last.min { $0.took < $1.took }?.offset }

    /// A time by our clock, in theirs, and the other way; nil if it isn't known.
    public func theirs(_ ours: Int64) -> Int64? { offset.map { ours + $0 } }
    public func ours(_ theirs: Int64) -> Int64? { offset.map { theirs - $0 } }
}
