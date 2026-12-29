import Foundation

/// The app's log lines on their way to the server (docs/MESSAGES.md, "Server endpoints"): kept until it says it has them,
/// so what went wrong without internet still arrives. Codable, to outlive the app being closed.
public struct LogQueue: Codable, Equatable, Sendable {
    public enum Level: String, Codable, Sendable { case info, warn, error }
    public struct Line: Codable, Equatable, Sendable {
        public var id: Int
        public var at: Int  // Unix seconds
        public var level: Level
        public var text: String
    }

    /// Names this queue to the server, with each line's id: a line sent twice is kept once.
    public private(set) var name: String
    public private(set) var lines: [Line] = []
    private var nextID = 1
    private var lost: Int?  // pushed out unsent, not told yet; optional, as older saved queues don't have it

    /// The most it keeps; beyond that the oldest go.
    public static let kept = 1000
    /// The most in one request.
    public static let batch = 100

    public init(name: String = UUID().uuidString.lowercased()) { self.name = name }

    public mutating func add(_ level: Level, _ text: String, at: Date = .now) {
        lines.append(Line(id: nextID, at: Int(at.timeIntervalSince1970), level: level, text: text))
        nextID += 1
        let over = lines.count - Self.kept
        if over > 0 {
            lines.removeFirst(over)
            lost = (lost ?? 0) + over
        }
    }

    /// The body of `POST /logs` for the oldest lines; nil when there are none. `source`: "phone" or "watch".
    public func body(source: String) -> Data? {
        guard !lines.isEmpty else { return nil }
        let rows = lines.prefix(Self.batch).map { [$0.id, $0.at, $0.level.rawValue, $0.text] as [Any] }
        return try? JSONSerialization.data(withJSONObject: ["src": source, "boot": name, "lines": rows])
    }

    /// The server's answer, `{"upTo":n}`: it has every line up to n. False if that's none of these.
    public mutating func sent(_ answer: Data) -> Bool {
        struct Answer: Decodable { var upTo: Int }
        guard let a = try? JSONDecoder().decode(Answer.self, from: answer) else { return false }
        let before = lines.count
        lines.removeAll { $0.id <= a.upTo }
        guard lines.count < before else { return false }
        if let n = lost {
            lost = nil
            add(.warn, "log: \(n) older lines are gone: it filled up without internet")
        }
        return true
    }
}

/// The commands sent and not yet answered, for the log. Every line about one starts "cmd <8 characters>: ", as on the
/// server and the hub, so `task trace` can follow a tap there and back (docs/HUB.md, "Seeing what happened").
public struct CommandLog: Sendable {
    private var sentAt: [String: Date] = [:]

    public init() {}

    /// The first 8 letters and digits, in lower case.
    public static func shortID(_ id: String) -> String {
        let s = id.lowercased().unicodeScalars.filter { ("a"..."z").contains($0) || ("0"..."9").contains($0) }.prefix(8)
        return s.isEmpty ? "no-id" : String(String.UnicodeScalarView(s))
    }
    public static func line(_ id: String, _ text: String) -> String { "cmd \(shortID(id)): \(text)" }

    public mutating func sent(_ id: String, at: Date = .now) { sentAt[id] = at }

    /// The line for the hub's answer. Nil for a command this app didn't send: the server tells every phone.
    public mutating func answered(_ a: ServerMessage.HeaterAck, at: Date = .now) -> (
        level: LogQueue.Level, text: String
    )? {
        guard let from = sentAt.removeValue(forKey: a.id) else { return nil }
        let after = String(format: "%.1f s", at.timeIntervalSince(from))
        return (a.ok ? .info : .warn, Self.line(a.id, "answered after \(after): \(a.ok ? "ok" : a.why ?? "failed")"))
    }

    /// Presses this app is still waiting to hear about.
    public var isWaiting: Bool { !sentAt.isEmpty }

    /// The lines for those the hub's list says have ended.
    public mutating func ended(_ r: PressReport, at: Date = .now) -> [(level: LogQueue.Level, text: String)] {
        sentAt.keys.compactMap { id in
            guard let p = r[id], p.ended, let from = sentAt.removeValue(forKey: id) else { return nil }
            let after = String(format: "%.1f s", at.timeIntervalSince(from))
            return (p.failed ? .warn : .info, Self.line(id, "\(p.st) after \(after)" + (p.why.map { ": \($0)" } ?? "")))
        }
    }

    /// The line if it's still unanswered; asked once, when waiting for it ends.
    public mutating func gaveUp(_ id: String, at: Date = .now) -> String? {
        guard let from = sentAt.removeValue(forKey: id) else { return nil }
        return Self.line(id, "no answer in \(Int(at.timeIntervalSince(from).rounded())) s")
    }
}

extension RemoteHeaterCommand {
    /// As the log shows it, on every side: `heater {"temp":70}`.
    public var logged: String { "heater " + json(self) }
}
extension RemoteFanCommand {
    public var logged: String { "fan " + json(self) }
}
private func json(_ command: some Encodable) -> String {
    let e = JSONEncoder()
    e.outputFormatting = .sortedKeys
    return (try? e.encode(command)).map { String(decoding: $0, as: UTF8.self) } ?? "?"
}
