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
    func word(_ now: Date) -> String? { summary.map { connected(now) ? $0.stateName : "Offline" } }
    func latencyMs(_ now: Date) -> Double? { connected(now) ? summary?.latencyMs : nil }

    init(demo: Bool = Van.isSimulator) {
        guard demo else { return }
        switch Van.demoScenario {
        case .live:
            summary = Self.demoSummary; updated = .now
            if ProcessInfo.processInfo.arguments.contains("-demoWarnings") { warning = "Update pending" }
        case .stale: summary = Self.demoSummary; updated = .now - 7200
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

    // MARK: Demo

    static let demoSummary = Starlink.Summary(
        state: .online, latencyMs: 29, upFraction: 0.997, dishUptimeS: 7200, obstructedFraction: 0.0015,
        packetLoss: 0.004, downlinkBps: 3_100_000, powerNowW: 16, powerAvgW: 18, powerMinW: 10, powerMaxW: 48,
        dropouts: [.init(cause: "Network", count: 15, seconds: 14), .init(cause: "Obstructed", count: 6, seconds: 5)],
        alert: nil)
}
