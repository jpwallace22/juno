import Foundation
import Observation
#if canImport(JunoKit)
import JunoKit
#endif

/// The watch reading the van through the hub (docs/MESSAGES.md, "Bluetooth or the server"): Bluetooth in the van, so it
/// works with the phone away; the server away from it. Both are tried at once, and `HubSession` (JunoKit) picks, as on
/// the phone. watchOS allows apps no WebSockets, so the server is asked for `/snapshot` every 5 s until Bluetooth is up,
/// and takes commands by `POST /cmd`. Readings go into the watch's Van through `apply`, the same path the phone uses.
@Observable
final class WatchHub {
    @ObservationIgnored private var hub = HubSession()
    /// Whether the server answered when last asked (nil: not asked yet), and what it said of the hub.
    @ObservationIgnored private var answers: Bool?
    @ObservationIgnored private var server = HubSession.Way(.opening)
    @ObservationIgnored private var asked: Date?
    @ObservationIgnored private var asking: Task<Void, Never>?
    /// Why the server's snapshot failed: logged when it changes, not every 5 s.
    @ObservationIgnored private var serverFailure: String?

    /// The hub's last 24 hours, behind the home page's readings: over Bluetooth it comes by itself, each minute.
    private(set) var day: HubDay?
    /// When the server was last asked for it, and why that failed: logged when it changes, not every minute.
    @ObservationIgnored private var askedDay: Date?
    @ObservationIgnored private var dayFailure: String?

    let bluetooth = HubBLE(client: "watch")
    @ObservationIgnored private weak var van: Van?
    @ObservationIgnored private var task: Task<Void, Never>?

    /// While a press from here is under way, each second: the hub's list says how it goes.
    private var askEvery: TimeInterval { van?.waitsForPress == true ? 1 : 5 }

    private let route = ServerRoute()

    /// Juno on screen. Coming back from Notification Center or a lowered wrist isn't a new start: what's connected stays.
    func start(_ van: Van) {
        guard task == nil else {
            // It may have been suspended: the silence says nothing about Bluetooth, so that isn't a drop.
            if bluetooth.way.state(at: .now) != .here { hub = HubSession() }
            bluetooth.setLive(true)  // asked from now
            return update()
        }
        Log.info("app: opened")
        self.van = van
        bluetooth.onMessage = { [weak self] m in self?.handle(m) }
        bluetooth.onChange = { [weak self] in self?.update() }
        van.remoteHeater = { [weak self] in self?.send($0, id: $1, made: $2) }
        van.remoteFan = { [weak self] in self?.send($0, id: $1, made: $2) }
        hub = HubSession()
        notAsked()
        task = Task { @MainActor [weak self] in
            while !Task.isCancelled {
                self?.update()
                try? await Task.sleep(for: .seconds(1))
            }
        }
        bluetooth.start()
    }

    func stop() {
        guard let task else { return }
        Log.info("app: closed")
        task.cancel()
        self.task = nil
        asking?.cancel()
        asking = nil
        bluetooth.stop()
    }

    /// Called when Bluetooth changes, when the server answers, and every second: picks the way, and asks the server
    /// while Bluetooth isn't it.
    private func update() {
        guard task != nil else { return }
        let before = hub.choice.way
        hub.update(bluetooth: bluetooth.way, server: server, answers: answers ?? false)
        if hub.choice.way != before { Log.info("way to the hub: \(label)") }
        guard hub.choice.way != .bluetooth else {
            notAsked()
            asking?.cancel()  // a late answer mustn't take over from Bluetooth
            asking = nil
            return
        }
        if asking == nil, asked.map({ Date.now.timeIntervalSince($0) >= askEvery }) ?? true { askServer() }
    }

    /// The server isn't being asked, so nothing is known of it.
    private func notAsked() {
        answers = nil
        server = .init(.opening)
        asked = nil
    }

    private var label: String {
        switch hub.choice.way {
        case .searching: "Looking for the hub"
        case .bluetooth: "Via Bluetooth"
        case .server: "Via the server"
        }
    }

    private func askServer() {
        asked = .now
        asking = Task { @MainActor [weak self] in
            guard let self else { return }
            let answer = await snapshot()
            guard !Task.isCancelled else { return }  // Juno closed, or Bluetooth is up
            asking = nil
            answers = answer != nil
            server = answer.map { $0.heard.way(online: $0.hubOnline) } ?? .init(.none)
            if let s = answer?.snapshot, let at = answer?.at {
                van?.apply(s, at: Date(timeIntervalSince1970: at), written: route.written(s.presses))
            }
            update()
            if answer != nil { await fetchDay() }
        }
    }

    /// The day from the server, once a minute while it's the way.
    @MainActor
    private func fetchDay() async {
        guard hub.choice.way == .server, askedDay.map({ Date.now.timeIntervalSince($0) >= 60 }) ?? true else { return }
        askedDay = .now
        do {
            day = try await route.get("/day")
            dayFailure = nil
        } catch {
            let why = error.localizedDescription
            if !Task.isCancelled, why != dayFailure { Log.info("server: /day failed: \(why)") }
            dayFailure = why
        }
    }

    /// What the server holds; nil, and why in the log, if it couldn't be had.
    @MainActor
    private func snapshot() async -> ServerSnapshot? {
        do {
            let s = try await route.snapshot(watching: true)
            serverFailure = nil
            Log.flush()
            return s
        } catch {
            if !Task.isCancelled { serverFailed(error.localizedDescription) }  // not when it was called off
            return nil
        }
    }

    private func serverFailed(_ why: String) {
        if why != serverFailure { Log.info("server: /snapshot failed: \(why)") }
        serverFailure = why
    }

    private func handle(_ m: ServerMessage) {
        switch m {
        case let .snap(at, snapshot, _): van?.apply(snapshot, at: at, written: bluetooth.written(snapshot.presses))
        case .refused(let r): van?.refused(r)
        case .day(let d): day = d
        default: break
        }
    }

    /// A command, by the one way that's up: never both, and never later. If the hub is lost it fails at once.
    /// `made`: when it was tapped, by `Ticks`.
    private func send(_ command: any HubCommand, id: String, made: Int64) {
        let what = command.logged
        update()
        switch hub.route() {
        case .bluetooth where bluetooth.send(command, id: id, made: made):
            Log.info(CommandLog.line(id, "\(what) sent over Bluetooth"))
        case .server:
            Log.info(CommandLog.line(id, "\(what) sent to the server"))
            Task { @MainActor [weak self] in
                guard let self else { return }
                if let r = await route.press(command, id: id, made: made) { van?.refused(r) }
            }
        case .bluetooth, nil:
            Log.warn(CommandLog.line(id, "\(what) not sent: the hub can't be reached"))
            van?.refused(.init(id: id, why: answers == true ? "van-offline" : "no-connection"))
        }
    }
}
