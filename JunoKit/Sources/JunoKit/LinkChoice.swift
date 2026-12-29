import Foundation

/// Which way the phone or the watch reaches the hub (docs/MESSAGES.md, "Bluetooth or the server"): whichever is up first, then Bluetooth,
/// which is direct. After Bluetooth drops, the server, until Bluetooth has held steady. Tested in LinkChoiceTests.
public struct LinkChoice: Equatable, Sendable {
    public enum Way: Sendable { case searching, bluetooth, server }

    /// After a drop, Bluetooth has to hold this long before it's trusted over a server that reaches the hub.
    static let steadyAfter: TimeInterval = 10

    public private(set) var way: Way = .searching
    private var upSince: Date?
    private var dropped = false

    public init() {}

    /// What's up now. bluetooth: signed in and heard lately. server: its live view is open (the watch: it answered). hubOnServer: and the hub is
    /// connected to it.
    public mutating func update(bluetooth: Bool, server: Bool, hubOnServer: Bool, now: Date = .now) {
        guard bluetooth else {
            if way == .bluetooth { dropped = true }
            upSince = nil
            way = server ? .server : .searching
            return
        }
        let steady = now.timeIntervalSince(upSince ?? now) >= Self.steadyAfter
        upSince = upSince ?? now
        if steady { dropped = false }
        way = dropped && server && hubOnServer ? .server : .bluetooth
    }

    /// Whether the server's live view should be open: always, unless Bluetooth is in use.
    public var wantsServer: Bool { way != .bluetooth }
}

/// Notices that an open connection is dead: moving between Wi-Fi and mobile data can leave one that looks open. Quiet for
/// a while, or on a new network, it's asked for an answer, and given up if none comes. Tested in LinkChoiceTests.
public struct QuietCheck: Equatable, Sendable {
    public enum Action: Sendable { case fine, ask, dead }

    static let askAfter: TimeInterval = 8  // the hub's snapshots come every 5 s
    static let answerWithin: TimeInterval = 4

    private var lastHeard: Date
    private var askedAt: Date?
    private var askNow = false

    /// The connection was opened.
    public init(now: Date = .now) { lastHeard = now }

    /// Anything arrived on it.
    public mutating func heard(now: Date = .now) {
        lastHeard = now
        askedAt = nil
    }

    public mutating func networkChanged() { askNow = true }

    /// Call every couple of seconds. ask: send a ping, and call heard() when it's answered.
    public mutating func check(now: Date = .now) -> Action {
        if askNow || (askedAt == nil && now.timeIntervalSince(lastHeard) >= Self.askAfter) {
            askNow = false
            askedAt = now
            return .ask
        }
        guard let askedAt else { return .fine }
        return now.timeIntervalSince(askedAt) >= Self.answerWithin ? .dead : .fine
    }
}
