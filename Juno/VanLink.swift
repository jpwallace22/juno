import Foundation
import Observation

#if canImport(JunoKit)
import JunoKit
#endif

/// The way to the van's locks and engine: the server's `/van`, over HTTPS, whatever way the hub is reached
/// (docs/MESSAGES.md, "The van"). The one place that names the van's token (`task lint:rules`). What the buttons show is `VanControl`'s.
@Observable
final class VanLink {
    private(set) var control = VanControl()

    /// Which device, for the server's log.
    @ObservationIgnored private let from: String
    @ObservationIgnored private var watching: Task<Void, Never>?
    /// Presses being asked about.
    @ObservationIgnored private var following: [String: Task<Void, Never>] = [:]
    @ObservationIgnored private var failure: String?

    private static let session: URLSession = {
        let c = URLSessionConfiguration.default
        c.timeoutIntervalForRequest = 100  // since the last thing heard: the server is done in 90
        c.waitsForConnectivity = false
        return URLSession(configuration: c)
    }()

    init(from: String) { self.from = from }

    // MARK: Juno on screen, or not

    /// Asks what the van's up to, now and each minute: when a remote start ends, and what the server's clock says.
    @MainActor
    func start() {
        guard !Van.useDemo else { return demo() }
        for id in control.open { follow(id) }  // left in the middle of a press: how did it go?
        guard watching == nil else { return }
        watching = Task { @MainActor [weak self] in
            while !Task.isCancelled {
                _ = await self?.ask(nil)
                try? await Task.sleep(for: .seconds(60))
            }
        }
    }

    /// A press under way goes on: the server has it.
    @MainActor
    func stop() {
        watching?.cancel()
        watching = nil
        for t in following.values { t.cancel() }
        following = [:]
    }

    // MARK: A press

    /// `what`: what the button said when the finger went down.
    @MainActor
    func press(_ button: VanControl.Button, _ what: VanControl.Do) {
        let id = UUID().uuidString
        guard let at = control.press(button, what, id: id, at: .now) else { return }
        carryOut(id, what, at: at, by: from)
    }

    /// Siri's: the answer once the server has it, or it certainly didn't get there. If it fails after that, the server tells the phone
    /// `tell` (docs/NOTIFICATIONS.md, "A press Siri made").
    @MainActor
    func press(_ what: VanControl.Do, by who: String, tell: String) async -> PressAnswer {
        let id = UUID().uuidString
        let button: VanControl.Button =
            switch what {
            case .lock: .lock
            case .unlock: .unlock
            case .start, .stop: .engine
            }
        guard let at = control.press(button, what, id: id, at: .now, over: true) else {
            return .init(.sent, "It was sent already, and hasn't been answered yet")
        }
        carryOut(id, what, at: at, by: who, tell: tell)
        // A little longer than `takenWithin`: the server is asked once more then.
        let deadline = ContinuousClock.now + .seconds(VanControl.takenWithin + 4)
        while ContinuousClock.now < deadline {
            if let a = control.answer(id), a.outcome != .noAnswer { return a }
            try? await Task.sleep(for: .milliseconds(50))
        }
        return .init(.noAnswer)
    }

    /// When a remote start from Juno ends, asked now. Nil: none is running, or the server can't be asked.
    @MainActor
    func remoteStartEnds() async -> Date? { await ask(nil) ? control.startEnds(at: .now) : nil }

    @MainActor
    private func carryOut(_ id: String, _ what: VanControl.Do, at: Int, by who: String, tell: String? = nil) {
        if Van.useDemo { return demo(id, what) }
        Log.info(CommandLog.line(id, "\(what.rawValue) sent to the server"))
        let start = ContinuousClock.now
        Task { @MainActor [weak self] in
            await self?.send(id, what, at: at, by: who, tell: tell, start: start)
        }
        Task { @MainActor [weak self] in
            try? await Task.sleep(for: .seconds(VanControl.takenWithin))
            guard let self, control.open.contains(id), !control.isTaken(id) else { return }
            Log.warn(
                CommandLog.line(id, "\(what.rawValue): nothing from the server in \(Int(VanControl.takenWithin)) s"))
            control.lost(id, at: .now)
            follow(id)
        }
    }

    @MainActor
    private func send(
        _ id: String, _ what: VanControl.Do, at: Int, by who: String, tell: String?, start: ContinuousClock.Instant
    ) async {
        struct Body: Encodable { let id: String, `do`: VanControl.Do, at: Int, from: String, tell: String? }
        var r = request("/van")
        r.httpMethod = "POST"
        r.httpBody = try? JSONEncoder().encode(Body(id: id, do: what, at: at, from: who, tell: tell))
        var why: VanFailure = .unsure
        var said = "the connection closed early"
        do {
            let (bytes, response) = try await Self.session.bytes(for: r)
            let status = (response as? HTTPURLResponse)?.statusCode ?? 0
            if status == 200 {
                for try await line in bytes.lines {
                    let took = (ContinuousClock.now - start) / .seconds(1)
                    switch VanLine(line) {
                    case .taken:
                        Log.info(CommandLog.line(id, String(format: "the server has it after %.1f s", took)))
                        control.taken(id)
                    case .ack(let van):
                        control.apply(van, about: id, took: took, at: .now)
                        return logOutcome(id, what, van, took)
                    case nil: said = "an answer that can't be read"
                    }
                }
            } else {
                why = VanFailure(status: status)
                said = "status \(status)"
            }
        } catch {
            why = VanFailure(error)
            said = error.localizedDescription
        }
        Log.warn(CommandLog.line(id, "\(what.rawValue): \(said)"))
        switch why {
        case .notSent(let words): control.failed(id, words, at: .now)
        case .unsure:
            control.lost(id, at: .now)
            follow(id)
        }
    }

