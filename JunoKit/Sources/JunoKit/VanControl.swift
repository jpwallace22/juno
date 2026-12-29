import Foundation

/// The van's locks and engine on the phone and watch (docs/MESSAGES.md, "The van"): what each button shows and what a tap
/// on it asks. The server decides everything; this holds the taps, their answers, and how far off this clock is.
/// Nobody knows whether the van is locked, so nothing here says so. Tested in VanControlTests.
public struct VanControl: Equatable, Sendable {
    public enum Do: String, Codable, Sendable { case lock, unlock, start, stop }
    public enum Button: CaseIterable, Sendable { case lock, unlock, engine }

    /// What a button shows.
    public struct Face: Equatable, Sendable {
        public enum Look: Sendable { case idle, waiting, done, failed }
        public var word: String
        /// Under the word: why it didn't happen, or the minutes left.
        public var note: String?
        public var look: Look
        /// Solid colour: Juno's remote start is running.
        public var solid = false
    }

    enum State: Equatable, Sendable { case waiting, done, failed(String), unsure }
    private struct Press: Equatable, Sendable {
        var id: String
        var what: Do
        var tapped: Date
        var state = State.waiting
        var since: Date
        /// The server has it.
        var taken = false
        /// Nothing more to learn: the server has said how it went, or it never got it.
        var settled = false

        var outcome: Outcome? {
            switch state {
            case .waiting: nil
            case .done: .done
            case .failed, .unsure: .failed
            }
        }
    }

    private var presses: [Button: Press] = [:]
    /// When a remote start ends, by the server's clock.
    private var until: Date?
    /// The server's clock less this one's.
    private var ahead: TimeInterval = 0

    /// How long what happened shows, "Unlocked" or "Didn’t unlock". Then the button is itself again.
    public static let shownFor: TimeInterval = 2
    /// No word from the server that it has the press by then: "No answer". It refuses one 5 s old, and the rest is for its answer.
    public static let takenWithin: TimeInterval = 10
    /// Tapped this long ago and unknown to the server: it can't run any more.
    static let refusedAfter: TimeInterval = 6

    public init() {}

    // MARK: What to show

    public func face(_ b: Button, at now: Date) -> Face {
        let left = b == .engine ? minutesLeft(at: now) : nil
        let idle = Face(
            word: meaning(b, at: now).name, note: left.map { "\($0)m left" }, look: .idle, solid: left != nil)
        guard let p = presses[b] else { return idle }
        let age = now.timeIntervalSince(p.since)
        switch p.state {
        case .waiting:
            return Face(word: p.what.doing, look: .waiting)
        case .done:
            // A start that worked shows as running.
            return age < Self.shownFor && p.what != .start ? Face(word: p.what.did, look: .done) : idle
        case .failed(let why):
            guard age < Self.shownFor else { return idle }
            return Face(word: "Didn’t \(p.what.rawValue)", note: why, look: .failed, solid: left != nil)
        case .unsure:
            guard age < Self.shownFor else { return idle }
            return Face(word: "No answer", note: "\(p.what.name) was sent", look: .failed, solid: left != nil)
        }
    }

    /// What a tap on it asks, now.
    public func meaning(_ b: Button, at now: Date) -> Do {
        switch b {
        case .lock: .lock
        case .unlock: .unlock
        case .engine: minutesLeft(at: now) == nil ? .start : .stop
        }
    }

    /// Waiting for its answer: a tap on it does nothing.
    public func waiting(_ b: Button) -> Bool { presses[b]?.state == .waiting }

    /// How a press ended, for the haptic.
    public enum Outcome: Sendable { case done, failed }

    /// What has ended since `old`. A failure if two end together. "No answer" counts as one, and isn't told again if the
    /// press turns out to have failed.
    public func outcome(since old: VanControl) -> Outcome? {
        let new = presses.compactMap { b, p in
            old.presses[b]?.id == p.id && old.presses[b]?.outcome == p.outcome ? nil : p.outcome
        }
        return new.contains(.failed) ? .failed : new.first
    }

    private func minutesLeft(at now: Date) -> Int? {
        startEnds(at: now).map { Int(($0.timeIntervalSince(now) / 60).rounded(.up)) }
    }

    /// When Juno's remote start ends, by this device's clock. Nil if none is running.
    public func startEnds(at now: Date) -> Date? {
        guard let ends = until.map({ $0 - ahead }), ends > now else { return nil }
        return ends
    }

    // MARK: Taps

    /// A tap that asks `what` (what the button said when the finger went down). Gives when it was tapped by the server's
    /// clock, Unix milliseconds. Nil: this button is still waiting for its last one. `over`: unless that asked something else, as "stop" does
    /// said straight after "start". Ram gets them in that order.
    public mutating func press(_ b: Button, _ what: Do, id: String, at now: Date, over: Bool = false) -> Int? {
        guard !waiting(b) || (over && presses[b]?.what != what) else { return nil }
        presses[b] = Press(id: id, what: what, tapped: now, since: now)
        return Int(((now + ahead).timeIntervalSince1970 * 1000).rounded())
    }

