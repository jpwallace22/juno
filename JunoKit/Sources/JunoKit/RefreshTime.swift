import Foundation

/// How long a background refresh on the watch may take: watchOS kills Juno at 15 s of real time, and launching counts. The hub is tried first,
/// then the server is asked, once, with what's left. Tested in RefreshTimeTests.
public struct RefreshTime: Equatable, Sendable {
    public enum Step: Equatable, Sendable {
        case wait(TimeInterval)  // then ask again what's next
        case askServer(within: TimeInterval)
        case giveUp
    }

    /// The hub's share. In range it's reached within 5 s.
    static let hub: TimeInterval = 6
    /// Everything together.
    static let all: TimeInterval = 12

    private let started: Int64
    private var hubDone = false, asked = false

    /// `now`: by `Ticks`, here and below.
    public init(now: Int64 = Ticks.now()) { started = now }

    /// The hub can't be reached or read: the server needn't wait for its share to end.
    public mutating func hubFailed() { hubDone = true }

    public mutating func next(now: Int64 = Ticks.now()) -> Step {
        let spent = TimeInterval(now - started) / 1000
        guard spent < Self.all else { return .giveUp }
        if asked { return .wait(Self.all - spent) }
        guard hubDone || spent >= Self.hub else { return .wait(Self.hub - spent) }
        asked = true
        return .askServer(within: Self.all - spent)
    }

    /// For the log.
    public var waitingFor: String { asked ? "the server" : "the hub" }
    public func spent(now: Int64 = Ticks.now()) -> TimeInterval { TimeInterval(now - started) / 1000 }
}
