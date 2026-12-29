import XCTest

@testable import JunoKit

final class VanHistoryTests: XCTestCase {
    private let calendar: Calendar = {
        var c = Calendar(identifier: .gregorian)
        c.timeZone = TimeZone(identifier: "America/Los_Angeles")!
        return c
    }()
    private func date(_ month: Int, _ day: Int, _ hour: Int = 0) -> Date {
        calendar.date(from: DateComponents(year: 2026, month: month, day: day, hour: hour))!
    }

    func testMinutesAreSpreadEvenly() {
        let from = Date(timeIntervalSince1970: 60 * 1000 + 30)
        XCTAssertEqual(VanHistory.minutes(from: from, to: from + 180), [1000, 1001, 1002, 1003])
        XCTAssertEqual(VanHistory.minutes(from: from, to: from), [1000])
        XCTAssertEqual(VanHistory.minutes(from: from, to: from - 600), [])
        let month = VanHistory.minutes(from: from, to: from + 30 * 86400)
        XCTAssertEqual(month.count, 48)
        XCTAssertEqual([month.first, month.last], [1000, 1000 + 43200])
        XCTAssertEqual(month, Array(Set(month)).sorted())  // the server refuses any other order
    }

    func testDaysAreWholeOnes() {
        let now = date(12, 29, 11)
        XCTAssertEqual(
            VanHistory.days(from: date(12, 27, 15), to: now, now: now, calendar: calendar),
            [date(12, 27), date(12, 28), date(12, 29), date(12, 30)])
        // Up to now, whatever was asked.
        XCTAssertEqual(
            VanHistory.days(from: now, to: date(12, 31), now: now, calendar: calendar), [date(12, 29), date(12, 30)])
        XCTAssertEqual(VanHistory.days(from: date(12, 30), to: date(12, 31), now: now, calendar: calendar), [])
        // November 29 is half forgotten.
        XCTAssertEqual(
            VanHistory.days(from: date(10, 1), to: now, now: now, calendar: calendar).first, date(11, 30))
        XCTAssertEqual(VanHistory.days(from: date(10, 1), to: date(10, 9), now: now, calendar: calendar), [])
    }

    func testDaysTheClocksChange() {
        let now = date(11, 3, 12)
        let days = VanHistory.days(from: date(10, 31), to: now, now: now, calendar: calendar)
        XCTAssertEqual(days, [date(10, 31), date(11, 1), date(11, 2), date(11, 3), date(11, 4)])
        XCTAssertEqual(days[2].timeIntervalSince(days[1]), 25 * 3600)
        XCTAssertEqual(
            VanHistory.solarDays(days, calendar: calendar).map { calendar.component(.hour, from: $0) }, [3, 3, 3, 3, 3])
    }

    func testRowsByName() throws {
        // As every side's examples have it, then one from before the fan, an empty one and none.
        let url = URL(fileURLWithPath: #filePath).deletingLastPathComponent()
            .appendingPathComponent("../../../firmware/test/fixtures/fan.json")
        struct Examples: Decodable { var row: [Double?] }
        let row = try JSONDecoder().decode(Examples.self, from: Data(contentsOf: url)).row
        let at = Date(timeIntervalSince1970: 29_500_000 * 60)
        let expected: [VanHistory.Reading: Double] = [
            .battery: 88, .batteryVolts: 13.26, .batteryAmps: -5.2, .solar: 0, .fridge: 36.5, .inside: 62, .co2: 640,
            .fanSpeed: 6, .used: 69,
        ]
        for r in VanHistory.Reading.allCases {
            let got = VanHistory.values(r, in: [row], since: at)
            XCTAssertEqual(got.map(\.at), [at], "\(r)")
            XCTAssertEqual(got[0].value, expected[r]!, accuracy: 0.001, "\(r)")
        }
        XCTAssertEqual(
            VanHistory.values(.fanSpeed, in: [Array(row.prefix(13)), nil, [29_500_001], row], since: at).count, 1)
        XCTAssertEqual(VanHistory.values(.battery, in: [row], since: at + 3600), [])  // from before what was asked
    }

    func testDaysFromSpans() throws {
        let json = #"{"spans":[{"n":1440,"lo":365,"loAt":1000,"hi":402,"hiAt":1200,"sum":9},{"n":0}]}"#
        let spans = try JSONDecoder().decode(VanHistory.Spans.self, from: Data(json.utf8)).spans
        let start = Date(timeIntervalSince1970: 0)
        let days = VanHistory.days(
            [start, start + 86400, start + 2 * 86400], .fridge, spans,
            solar: [.init(n: 5, hi: 81), .init(n: 0)], used: [.init(n: 900, sum: 41_530), .init(n: 0)])
        XCTAssertEqual(days.count, 2)
        XCTAssertEqual(days[0].low, .init(at: Date(timeIntervalSince1970: 60_000), value: 36.5))
        XCTAssertEqual(days[0].high?.value, 40.2)
        XCTAssertEqual([days[0].collectedWh, days[0].usedWh, days[0].usedMinutes], [810, 692, 900])
        XCTAssertEqual(days[1], .init(start: start + 86400))
    }
}
