import Foundation

/// Leveling, as the hub says it (docs/MESSAGES.md, "Leveling"): what its Level page shows, finished. The phone only draws it.
public struct HubLeveling: Codable, Hashable, Sendable {
    public struct Axis: Codable, Hashable, Sendable {
        public var word: String  // "Head up", "Level", "Not set"
        public var value: String?  // "0.9°"; nil when level
        public var level: Bool
    }
    public var id: String
    public var on: Bool
    public var why: String?  // when it's over
    public var head: Axis?, ends: Axis?
    public var blocks: [Int]?  // high: driver front, driver rear, passenger front, passenger rear
    public var freshS: Double?

    public var isLevel: Bool { head?.level == true && ends?.level == true }
    /// The hub's word for having nothing to show: "Not set", "–".
    public var nothing: String? {
        guard let head, !head.level, head.value == nil else { return nil }
        return head.word
    }
    /// The bigger lean, for where only one fits: "0.9°".
    public var biggerLean: String? {
        [head?.value, ends?.value].compactMap(\.self).max { $0.compare($1, options: .numeric) == .orderedAscending }
    }

    public static func decode(_ message: Data) -> HubLeveling? {
        try? JSONDecoder().decode(HubLeveling.self, from: message)
    }
}

/// What the phone asks of the hub about leveling, and which of its messages count. A press works now or not at all, so a
/// start is only ever sent while the press waits for it. Tested in HubLevelingTests.
public struct LevelingAsk: Equatable, Sendable {
    public enum Heard: Equatable, Sendable {
        case nothing  // another session's: an old one's last messages can still be on their way
        case reading(HubLeveling)
        case over(String)
    }

    /// The session wanted, the same as the Live Activity's; nil when not leveling.
    public private(set) var id: String?
    /// The hub has answered: the press worked.
    public private(set) var answered = false

    public init() {}

    public mutating func start(id: String) {
        self.id = id
        answered = false
    }

    /// iOS started Juno again while its Live Activity was still on.
    public mutating func pickUp(id: String) {
        self.id = id
        answered = true
    }

    /// Stopped, given up or over. Returns what to tell the hub.
    public mutating func stop() -> Data {
        defer { self = LevelingAsk() }
        return Self.message(on: false, id: id)
    }

    /// How things stand, to say at each sign-in and after a refusal. With nothing on, it repeats a stop that didn't get through.
    public var now: Data { Self.message(on: id != nil, id: id, resume: id != nil && answered) }

    public mutating func heard(_ m: HubLeveling) -> Heard {
        guard let id, m.id == id else { return .nothing }
        guard m.on else {
            self = LevelingAsk()
            return .over(m.why ?? "?")
        }
        answered = true
        return .reading(m)
    }

    private static func message(on: Bool, id: String?, resume: Bool = false) -> Data {
        var m: [String: Any] = ["t": "leveling", "on": on]
        if let id { m["id"] = id }
        if resume { m["resume"] = true }
        return (try? JSONSerialization.data(withJSONObject: m)) ?? Data()
    }
}
