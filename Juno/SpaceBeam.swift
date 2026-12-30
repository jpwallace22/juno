import Foundation
import Observation
#if canImport(JunoKit)
import JunoKit
#endif

/// The Starlink Mini ("Space Beam") as the hub reports it: the summary it works out from the dish.
@Observable
final class SpaceBeam {
    private(set) var summary: Starlink.Summary?
    private(set) var updated: Date?
    /// The dish's own alert, worded by the hub (nil: none).
    private(set) var warning: String?
    /// How long a reading stays fresh: the hub's schedule for the dish.
    private(set) var hubFreshFor: TimeInterval?
    var staleAfter: TimeInterval { hubFreshFor ?? staleAfterSeconds }

    /// The hub says when the dish is offline. But away from the van its word comes through the dish itself, so when that
    /// goes the last one still says "online": past the hub's own limit (`freshS`) it's no longer true.
    func connected(_ now: Date) -> Bool { updated.map { now.timeIntervalSince($0) <= staleAfter } ?? false }
    func state(_ now: Date) -> DeviceState { .spaceBeam(summary, connected: connected(now), problem: warning) }

    /// The data used this billing month, as Starlink counts it, and when it said so.
    private(set) var usage: VanSnapshot.Usage?
    private(set) var usageUpdated: Date?
    func usageFresh(_ now: Date) -> Freshness {
        Freshness(updated: usageUpdated, staleAfter: usage?.freshS ?? staleAfterSeconds, now: now)
    }

    func latencyMs(_ now: Date) -> Double? { connected(now) ? summary?.latencyMs : nil }

    init(demo: Bool = Van.isSimulator) {
        guard demo else { return }
        switch Van.demoScenario {
        case .live:
            summary = Self.demoSummary; updated = .now
            apply(Self.demoUsage, at: .now)
            if ProcessInfo.processInfo.arguments.contains("-demoWarnings") { warning = "Update pending" }
            demoBeam()
        case .stale:
            summary = Self.demoSummary; updated = .now - 7200
            apply(Self.demoUsage, at: .now - 7200)
        case .empty: break
        }
    }

    /// The dish summary in the hub's snapshot.
    func apply(_ s: Starlink.Summary, readAt: Date, freshFor: TimeInterval? = nil, warning: String? = nil) {
        guard updated.map({ readAt > $0 }) ?? true else { return }
        summary = s
        updated = readAt
        self.warning = warning
        if let freshFor { hubFreshFor = freshFor }
    }

    /// The usage in a snapshot; none in it: the hub has none (last month's is over, or it has just started).
    func apply(_ u: VanSnapshot.Usage?, at: Date) {
        usage = u
        usageUpdated = VanSnapshot.readingDate(at: at, age: u?.age)
    }

    // MARK: Demo

    /// `-demoBeam obstructed`, `offline` or `ended` (the sign-in).
    private func demoBeam() {
        switch UserDefaults.standard.string(forKey: "demoBeam") {
        case "obstructed": summary?.state = .obstructed
        case "offline":
            summary = .init(
                state: .offline, latencyMs: nil, upFraction: nil, dishUptimeS: 0, obstructedFraction: nil,
                packetLoss: nil, downlinkBps: nil, powerNowW: nil, powerAvgW: nil, powerMinW: nil, powerMaxW: nil,
                dropouts: [], alert: nil)
            usageUpdated = .now - 7200
        case "ended":
            usage?.ended = true
            usageUpdated = .now - 3 * 86400
        default: break
        }
    }
    static let demoUsage = VanSnapshot.Usage(
        gb: 37.6, limitGB: 300, pct: 13, from: "Dec 4", to: "Jan 4", age: 0, freshS: 2100)
    static let demoDays = HubDay.Usage(
        days: [
            0.5, 0, 2.2, 0.8, 0, 0, 0, 0, 0, 1, 3.7, 2.9, 10.1, 2.2, 1.9, 0.3, 3.9, 1.2, 0.3, 3.4, 2.4, 0.8,
        ], length: 31, hi: 10.1, start: 1_796_342_400)

    static let demoSummary = Starlink.Summary(
        state: .online, latencyMs: 29, upFraction: 0.997, dishUptimeS: 7200, obstructedFraction: 0.0015,
        packetLoss: 0.004, downlinkBps: 3_100_000, powerNowW: 16, powerAvgW: 18, powerMinW: 10, powerMaxW: 48,
        dropouts: [.init(cause: "Network", count: 15, seconds: 14), .init(cause: "Obstructed", count: 6, seconds: 5)],
        alert: nil)
}
