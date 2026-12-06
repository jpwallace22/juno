import Foundation
import Observation
#if canImport(JunoKit)
import JunoKit
#endif

/// Lowest and highest fridge temperature over the last 24 hours.
///
/// Kept as one low/high pair per clock hour, so storage never grows: at most 25 small entries
/// (24 h plus the current hour), saved in UserDefaults. Only covers times Juno heard the sensor.
@Observable
final class FridgeHistory {
    struct Extreme: Codable, Equatable {
        var tempF: Double
        var date: Date
    }

    private struct Hour: Codable {
        var start: Date
        var low: Extreme
        var high: Extreme
    }

    static let window: TimeInterval = 24 * 3600
    private static let key = "fridge.hourlyExtremes"

    private var hours: [Hour] = []
    @ObservationIgnored private let persist: Bool

    init(demo: Bool) {
        persist = !demo
        if demo {
            hours = Self.demoHours()
        } else {
            hours = UserDefaults.standard.data(forKey: Self.key)
                .flatMap { try? JSONDecoder().decode([Hour].self, from: $0) } ?? []
            Self.removeOldChartFile()
        }
    }

    /// Called for every broadcast heard; only writes when the hour's low or high changes.
    func record(_ r: BTHome.Reading, at date: Date = .now) {
        guard let f = r.temperatureF else { return }
        let point = Extreme(tempF: f, date: date)
        let start = Calendar.current.dateInterval(of: .hour, for: date)?.start ?? date
        if var h = hours.last, h.start == start {
            guard f < h.low.tempF || f > h.high.tempF else { return }
            if f < h.low.tempF { h.low = point }
            if f > h.high.tempF { h.high = point }
            hours[hours.count - 1] = h
        } else {
            hours.append(Hour(start: start, low: point, high: point))
        }
        hours.removeAll { date.timeIntervalSince($0.start) > Self.window + 3600 }
        save()
    }

    /// Lowest and highest reading in the last 24 hours (nil until Juno has heard the sensor).
    func extremes(now: Date = .now) -> (low: Extreme, high: Extreme)? {
        let recent = hours.filter { now.timeIntervalSince($0.start) <= Self.window }
        guard let low = recent.map(\.low).min(by: { $0.tempF < $1.tempF }),
              let high = recent.map(\.high).max(by: { $0.tempF < $1.tempF }) else { return nil }
        return (low, high)
    }

    private func save() {
        guard persist, let data = try? JSONEncoder().encode(hours) else { return }
        UserDefaults.standard.set(data, forKey: Self.key)
    }

    /// The earlier chart version kept every reading in a file; it isn't used any more.
    private static func removeOldChartFile() {
        let dir = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
        try? FileManager.default.removeItem(at: dir.appending(path: "fridge-history.json"))
    }

    /// Simulator: a day of hours between 35 and 39 °F, with one warm hour mid-morning.
    private static func demoHours() -> [Hour] {
        let now = Calendar.current.dateInterval(of: .hour, for: .now)?.start ?? .now
        return (0..<24).reversed().map { h in
            let start = now - Double(h) * 3600
            let warm = h == 5
            return Hour(start: start,
                        low: Extreme(tempF: 35.2 + Double(h % 3) * 0.4, date: start + 1200),
                        high: Extreme(tempF: warm ? 44.6 : 38.9 - Double(h % 4) * 0.3, date: start + 2400))
        }
    }
}