    private func logOutcome(_ id: String, _ what: VanControl.Do, _ van: VanNow, _ took: TimeInterval) {
        let state = van.last?.state ?? "unknown", words = van.last?.words.map { ": \($0)" } ?? ""
        let line = CommandLog.line(id, "\(what.rawValue) \(state)\(words)" + String(format: ", after %.1f s", took))
        if state == "done" { Log.info(line) } else { Log.warn(line) }
    }

    // MARK: Asking

    /// Asks the server how a press went until it's settled, or Juno leaves the screen.
    @MainActor
    private func follow(_ id: String) {
        guard following[id] == nil else { return }
        following[id] = Task { @MainActor [weak self] in
            while let self, !Task.isCancelled, control.open.contains(id) {
                let answered = await ask(id)
                guard !Task.isCancelled else { return }  // `stop` has let go of it
                if !answered { control.cannotAsk(id, at: .now) }
                if let state = settledState(id) { Log.info(CommandLog.line(id, "asked the server: \(state)")) }
                guard control.open.contains(id) else { break }
                try? await Task.sleep(for: .seconds(answered ? 2 : 5))
            }
            guard !Task.isCancelled else { return }
            self?.following[id] = nil
        }
    }

    @ObservationIgnored private var lastSaid: (id: String, state: String)?
    private func settledState(_ id: String) -> String? {
        guard !control.open.contains(id) else { return nil }
        return lastSaid?.id == id ? lastSaid?.state : "it never had it"
    }

    /// False if the server couldn't be asked: logged once, until it can.
    @MainActor
    private func ask(_ id: String?) async -> Bool {
        var r = request("/van" + (id.map { "?id=\($0)" } ?? ""))
        r.timeoutInterval = 10
        let start = ContinuousClock.now
        do {
            let (data, response) = try await Self.session.data(for: r)
            let status = (response as? HTTPURLResponse)?.statusCode ?? 0
            guard status == 200 else { return failed("status \(status)") }
            let van = try JSONDecoder().decode(VanNow.self, from: data)
            if let last = van.last { lastSaid = (last.id, last.state) }
            control.apply(van, about: id, took: (ContinuousClock.now - start) / .seconds(1), at: .now)
            failure = nil
            return true
        } catch {
            return Task.isCancelled ? false : failed(error.localizedDescription)
        }
    }

    private func failed(_ why: String) -> Bool {
        if why != failure { Log.info("van: /van failed: \(why)") }
        failure = why
        return false
    }

    private func request(_ path: String) -> URLRequest {
        ServerRoute.request(path, token: Secrets.serverVanToken)
    }
}

// MARK: - Demo

extension VanLink {
    /// The simulators' van: it does as it's told after 2 s, and nothing leaves this Mac.
    @MainActor
    private func demo(_ id: String, _ what: VanControl.Do) {
        control.taken(id)
        Task { @MainActor [weak self] in
            try? await Task.sleep(for: .seconds(2))
            self?.demo(id, "done", until: what == .start ? 900 : what == .stop ? nil : self?.demoUntil)
        }
    }

    private var demoUntil: TimeInterval? { control.meaning(.engine, at: .now) == .stop ? 700 : nil }

    @MainActor
    private func demo(
        _ id: String, _ state: String, words: String? = nil, until: TimeInterval? = nil, at now: Date = .now
    ) {
        control.apply(
            VanNow(
                now: now.timeIntervalSince1970 * 1000, until: until.map { now.timeIntervalSince1970 + $0 },
                last: .init(id: id, state: state, words: words)), about: id, took: 0, at: now)
    }

    /// `-demoVan unlocking|unlocked|starting|running|failed|nostart|nostop|noanswer`: the states in the mockups, held.
    @MainActor
    private func demo() {
        let args = ProcessInfo.processInfo.arguments
        guard let i = args.firstIndex(of: "-demoVan"), i + 1 < args.count, control == VanControl() else { return }
        let id = "demo", now = Date.now, held = now + 3600  // so what happened stays
        let running = VanNow(now: now.timeIntervalSince1970 * 1000, until: now.timeIntervalSince1970 + 700, last: nil)
        switch args[i + 1] {
        case "unlocking": _ = control.press(.unlock, .unlock, id: id, at: now)
        case "unlocked":
            _ = control.press(.unlock, .unlock, id: id, at: now)
            control.apply(
                VanNow(
                    now: now.timeIntervalSince1970 * 1000, until: nil, last: .init(id: id, state: "done", words: nil)),
                about: id, took: 0, at: held)
        case "starting": _ = control.press(.engine, .start, id: id, at: now)
        case "running": control.apply(running, took: 0, at: now)
        case "failed":
            _ = control.press(.unlock, .unlock, id: id, at: now)
            control.failed(id, "No internet", at: held)
        case "nostart":
            _ = control.press(.engine, .start, id: id, at: now)
            demo(id, "failed", words: "The van refused", at: held)
        case "nostop":
            control.apply(running, took: 0, at: now)
            _ = control.press(.engine, .stop, id: id, at: now)
            control.failed(id, "No internet", at: held)
        case "noanswer":
            _ = control.press(.unlock, .unlock, id: id, at: now)
            demo(id, "no-answer", at: held)
        default: break
        }
    }
}
