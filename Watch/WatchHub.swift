import Foundation
import Observation
#if canImport(JunoKit)
import JunoKit
#endif

/// The watch reading the van through the hub (docs/MESSAGES.md, "Bluetooth or the server"): Bluetooth in the van, so it
/// works with the phone away; the server away from it. Both are tried at once, and `LinkChoice` (JunoKit) picks, as on
/// the phone. watchOS allows apps no WebSockets, so the server is asked for `/snapshot` every 5 s until Bluetooth is up,
/// and takes commands by `POST /cmd`. Readings go into the watch's Van through `apply`, the same path the phone uses.
@Observable
final class WatchHub {
    @ObservationIgnored private var choice = LinkChoice()
    /// The server's last answer, while it's being asked: it came, and the hub was connected to it.
    @ObservationIgnored private var server = (up: false, reachesHub: false)
    @ObservationIgnored private var asked: Date?
    @ObservationIgnored private var asking: Task<Void, Never>?
    /// Why the server's snapshot failed: logged when it changes, not every 5 s.
    @ObservationIgnored private var serverFailure: String?

    let bluetooth = HubBLE(client: "watch")
    @ObservationIgnored private weak var van: Van?
    @ObservationIgnored private var task: Task<Void, Never>?

    /// Nothing from the hub over Bluetooth for this long: it's not usable, even if it looks connected.
    private static let lostAfter: TimeInterval = 10
    private static let askEvery: TimeInterval = 5

    private let session: URLSession = {
        let c = URLSessionConfiguration.default
        c.timeoutIntervalForRequest = 25  // POST /cmd waits up to 20 s for the hub's answer
        c.waitsForConnectivity = false
        return URLSession(configuration: c)
    }()

    /// Juno on screen. Coming back from Notification Center or a lowered wrist isn't a new start: what's connected stays.
    func start(_ van: Van) {
        guard task == nil else {
            // It may have been suspended: the silence says nothing about Bluetooth, so that isn't a drop.
            if bluetooth.state == .signedIn, !heardLately { choice = LinkChoice() }
            return update()
        }
        Log.info("app: opened")
        Task { await VanLink.trial() }
        self.van = van
        bluetooth.onMessage = { [weak self] m in self?.handle(m) }
        bluetooth.onChange = { [weak self] in self?.update() }
        van.remoteHeater = { [weak self] command, id in self?.send(command, id: id) }
        van.remoteFan = { [weak self] command, id in self?.send(command, id: id) }
        choice = LinkChoice()
        server = (false, false)
        asked = nil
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
        let before = choice.way
        choice.update(
            bluetooth: bluetooth.state == .signedIn && heardLately, server: server.up, hubOnServer: server.reachesHub)
        if choice.way != before { Log.info("way to the hub: \(label)") }
        guard choice.way != .bluetooth else {
            server = (false, false)  // not asked any more, so not known
            asked = nil
            asking?.cancel()  // a late answer mustn't take over from Bluetooth
            asking = nil
            return
        }
        if asking == nil, asked.map({ Date.now.timeIntervalSince($0) >= Self.askEvery }) ?? true { askServer() }
    }

    private var heardLately: Bool {
        bluetooth.lastHeard.map { Date.now.timeIntervalSince($0) < Self.lostAfter } ?? false
    }

    private var label: String {
        switch choice.way {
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
            server = (answer != nil, answer?.hubOnline ?? false)
            if let s = answer?.snapshot, let at = answer?.at { van?.apply(s, at: Date(timeIntervalSince1970: at)) }
            update()
        }
    }

    /// What the server holds; nil, and why in the log, if it couldn't be had.
    @MainActor
    private func snapshot() async -> ServerSnapshot? {
        var r = request("/snapshot")
        r.timeoutInterval = 10
        do {
            let (data, response) = try await session.data(for: r)
            let status = (response as? HTTPURLResponse)?.statusCode ?? 0
            guard status == 200 else {
                serverFailed("status \(status)")
                return nil
            }
            let s = try JSONDecoder().decode(ServerSnapshot.self, from: data)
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
        case let .snap(at, snapshot, _): van?.apply(snapshot, at: at)
        case .ack(let a): van?.ack(a)
        default: break
        }
    }

    /// A heater command: over Bluetooth if it's up right now, else `POST /cmd` (its reply is the hub's ack).
    private func send(_ command: Velit.Command, id: String) {
        send(try? command.remote.message(id: id), id: id, what: command.remote.logged)
    }

    /// A fan command, the same way.
    private func send(_ command: RemoteFanCommand, id: String) {
        send(try? command.message(id: id), id: id, what: command.logged)
    }

    private func send(_ message: Data?, id: String, what: String) {
        update()
        if choice.way == .bluetooth, bluetooth.send(command: message, id: id) {
            Log.info(CommandLog.line(id, "\(what) sent over Bluetooth"))
        } else {
            Log.info(CommandLog.line(id, "\(what) sent to the server"))
            post(message, id: id)
        }
    }

    private func post(_ body: Data?, id: String) {
        guard let body else { return }
        var r = request("/cmd")
        r.httpMethod = "POST"
        r.httpBody = body
        Task { @MainActor [weak self] in
            guard let self else { return }
            do {
                let (data, response) = try await session.data(for: r)
                if case .ack(let a) = ServerMessage.decode(data) {
                    van?.ack(a)
                    return
                }
                let status = (response as? HTTPURLResponse)?.statusCode ?? 0
                Log.warn(CommandLog.line(id, "the server didn't take it: status \(status)"))
            } catch {
                Log.warn(CommandLog.line(id, "didn't get to the server: \(error.localizedDescription)"))
            }
            van?.ack(.init(id: id, ok: false, why: "no-answer", heater: nil, lastSeen: nil))
        }
    }

    private func request(_ path: String) -> URLRequest {
        var r = URLRequest(url: URL(string: Secrets.serverURL + path)!)
        r.setValue("Bearer \(Secrets.serverAppToken)", forHTTPHeaderField: "Authorization")
        return r
    }
}
