import Foundation

/// The van's history as the server keeps it (docs/MESSAGES.md, "History row"): which minutes to ask for, and what comes back by
/// name. The hub's own numbers; nothing is judged here. Tested in VanHistoryTests.
public enum VanHistory {
    /// A column of a row, and what its whole numbers stand for.
    public enum Reading: String, CaseIterable, Sendable {
        case battery, batteryVolts, batteryAmps, solar, fridge, inside, co2, fanSpeed, used

        public var column: Int {
            switch self {
            case .battery: 1
            case .batteryVolts: 2
            case .batteryAmps: 3
            case .solar: 4
            case .fridge: 6
            case .inside: 8
            case .co2: 13
            case .fanSpeed: 14
            case .used: 16
            }
        }
        /// The row has it times this.
        var scale: Double {
            switch self {
            case .batteryVolts: 100
            case .batteryAmps, .fridge: 10
            default: 1
            }
        }
    }
    /// The charger's own count, Wh ÷ 10.
    public static let solarCount = 5

    static let keptDays = 30
    /// Points over a while: as many as the graphs have.
    public static let points = 48

    // MARK: What to ask

    /// Minutes spread evenly from one time to another, both included. None if the end is before the start.
    public static func minutes(from: Date, to: Date) -> [Int] {
        let first = minute(from), last = minute(to)
        guard last > first else { return last == first ? [first] : [] }
        let n = min(points, last - first + 1)
        return (0..<n).map { first + (last - first) * $0 / (n - 1) }
    }

    /// Where the days in that time start, and where the last ends: whole days, from midnight to midnight. Only those the server
    /// has all of: one it has begun to forget would give a wrong low. Fewer than two: none.
    public static func days(from: Date, to: Date, now: Date, calendar: Calendar = .current) -> [Date] {
        let forgotten = now - Double(keptDays) * 86400
        var out: [Date] = [], day = calendar.startOfDay(for: max(from, forgotten))
        let end = min(to, now)
        guard from <= end else { return [] }
        while day <= end {
            if day >= forgotten { out.append(day) }
            guard let next = calendar.date(byAdding: .day, value: 1, to: day) else { break }
            day = next
        }
        return out.isEmpty ? [] : out + [day]
    }

    /// The same days from 3 AM, for solar's total: the charger starts its count again in the evening or soon after midnight, never with
    /// the sun up (docs/DEVICES.md), so the highest it got in one of these is that day's.
    public static func solarDays(_ days: [Date], calendar: Calendar = .current) -> [Date] {
        days.map { calendar.date(bySettingHour: 3, minute: 0, second: 0, of: $0) ?? $0 + 3 * 3600 }
    }

    /// As `?at=` has them.
    public static func query(_ minutes: [Int]) -> String { minutes.map(String.init).joined(separator: ",") }
    public static func minute(_ d: Date) -> Int { Int((d.timeIntervalSince1970 / 60).rounded(.down)) }

    // MARK: What comes back

    public struct Rows: Decodable, Sendable { public var rows: [[Double?]?] }
    public struct Spans: Decodable, Sendable { public var spans: [Span] }
    public struct Span: Decodable, Equatable, Sendable {
        public var n: Int
        public var lo: Double?, loAt: Double?, hi: Double?, hiAt: Double?, sum: Double?
    }

    public struct Point: Equatable, Sendable {
        public var at: Date
        public var value: Double
    }

    /// The rows that have this reading, from `since` on: the first asked for can be from long before it.
    public static func values(_ r: Reading, in rows: [[Double?]?], since: Date) -> [Point] {
        rows.compactMap { row in
            guard let row, let m = row.first ?? nil, r.column < row.count, let v = row[r.column] else { return nil }
            let at = Date(timeIntervalSince1970: m * 60)
            return at < since - 60 ? nil : Point(at: at, value: v / r.scale)
        }
    }

    public struct Day: Equatable, Sendable {
        public var start: Date
        public var low: Point?, high: Point?
        /// Energy, Wh, and how many minutes `usedWh` was measured for: it's never made up for the rest.
        public var collectedWh: Int?
        public var usedWh: Int?, usedMinutes: Int?
    }

    /// `solar`: the charger's count over `solarDays`; `used`: energy used over `days`.
    public static func days(
        _ starts: [Date], _ r: Reading, _ spans: [Span], solar: [Span] = [], used: [Span] = []
    ) -> [Day] {
        func point(_ v: Double?, _ at: Double?) -> Point? {
            guard let v, let at else { return nil }
            return .init(at: Date(timeIntervalSince1970: at * 60), value: v / r.scale)
        }
        return zip(starts, spans).enumerated().map { i, x in
            var d = Day(start: x.0, low: point(x.1.lo, x.1.loAt), high: point(x.1.hi, x.1.hiAt))
            if i < solar.count { d.collectedWh = solar[i].hi.map { Int($0 * 10) } }
            if i < used.count, let sum = used[i].sum {
                d.usedWh = Int((sum / 60).rounded())
                d.usedMinutes = used[i].n
            }
            return d
        }
    }
}
