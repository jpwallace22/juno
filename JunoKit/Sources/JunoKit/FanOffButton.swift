import Foundation

/// The iPhone widget's "Turn fan off": what the hub last said of the fan, and a press on its way. It can only turn it off.
public struct FanOffButton: Codable, Equatable, Sendable {
    public enum Look: Sendable { case unknown, on, off, turningOff, didntStop }

    /// What the hub said. `on`: anything but Off, so its lid open too. `busy`: still getting there.
    private struct Heard: Codable, Equatable, Sendable { var on: Bool, busy: Bool, at: Date }
    private struct Press: Codable, Equatable, Sendable {
        var at: Date
        /// The hub has it, or it can't arrive any more: from here a reading tells how it went.
        var taken: Date?
        var failed = false
    }
    private var heard: Heard?
    private var press: Press?

    /// A press, or a change under way, isn't news for longer: then it's what the hub said, or a dash.
    private static let newsFor: TimeInterval = 60
    /// The hub's readings can be this far behind its own answer.
    private static let settlesIn: TimeInterval = 2

    public init() {}

    public var readAt: Date? { heard?.at }

    public func look(at now: Date) -> Look {
        if let press, now < press.at + Self.newsFor { return press.failed ? .didntStop : .turningOff }
        guard let heard else { return .unknown }
        if heard.on { return .on }
        if heard.busy { return now < heard.at + Self.newsFor ? .turningOff : .unknown }
        return .off
    }

    /// When the look changes by itself.
    public var changes: [Date] {
        [press.map { $0.at + Self.newsFor }, heard.flatMap { $0.busy ? $0.at + Self.newsFor : nil }].compactMap(\.self)
    }

    public mutating func pressed(at now: Date) { press = Press(at: now) }

    /// `ok` nil: it may have got there. Then only a reading from after it could have says so.
    public mutating func answered(ok: Bool?, at now: Date) {
        guard let press else { return }
        switch ok {
        case true?: self.press?.taken = now
        case false?: self.press?.failed = true; self.press?.at = now
        case nil: self.press?.taken = max(now, press.at + Waits.reach)
        }
    }

    /// `at`: when it was read, `now`: when it was heard. An older reading than the last is left out.
    public mutating func heard(on: Bool, busy: Bool, at: Date, now: Date) {
        if let heard, at < heard.at { return }
        heard = Heard(on: on, busy: busy, at: at)
        guard let press else { return }
        if press.failed {
            if !on { self.press = nil }
        } else if let taken = press.taken, at >= taken + Self.settlesIn, !busy {
            if on { answered(ok: false, at: now) } else { self.press = nil }
        }
    }
}
