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
    /// The hub sends the list. An older one doesn't: then its `ack` decides.
    private var listed = false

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
        listed = r != nil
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

    public enum Answer: Equatable, Sendable {
        case notMine
        case open  // the list will tell
        case done
        case failed(String)
    }

    /// An `ack`, the hub's or one this app made itself because the press can't have got there.
    public mutating func answer(_ a: ServerMessage.HeaterAck) -> Answer {
        guard let i = mine.firstIndex(where: { $0.id == a.id }) else { return .notMine }
        // A lost connection says nothing about the press.
        if listed, a.ok || a.why == "link-lost" || a.why == "no-answer" { return .open }
        mine.remove(at: i)
        return a.ok ? .done : .failed(a.why ?? "")
    }

    /// Waited long enough. True if the hub never said it has it.
    public mutating func giveUp(_ id: String) -> Bool {
        guard let i = mine.firstIndex(where: { $0.id == id }), !mine[i].theirs, !mine[i].hidden else { return false }
        if listed { mine[i].hidden = true } else { mine.remove(at: i) }
        return true
    }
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
