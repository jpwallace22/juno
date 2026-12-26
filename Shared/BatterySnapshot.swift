import Foundation
import WidgetKit

/// Last battery reading the watch saw, shared between the watch app and its complication
/// through an App Group.
struct BatterySnapshot: Codable, Equatable {
    var percent: Int
    var amps: Double
    var date: Date
    /// The hub's: "good", "low", "critical". Nil from an older hub.
    var level: String?
    /// Set after 2 background checks in a row couldn't reach the battery (you've left the van).
    /// One miss isn't enough: the battery takes one connection at a time, so a check can fail
    /// just because the iPhone or the watch app is connected to it.
    var unreachableSince: Date?

    /// How the complication should present a reading of this age.
    enum Freshness { case fresh, stale, expired }
    static let staleAfter: TimeInterval = 60 * 60  // dim after 1 hour
    static let expiredAfter: TimeInterval = 12 * 60 * 60  // van icon after 12 hours

    func freshness(at now: Date = .now) -> Freshness {
        let age = now.timeIntervalSince(date)
        if age >= Self.expiredAfter { return .expired }
        return age >= Self.staleAfter || unreachableSince != nil ? .stale : .fresh
    }
}

enum SnapshotStore {
    static let appGroup = "group.com.justinwallace.juno"
    private static let key = "batterySnapshot"
    private static let reloadedPercentKey = "complicationPercent"
    private static let reloadedDateKey = "complicationReloaded"
    private static let missesKey = "missedReads"
    static let missesBeforeDimming = 2
    private static var defaults: UserDefaults { UserDefaults(suiteName: appGroup) ?? .standard }

    static func load() -> BatterySnapshot? {
        defaults.data(forKey: key).flatMap { try? JSONDecoder().decode(BatterySnapshot.self, from: $0) }
    }

    /// Saves every reading; asks the complication to redraw only when the percentage changes
    /// or every 10 minutes, to stay well inside WidgetKit's reload budget.
    static func record(percent: Int, amps: Double, level: String?, at date: Date = .now) {
        let snap = BatterySnapshot(percent: percent, amps: amps, date: date, level: level)
        defaults.set(0, forKey: missesKey)
        let wasUnreachable = load()?.unreachableSince != nil
        let lastPercent = defaults.object(forKey: reloadedPercentKey) as? Int
        let lastReload = defaults.object(forKey: reloadedDateKey) as? Date ?? .distantPast
        if let data = try? JSONEncoder().encode(snap) { defaults.set(data, forKey: key) }
        if wasUnreachable || lastPercent != percent || date.timeIntervalSince(lastReload) > 10 * 60 {
            defaults.set(percent, forKey: reloadedPercentKey)
            defaults.set(date, forKey: reloadedDateKey)
            WidgetCenter.shared.reloadAllTimelines()
        }
    }

    /// A background check couldn't reach the battery. Dims the complication on the second miss
    /// in a row (once; later misses don't spend more of the reload budget). Returns the count.
    @discardableResult
    static func recordMiss() -> Int {
        let misses = defaults.integer(forKey: missesKey) + 1
        defaults.set(misses, forKey: missesKey)
        guard misses >= missesBeforeDimming, var snap = load(), snap.unreachableSince == nil else { return misses }
        snap.unreachableSince = .now
        if let data = try? JSONEncoder().encode(snap) { defaults.set(data, forKey: key) }
        WidgetCenter.shared.reloadAllTimelines()
        return misses
    }
}
