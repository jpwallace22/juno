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
        self.van = van
        bluetooth.onMessage = { [weak self] m in self?.handle(m) }
        van.remoteHeater = { [weak self] command in self?.send(command) }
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
        task?.cancel()
        task = nil
        bluetooth.stop()
        way = .searching
    }

    @MainActor
    private func tick() async {
        let fresh = bluetooth.lastHeard.map { Date.now.timeIntervalSince($0) < Self.lostAfter } ?? false
        if bluetooth.state == .signedIn && fresh {
            way = .bluetooth
        } else if way == .bluetooth || Date.now.timeIntervalSince(searchingSince) >= Self.findWithin {
            way = .server
        }
        guard way == .server, let (data, response) = try? await session.data(for: request("/snapshot")),
            (response as? HTTPURLResponse)?.statusCode == 200,
            let s = try? JSONDecoder().decode(ServerSnapshot.self, from: data),
            let snapshot = s.snapshot, let at = s.at
        else { return }
        van?.apply(snapshot, at: Date(timeIntervalSince1970: at))
    }

    private func handle(_ m: ServerMessage) {
        switch m {
        case let .snap(at, snapshot, _): van?.apply(snapshot, at: at)
        case .ack(let a): van?.ack(a)
        default: break
        }
    }

    /// A heater command: over Bluetooth in the van, else `POST /cmd` (its reply is the hub's ack).
    private func send(_ command: Velit.Command) {
        if way == .bluetooth, bluetooth.send(command) { return }
        let id = UUID().uuidString
        post(try? command.remote.message(id: id), id: id)
    }

    /// A fan command, the same way.
    private func send(_ command: RemoteFanCommand, id: String) {
        if way == .bluetooth, bluetooth.send(command, id: id) { return }
        post(try? command.message(id: id), id: id)
    }

    private func post(_ body: Data?, id: String) {
        guard let body else { return }
        var r = request("/cmd")
        r.httpMethod = "POST"
        r.httpBody = body
        Task { @MainActor [weak self] in
            guard let self else { return }
            let reply = try? await session.data(for: r)
            if let data = reply?.0, case .ack(let a) = ServerMessage.decode(data) {
                van?.ack(a)
            } else {
                van?.ack(.init(id: id, ok: false, why: "no-answer", heater: nil, lastSeen: nil))
            }
        }
    }

    private func request(_ path: String) -> URLRequest {
        var r = URLRequest(url: URL(string: Secrets.serverURL + path)!)
        r.setValue("Bearer \(Secrets.serverAppToken)", forHTTPHeaderField: "Authorization")
        return r
    }
}
