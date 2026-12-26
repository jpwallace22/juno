import Foundation
import Observation
#if canImport(JunoKit)
import JunoKit
#endif

/// The watch reading the van through the hub (docs/MESSAGES.md, "Over Bluetooth"): Bluetooth to the hub in
/// the van, so it works with the phone away; the server away from the van, by polling `/snapshot`
/// every 5 s while open, with heater commands by `POST /cmd` (watchOS allows apps no WebSockets).
/// Readings go into the watch's Van through `apply`, the same path the phone uses; the watch
/// no longer talks to the devices itself.
@Observable
final class WatchHub {
    enum Way: Equatable { case searching, bluetooth, server }
    private(set) var way: Way = .searching
    /// Why the server's snapshot failed: logged when it changes, not every 5 s.
    @ObservationIgnored private var serverFailure: String?

    let bluetooth = HubBLE(client: "watch")
    @ObservationIgnored private weak var van: Van?
    @ObservationIgnored private var task: Task<Void, Never>?
    @ObservationIgnored private var searchingSince = Date.now

    private static let findWithin: TimeInterval = 5
    private static let lostAfter: TimeInterval = 10
    private static let pollEvery: Duration = .seconds(5)

    private let session: URLSession = {
        let c = URLSessionConfiguration.default
        c.timeoutIntervalForRequest = 25  // POST /cmd waits up to 20 s for the hub's answer
        c.waitsForConnectivity = false
        return URLSession(configuration: c)
    }()

    func start(_ van: Van) {
        if task == nil { Log.info("app: opened") }
        self.van = van
        bluetooth.onMessage = { [weak self] m in self?.handle(m) }
        van.remoteHeater = { [weak self] command, id in self?.send(command, id: id) }
        van.remoteFan = { [weak self] command, id in self?.send(command, id: id) }
        searchingSince = .now
        way = .searching
        bluetooth.start()
        task?.cancel()
        task = Task { [weak self] in
            while !Task.isCancelled {
                await self?.tick()
                try? await Task.sleep(for: Self.pollEvery)
            }
        }
    }

    func stop() {
        if task != nil { Log.info("app: closed") }
        task?.cancel()
        task = nil
        bluetooth.stop()
        way = .searching
    }

    @MainActor
    private func tick() async {
        let before = way
        let fresh = bluetooth.lastHeard.map { Date.now.timeIntervalSince($0) < Self.lostAfter } ?? false
        if bluetooth.state == .signedIn && fresh {
            way = .bluetooth
        } else if way == .bluetooth || Date.now.timeIntervalSince(searchingSince) >= Self.findWithin {
            way = .server
        }
        if way != before { Log.info("way to the hub: \(way == .bluetooth ? "Via Bluetooth" : "Via the server")") }
        guard way == .server else { return }
        do {
            let (data, response) = try await session.data(for: request("/snapshot"))
            let status = (response as? HTTPURLResponse)?.statusCode ?? 0
            guard status == 200 else { return serverFailed("status \(status)") }
            let s = try JSONDecoder().decode(ServerSnapshot.self, from: data)
            serverFailure = nil
            if let snapshot = s.snapshot, let at = s.at { van?.apply(snapshot, at: Date(timeIntervalSince1970: at)) }
            Log.flush()
        } catch {
            if !Task.isCancelled { serverFailed(error.localizedDescription) }  // not when Juno closed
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

    /// A heater command: over Bluetooth in the van, else `POST /cmd` (its reply is the hub's ack).
    private func send(_ command: Velit.Command, id: String) {
        send(try? command.remote.message(id: id), id: id, what: command.remote.logged)
    }

    /// A fan command, the same way.
    private func send(_ command: RemoteFanCommand, id: String) {
        send(try? command.message(id: id), id: id, what: command.logged)
    }

    private func send(_ message: Data?, id: String, what: String) {
        if way == .bluetooth, bluetooth.send(command: message, id: id) {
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
