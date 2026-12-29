import Foundation

/// Whether the hub is here, lost or not known, and so where a press goes (docs/MESSAGES.md, "Here, lost, not known"). The same for the
/// phone and the watch. `LinkChoice` picks the way; this says whether anyone is at the other end. Tested in HubSessionTests.
public struct HubSession: Equatable, Sendable {
    public enum State: Sendable { case here, lost, notKnown }

    /// What's known of one way to the hub.
    public struct Way: Equatable, Sendable {
        public enum Link: Sendable { case none, opening, up }
        public var link: Link
        /// When the hub was last heard this way, and since when it's been asked to speak every few seconds.
        public var heard: Date?, asked: Date?

        public init(_ link: Link, heard: Date? = nil, asked: Date? = nil) {
            self.link = link; self.heard = heard; self.asked = asked
        }

        public func state(at now: Date) -> State {
            guard link == .up else { return link == .opening ? .notKnown : .lost }
            if let heard, now.timeIntervalSince(heard) < Waits.heardLately { return .here }
            if let asked, now.timeIntervalSince(asked) >= Waits.heardLately { return .lost }
            return .notKnown
        }
    }

    public enum Route: Sendable { case bluetooth, server }

    public private(set) var choice = LinkChoice()
    private var bluetooth = Way(.none), server = Way(.none)

    public init() {}

    /// Both ways as they are now. The server's is up when it answers and has the hub; `answers`: it answers.
    public mutating func update(bluetooth: Way, server: Way, answers: Bool, now: Date = .now) {
        self.bluetooth = bluetooth
        self.server = server
        choice.update(
            bluetooth: bluetooth.state(at: now) == .here, server: answers,
            hubOnServer: server.link == .up && server.state(at: now) != .lost, now: now)
    }

    /// The one way a press goes; nil if the hub is lost, and then it fails at once.
    public func route(now: Date = .now) -> Route? {
        let ways: [(Route, Way)] = [(.bluetooth, bluetooth), (.server, server)]
        let inOrder = choice.way == .server ? ways.reversed() : ways
        return inOrder.first { $0.1.state(at: now) != .lost }?.0
    }

    public mutating func sentToServer(_ id: String, now: Date = .now) { choice.sentToServer(id, now: now) }
    public mutating func answered(_ id: String) { choice.answered(id) }
}
