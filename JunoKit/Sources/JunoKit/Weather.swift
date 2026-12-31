import Foundation

/// The coming days' sun, from the iPhone to the hub (docs/MESSAGES.md, "Weather"): the message, and when it's time for one. The hub usually has no internet and
/// doesn't know where it is. Tested in WeatherTests.
public enum WeatherMessage {
    public static let most = 240  // hours: 10 days

    public struct Hour: Sendable {
        public var at: Date  // its start
        public var cloud: Double  // 0 to 1
        public init(at: Date, cloud: Double) {
            self.at = at
            self.cloud = cloud
        }
    }

    /// What's sent. The place itself never is. Hours after a gap are left out, as the hub counts them from the first. Nil if there are none.
    public static func data(_ hours: [Hour], got: Date, latitude: Double, longitude: Double, past: Bool = false)
        -> Data?
    {
        guard let first = hours.first?.at else { return nil }
        let row = hours.prefix(most).enumerated().prefix {
            abs($0.element.at.timeIntervalSince(first) - Double($0.offset) * 3600) < 1
        }.map(\.element)
        func percent(_ v: Double) -> Int { Int((min(1, max(0, v)) * 100).rounded()) }
        var message: [String: Any] = [
            "t": "weather", "from": Int(first.timeIntervalSince1970), "got": Int(got.timeIntervalSince1970),
            "cloud": row.map { percent($0.cloud) },
            "sun": row.map { percent(SunHeight.overHour(latitude: latitude, longitude: longitude, from: $0.at)) },
        ]
        if past { message["past"] = true }
        return try? JSONSerialization.data(withJSONObject: message)
    }
}

/// What the hub's `welcome` says about the weather. An older hub says nothing.
public struct HubWelcome: Equatable, Sendable, Decodable {
    public var can: [String]
    public var weatherGot: Date?  // when Apple gave the one it has
    public var weatherSince: Date?  // it wants the days gone by from then on, to measure the panels by

    public init(can: [String], weatherGot: Date?, weatherSince: Date? = nil) {
        self.can = can
        self.weatherGot = weatherGot
        self.weatherSince = weatherSince
    }
    private enum Key: String, CodingKey { case can, weatherGot, weatherSince }
    public init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: Key.self)
        can = try c.decodeIfPresent([String].self, forKey: .can) ?? []
        weatherGot = try c.decodeIfPresent(Double.self, forKey: .weatherGot).map(Date.init(timeIntervalSince1970:))
        weatherSince = try c.decodeIfPresent(Double.self, forKey: .weatherSince).map(Date.init(timeIntervalSince1970:))
    }
    public static func decode(_ message: Data) -> HubWelcome? {
        try? JSONDecoder().decode(HubWelcome.self, from: message)
    }
}

/// When the phone asks Apple for the weather, and when it gives it to the hub: only signed in to a hub that takes it, and only when that one's is old.
/// One request at a time, and none soon after a failure.
public struct WeatherAsk: Sendable {
    public enum Next: Equatable, Sendable { case nothing, fetch, send, fetchPast(Date), sendPast, giveUp }

    static let old: TimeInterval = 3 * 3600
    static let again: TimeInterval = 15 * 60
    static let pastAgain: TimeInterval = 3 * 3600
    static let within: TimeInterval = 60
    /// Two clocks can differ this much. Further ahead, one of them was wrong.
    static let ahead: TimeInterval = 5 * 60

    private var hub: HubWelcome?
    private var have: Date?  // the phone's own last one
    private var since: Date?  // fetching
    private var notBefore: Date?
    private enum Past: Sendable { case notYet, have, sent }
    private var past = Past.notYet
    private var pastNotBefore: Date?
    private var lastSentPast = false

    public init() {}

    /// A hub that asks for the days gone by hasn't got them, whatever was sent before.
    public mutating func welcomed(_ w: HubWelcome) {
        hub = w
        if w.weatherSince != nil, past == .sent { past = .notYet }
    }
    public mutating func lost() { hub = nil }

    public func next(_ now: Date) -> Next {
        if let since { return now.timeIntervalSince(since) >= Self.within ? .giveUp : .nothing }
        guard let hub, hub.can.contains("weather") else { return .nothing }
        if let notBefore, now < notBefore { return .nothing }
        if fresh(hub.weatherGot, now) {
            guard let from = hub.weatherSince else { return .nothing }
            switch past {
            case .notYet:
                if let pastNotBefore, now < pastNotBefore { return .nothing }
                return .fetchPast(from)
            case .have: return .sendPast
            case .sent: return .nothing
            }
        }
        return fresh(have, now) ? .send : .fetch
    }
    private func fresh(_ got: Date?, _ now: Date) -> Bool {
        got.map { (-Self.ahead..<Self.old).contains(now.timeIntervalSince($0)) } ?? false
    }

    public mutating func fetching(_ now: Date) { since = now }
    public mutating func fetched(_ got: Date) {
        since = nil
        notBefore = nil
        have = got
    }
    public mutating func failed(_ now: Date) {
        since = nil
        notBefore = now + Self.again
    }
    public mutating func fetchedPast() {
        since = nil
        past = .have
    }
    /// The days ahead don't wait for it.
    public mutating func failedPast(_ now: Date) {
        since = nil
        pastNotBefore = now + Self.pastAgain
    }
    /// Juno closed: not a failure.
    public mutating func stopped() { since = nil }

    /// Written. If the hub didn't get it after all, its next welcome says so.
    public mutating func sent() {
        hub?.weatherGot = have
        lastSentPast = false
    }
    public mutating func sentPast() {
        past = .sent
        lastSentPast = true
    }
    /// The hub had no room for it.
    public mutating func refused(_ now: Date) {
        if lastSentPast { past = .have } else { hub?.weatherGot = nil }
        notBefore = now + Self.again
    }
}