    /// The server has it.
    public mutating func taken(_ id: String) {
        change(id) { $0.taken = true }
    }
    public func isTaken(_ id: String) -> Bool { press(id)?.taken ?? false }
    func state(of id: String) -> State? { press(id)?.state }

    /// It didn't happen, and this app knows it by itself.
    public mutating func failed(_ id: String, _ why: String, at now: Date) {
        change(id) {
            $0.state = .failed(why); $0.since = now; $0.settled = true
        }
    }

    /// No telling yet whether it happened. Once the server has it, that's no news: it's still under way.
    public mutating func lost(_ id: String, at now: Date) {
        change(id) {
            guard !$0.taken, $0.state != .unsure else { return }
            $0.state = .unsure; $0.since = now
        }
    }

    /// The server can't be asked how it went.
    public mutating func cannotAsk(_ id: String, at now: Date) {
        change(id) {
            guard $0.state != .unsure else { return }
            $0.state = .unsure; $0.since = now
        }
    }

    /// Presses the server still has something to say about, for the app to ask.
    public var open: [String] { presses.values.filter { !$0.settled }.map(\.id) }

    // MARK: From the server

    /// What the server says of the van. `about`: the press it was asked about. `took`: how long it took to come. A slow answer
    /// (the app was asleep, say) doesn't tell the time.
    public mutating func apply(_ van: VanNow, about id: String? = nil, took: TimeInterval, at now: Date) {
        if took < 5 { ahead = van.now / 1000 - now.timeIntervalSince1970 }
        until = van.until.map { Date(timeIntervalSince1970: $0) }
        guard let id, let p = press(id), !p.settled else { return }
        guard let last = van.last else {
            // It never got there, and is too old to be let in now.
            if now.timeIntervalSince(p.tapped) >= Self.refusedAfter { failed(id, "No server", at: now) }
            return
        }
        change(id) {
            $0.taken = true
            let state: State =
                switch last.state {
                case "pending": .waiting
                case "done": .done
                case "failed": .failed(last.words ?? "")
                default: .unsure
                }
            $0.settled = last.state != "pending"
            if state != $0.state { $0.state = state; $0.since = now }
        }
    }

    private func press(_ id: String) -> Press? { presses.values.first { $0.id == id } }
    private mutating func change(_ id: String, _ edit: (inout Press) -> Void) {
        guard let b = presses.first(where: { $0.value.id == id })?.key, !presses[b]!.settled else { return }
        edit(&presses[b]!)
    }
}

extension VanControl.Do {
    public var name: String { rawValue.prefix(1).uppercased() + rawValue.dropFirst() }
    var doing: String {
        switch self {
        case .lock: "Locking…"
        case .unlock: "Unlocking…"
        case .start: "Starting…"
        case .stop: "Stopping…"
        }
    }
    var did: String {
        switch self {
        case .lock: "Locked"
        case .unlock: "Unlocked"
        case .start: "Started"
        case .stop: "Stopped"
        }
    }
}

/// What the server knows of the van: `GET /van`, and in a `vanAck`.
public struct VanNow: Decodable, Equatable, Sendable {
    public struct Last: Decodable, Equatable, Sendable {
        public var id: String
        public var state: String
        public var words: String?
    }
    /// Its clock, Unix milliseconds.
    public var now: Double
    public var until: Double?
    public var last: Last?
}

/// A line of the answer to `POST /van`.
public enum VanLine: Equatable, Sendable {
    case taken
    case ack(VanNow)

    private struct Raw: Decodable {
        var t: String
        var van: VanNow?
    }

    public init?(_ line: String) {
        guard let r = try? JSONDecoder().decode(Raw.self, from: Data(line.utf8)) else { return nil }
        switch (r.t, r.van) {
        case ("vanTaken", _): self = .taken
        case ("vanAck", let van?): self = .ack(van)
        default: return nil
        }
    }
}

/// What a failed request says about the press it carried.
public enum VanFailure: Equatable, Sendable {
    /// It certainly never left, and why.
    case notSent(String)
    /// It may have got there: `URLSession` can't tell a request that never arrived from one whose answer was lost.
    case unsure

    public init(_ error: Error) {
        switch (error as? URLError)?.code {
        // A name that can't be looked up is Wi-Fi with no internet behind it, as the van's is with Space Beam off.
        case .notConnectedToInternet, .dataNotAllowed, .internationalRoamingOff, .callIsActive, .cannotFindHost,
            .dnsLookupFailed:
            self = .notSent("No internet")
        case .cannotConnectToHost, .secureConnectionFailed, .serverCertificateUntrusted, .serverCertificateHasBadDate,
            .serverCertificateNotYetValid, .serverCertificateHasUnknownRoot:
            self = .notSent("No server")
        default: self = .unsure
        }
    }

    /// Refused at the door is certain; a server fault (5xx) isn't.
    public init(status: Int) { self = (400..<500).contains(status) ? .notSent("No server") : .unsure }
}
