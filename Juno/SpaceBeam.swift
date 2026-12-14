import Foundation
import Network
import Observation
#if canImport(JunoKit)
import JunoKit
#endif

/// Reads the Starlink Mini over the van's Wi-Fi while Juno is open: status every 5 s,
/// the 15-minute history every 30 s. Local network only; uses no Starlink data.
@Observable
final class SpaceBeam {
    private(set) var summary: Starlink.Summary?
    private(set) var updated: Date?
    /// Whether the phone can reach the dish right now. The dish state in `summary` only counts
    /// while this is `.connected`; otherwise it's just the last thing the dish said.
    enum Link { case checking, connected, noWiFi, otherNetwork }
    private(set) var link: Link = .checking

    /// The summary came from the hub (Juno is away from the van's Wi-Fi).
    private(set) var viaHub = false

    /// What the status chip shows instead of the dish state when the dish can't be reached.
    var linkLabel: String? {
        if viaHub && link != .connected { return nil }   // the hub's reading is current; show the dish state
        return switch link {
        case .connected: nil
        case .checking: "Checking…"
        case .noWiFi: "No Wi-Fi"
        case .otherNetwork: "Other Wi-Fi"
        }
    }

    @ObservationIgnored private var pathMonitor: NWPathMonitor?
    @ObservationIgnored private var onWiFi = true
    @ObservationIgnored private var failures = 0
    /// Two misses in a row (about 10 s) before saying the phone is on another network.
    private static let failuresBeforeOffline = 2

    @ObservationIgnored private var history: Starlink.History?
    @ObservationIgnored private var historyFetched = Date.distantPast
    @ObservationIgnored private var task: Task<Void, Never>?
    @ObservationIgnored private let demo: Bool
    @ObservationIgnored private var lastSaved = Date.distantPast
    private static let cacheKey = "cache.spaceBeam"

    private let session: URLSession = {
        let c = URLSessionConfiguration.ephemeral
        c.timeoutIntervalForRequest = 3
        c.waitsForConnectivity = false
        return URLSession(configuration: c)
    }()

    init(demo: Bool = SpaceBeam.useDemo) {
        self.demo = demo
        if demo {
            switch VanBLE.demoScenario {
            case .live: summary = Self.demoSummary; updated = .now; link = .connected
            case .stale: summary = Self.demoSummary; updated = .now - 7200; link = .noWiFi
            case .empty: break
            }
        } else if let data = UserDefaults.standard.data(forKey: Self.cacheKey),
                  let saved = try? JSONDecoder().decode(Saved.self, from: data) {
            summary = saved.summary; updated = saved.date
        }
    }

    /// Simulator uses demo data unless launched with `-liveStarlink` (the Mac can reach the dish).
    static var useDemo: Bool {
        #if DEBUG
        if ProcessInfo.processInfo.arguments.contains("-liveStarlink") { return false }
        #endif
        return VanBLE.isSimulator
    }

    func start() {
        guard !demo, task == nil else { return }
        link = .checking
        failures = 0
        let monitor = NWPathMonitor(requiredInterfaceType: .wifi)
        monitor.pathUpdateHandler = { [weak self] path in
            DispatchQueue.main.async { self?.wifiChanged(path.status == .satisfied) }
        }
        monitor.start(queue: .main)
        pathMonitor = monitor
        task = Task { [weak self] in
            while !Task.isCancelled {
                await self?.poll()
                try? await Task.sleep(for: .seconds(5))
            }
        }
    }

    func stop() {
        task?.cancel()
        task = nil
        pathMonitor?.cancel()   // a cancelled monitor can't restart; start() makes a new one
        pathMonitor = nil
    }

    private func wifiChanged(_ up: Bool) {
        onWiFi = up
        if !up { link = .noWiFi }
        else if link == .noWiFi { link = .checking; failures = 0 }
    }

    @MainActor
    private func poll() async {
        do {
            let status = try Starlink.decodeStatus(await fetch(Starlink.statusRequest))
            if Date.now.timeIntervalSince(historyFetched) >= 30 {
                // A failed history read keeps the previous one; the status alone still updates the card.
                if let h = try? Starlink.decodeHistory(await fetch(Starlink.historyRequest)) {
                    history = h
                    historyFetched = .now
                }
            }
            summary = Starlink.summary(status: status, history: history)
            updated = .now
            viaHub = false
            link = .connected
            failures = 0
            save()
        } catch {
            failures += 1
            if !onWiFi { link = .noWiFi }
            else if failures >= Self.failuresBeforeOffline { link = .otherNetwork }
        }
    }

    private func fetch(_ frame: [UInt8]) async throws -> Data {
        var req = URLRequest(url: Starlink.endpoint)
        req.httpMethod = "POST"
        req.setValue("application/grpc-web+proto", forHTTPHeaderField: "Content-Type")
        req.setValue("1", forHTTPHeaderField: "X-Grpc-Web")
        req.httpBody = Data(frame)
        let (data, response) = try await session.data(for: req)
        guard (response as? HTTPURLResponse)?.statusCode == 200 else { throw URLError(.badServerResponse) }
        return data
    }

    /// The dish summary the hub sent, used when the phone can't reach the dish itself.
    func applyRemote(_ s: Starlink.Summary, readAt: Date, freshFor: TimeInterval? = nil) {
        guard link != .connected, updated.map({ readAt > $0 }) ?? true else { return }
        summary = s
        updated = readAt
        viaHub = true
        if let freshFor { hubFreshFor = freshFor }
    }

    /// How long a reading stays fresh: the hub's schedule for the dish, else the app's old window.
    private(set) var hubFreshFor: TimeInterval?
    var staleAfter: TimeInterval { hubFreshFor ?? staleAfterSeconds }

    // MARK: Last values, so the card opens with them (marked with their age) away from the van

    private struct Saved: Codable {
        var summary: Starlink.Summary
        var date: Date
    }

    private func save() {
        guard let summary, let updated, Date.now.timeIntervalSince(lastSaved) > 30,
              let data = try? JSONEncoder().encode(Saved(summary: summary, date: updated)) else { return }
        lastSaved = .now
        UserDefaults.standard.set(data, forKey: Self.cacheKey)
    }

    // MARK: Demo and skeleton

    static let demoSummary = Starlink.Summary(
        state: .online, latencyMs: 29, upFraction: 0.997, dishUptimeS: 7200, obstructedFraction: 0.0015,
        packetLoss: 0.004, downlinkBps: 3_100_000, powerNowW: 16, powerAvgW: 18, powerMinW: 10, powerMaxW: 48,
        dropouts: [.init(cause: "Network", count: 15, seconds: 14), .init(cause: "Obstructed", count: 6, seconds: 5)],
        alert: nil)
    static let placeholder = demoSummary
}
