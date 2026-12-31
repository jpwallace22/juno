import Foundation

/// The hub's list of presses, in every snapshot (docs/MESSAGES.md, "Presses").
public struct PressReport: Codable, Equatable, Sendable {
    public struct Item: Codable, Equatable, Sendable {
        public var id: String
        public var dev: String
        public var st: String
        public var why: String?

        public var ended: Bool { st != "working" }
        public var failed: Bool { st == "failed" || st == "refused" }
    }
    /// The hub's uptime when it wrote this, the same moment by the server's clock, and how far back the list goes. All ms.
    public var up: Int64
    public var at: Int64?
    public var from: Int64
    public var list: [Item]

    /// How the list names a press.
    public static func short(_ id: String) -> String {
        String(id.lowercased().filter { $0.isASCII && ($0.isLetter || $0.isNumber) }.prefix(12))
    }
    public subscript(id: String) -> Item? { list.last { $0.id == Self.short(id) } }
}

/// A press that never happens: the server couldn't pass it on, or this app couldn't send it. How any other went is on the hub's list.
public struct PressRefused: Equatable, Sendable {
    public var id: String
    /// "van-offline", "late", "no-connection", "hub-busy"
    public var why: String
    public var lastSeen: Date?

    public init(id: String, why: String, lastSeen: Date? = nil) {
        self.id = id; self.why = why; self.lastSeen = lastSeen
    }
}

/// This app's own presses for one device, until the hub's list says how they went. Never "failed" for one that ran, or may
/// have. Tested in PressesTests.
public struct Presses<Command: Equatable & Sendable>: Equatable, Sendable {
    private struct Mine: Equatable, Sendable {
        var id: String
        var command: Command
        var made: Int64  // by `Ticks`
        /// The hub has it, so its own state shows what was asked.
        var theirs = false
        /// Waited for long enough: what the hub says is shown instead.
        var hidden = false
    }
    private var mine: [Mine] = []

    /// Both clocks compared are off by at most this, together.
    private static var unsureBy: Int64 { 3000 }
    private static var reach: Int64 { Int64(Waits.reach * 1000) }
    private static var forgetAfter: Int64 { 60_000 }

    public init() {}

    /// Asked for here, and the hub hasn't got it yet as far as anyone knows. Oldest first.
    public var held: [Command] { mine.filter { !$0.theirs && !$0.hidden }.map(\.command) }

    public mutating func ask(_ c: Command, id: String, made: Int64 = Ticks.now()) {
        mine.append(.init(id: id, command: c, made: made))
    }

    /// The list in a snapshot. `written`: when, by `Ticks`; nil if that can't be told. Gives why each failed that did.
    public mutating func apply(_ r: PressReport?, written: Int64?, now: Int64 = Ticks.now()) -> [String] {
        guard let r else { return [] }
        var failures: [String] = []
        mine.removeAll { p in
            guard let item = r[p.id] else {
                if now - p.made > Self.forgetAfter { return true }
                // Written once it was too late to arrive, and the list goes back past it: it never did, and can't run now.
                guard !p.theirs, let written, written > p.made + Self.reach + Self.unsureBy,
                    written - (r.up - r.from) < p.made - Self.unsureBy
                else { return false }
                failures.append("never-arrived")
                return true
            }
            if item.failed { failures.append(item.why ?? "") }
            return item.ended
        }
        for i in mine.indices where r[mine[i].id] != nil { mine[i].theirs = true }
        return failures
    }

    /// True if it was one of these; it's gone from them.
    public mutating func refused(_ r: PressRefused) -> Bool {
        guard let i = mine.firstIndex(where: { $0.id == r.id }) else { return false }
        mine.remove(at: i)
        return true
    }

    /// Waited long enough. True if the hub never said it has it.
    public mutating func giveUp(_ id: String) -> Bool {
        guard let i = mine.firstIndex(where: { $0.id == id }), !mine[i].theirs, !mine[i].hidden else { return false }
        mine[i].hidden = true
        return true
    }
}

/// What the slider or −/+ has come to, not sent yet: it waits a moment for another tap. `made`: at the last one, by `Ticks`, so
/// that one sent late, after Juno was suspended, is refused like any other late press.
public struct Draft<Command: Equatable & Sendable>: Equatable, Sendable {
    public var command: Command
    public var made: Int64
}

/// Which snapshot is newer: they come by two ways. The hub's clock counts in seconds, and it can send two in one.
struct SnapshotOrder: Equatable, Sendable {
    var at: Date
    var up: Int64?

    func isAfter(_ other: SnapshotOrder?) -> Bool {
        guard let other else { return true }
        if at != other.at { return at > other.at }
        guard let up, let before = other.up else { return false }
        return up > before
    }
}
