import XCTest
@testable import JunoKit

final class WeatherTests: XCTestCase {
    private func date(_ s: String) -> Date { ISO8601DateFormatter().date(from: s)! }
    private func degrees(_ sine: Double) -> Double { asin(sine) * 180 / .pi }

    /// The US Naval Observatory's figures (aa.usno.navy.mil, "Celestial Navigation Data"), for cities north and south, near the
    /// date line and near the pole, some with the day there other than the day in Greenwich.
    func testTheSunsHeightAsPublished() {
        for (lat, lon, at, want) in [
            (-33.87, 151.21, "2026-06-21T02:00:00Z", 32.688), (47.61, -122.33, "2026-12-31T20:00:00Z", 19.285),
            (0, -179, "2026-03-20T23:50:00Z", 86.674), (64.15, -21.94, "2026-09-10T07:30:00Z", 4.966),
            (35.68, 139.69, "2026-07-04T00:10:00Z", 54.022), (40.71, -74.01, "2026-12-31T16:20:00Z", 25.584),
        ] {
            let got = degrees(SunHeight.sine(latitude: lat, longitude: lon, at: date(at)))
            XCTAssertEqual(got, want, accuracy: 0.5, at)
        }
    }

    func testTheSunIsDownAtNight() {
        XCTAssertLessThan(SunHeight.sine(latitude: 40.71, longitude: -74.01, at: date("2026-12-31T05:00:00Z")), -0.8)
        XCTAssertEqual(SunHeight.overHour(latitude: 40.71, longitude: -74.01, from: date("2026-12-31T05:00:00Z")), 0)
    }

    /// The hub's tests read the same example. Its sun was worked out by another formula, outside Juno.
    func testTheMessageIsTheSharedExample() throws {
        let url = URL(fileURLWithPath: #filePath).deletingLastPathComponent()
            .appendingPathComponent("../../../firmware/test/fixtures/insights.json")
        let all = try XCTUnwrap(JSONSerialization.jsonObject(with: Data(contentsOf: url)) as? [String: Any])
        let place = try XCTUnwrap(all["place"] as? [String: Double])
        let want = try XCTUnwrap(all["weather"] as? [String: Any])
        let from = Date(timeIntervalSince1970: try XCTUnwrap(want["from"] as? Double))
        let cloud = try XCTUnwrap(want["cloud"] as? [Int])
        let hours = cloud.enumerated().map {
            WeatherMessage.Hour(at: from + Double($0.offset) * 3600, cloud: Double($0.element) / 100)
        }
        let made = try XCTUnwrap(
            WeatherMessage.data(
                hours, got: Date(timeIntervalSince1970: try XCTUnwrap(want["got"] as? Double)),
                latitude: place["latitude"]!, longitude: place["longitude"]!))
        let got = try XCTUnwrap(JSONSerialization.jsonObject(with: made) as? [String: Any])
        XCTAssertEqual(got as NSDictionary, want as NSDictionary)
        XCTAssertFalse(String(decoding: made, as: UTF8.self).contains("40.7"), "never the place itself")
    }

    func testOnlyHoursInARowAndAtMostTenDays() throws {
        let from = date("2026-12-31T11:00:00Z")
        func hours(_ n: [Int]) -> [WeatherMessage.Hour] { n.map { .init(at: from + Double($0) * 3600, cloud: 0.5) } }
        func sent(_ h: [WeatherMessage.Hour]) throws -> Int? {
            guard let d = WeatherMessage.data(h, got: from, latitude: 1, longitude: 1) else { return nil }
            let o = try XCTUnwrap(JSONSerialization.jsonObject(with: d) as? [String: Any])
            XCTAssertEqual((o["sun"] as? [Int])?.count, (o["cloud"] as? [Int])?.count)
            return (o["cloud"] as? [Int])?.count
        }
        XCTAssertNil(try sent([]))
        XCTAssertEqual(try sent(hours([0, 1, 2, 4, 5])), 3)  // up to the gap
        XCTAssertEqual(try sent(hours(Array(0..<300))), 240)
    }

    // MARK: When to ask

    private let now = Date(timeIntervalSince1970: 1_798_716_000)
    private func hub(_ can: [String] = ["weather"], got: TimeInterval? = nil) -> HubWelcome {
        HubWelcome(can: can, weatherGot: got.map { now - $0 })
    }

    func testWelcomeFromAnyHub() throws {
        let new = try XCTUnwrap(
            HubWelcome.decode(Data(#"{"t":"welcome","fw":"1","can":["weather"],"weatherGot":1798716000}"#.utf8)))
        XCTAssertEqual(new, HubWelcome(can: ["weather"], weatherGot: now))
        let old = try XCTUnwrap(HubWelcome.decode(Data(#"{"t":"welcome","fw":"1","boot":"x","cfg":3}"#.utf8)))
        XCTAssertEqual(old, HubWelcome(can: [], weatherGot: nil))
    }

    func testFetchedOnlyWhenTheHubsIsOld() {
        for (got, want) in [
            (nil, WeatherAsk.Next.fetch), (2 * 3600, .nothing), (3 * 3600 - 1, .nothing), (3 * 3600, .fetch),
            (-60, .nothing), (-3600, .fetch),  // from the future: a clock was wrong
        ] as [(TimeInterval?, WeatherAsk.Next)] {
            var ask = WeatherAsk()
            ask.welcomed(hub(got: got))
            XCTAssertEqual(ask.next(now), want, "\(String(describing: got))")
        }
    }

    func testNeverForAnOlderHubOrWithNone() {
        var ask = WeatherAsk()
        XCTAssertEqual(ask.next(now), .nothing)
        ask.welcomed(hub([]))
        XCTAssertEqual(ask.next(now), .nothing)
        ask.welcomed(hub())
        ask.lost()
        XCTAssertEqual(ask.next(now), .nothing)
    }

    func testFetchedOnceThenSentOnce() {
        var ask = WeatherAsk()
        ask.welcomed(hub())
        ask.fetching(now)
        XCTAssertEqual(ask.next(now + 2), .nothing)
        ask.fetched(now + 4)
        XCTAssertEqual(ask.next(now + 4), .send)
        XCTAssertEqual(ask.next(now + 6), .send)  // a press was on its way: still to send
        ask.sent()
        XCTAssertEqual(ask.next(now + 8), .nothing)
        XCTAssertEqual(ask.next(now + 4 + 3 * 3600), .fetch)
    }

    func testAFailureWaitsAQuarterOfAnHour() {
        var ask = WeatherAsk()
        ask.welcomed(hub())
        ask.fetching(now)
        ask.failed(now + 5)
        XCTAssertEqual(ask.next(now + 5 + 899), .nothing)
        ask.lost()
        ask.welcomed(hub())  // signing in again changes nothing
        XCTAssertEqual(ask.next(now + 5 + 899), .nothing)
        XCTAssertEqual(ask.next(now + 5 + 900), .fetch)
    }

    func testOneThatHangsIsGivenUp() {
        var ask = WeatherAsk()
        ask.welcomed(hub())
        ask.fetching(now)
        XCTAssertEqual(ask.next(now + 59), .nothing)
        XCTAssertEqual(ask.next(now + 60), .giveUp)
    }

    /// The connection went before the hub had it: the same one is sent again, without asking Apple again.
    func testKeptForTheNextSignIn() {
        var ask = WeatherAsk()
        ask.welcomed(hub())
        ask.fetching(now)
        ask.fetched(now)
        ask.sent()
        ask.lost()
        ask.welcomed(hub())  // it still has none
        XCTAssertEqual(ask.next(now + 60), .send)
        ask.sent()
        ask.lost()
        ask.welcomed(hub(got: 0))
        XCTAssertEqual(ask.next(now + 60), .nothing)
    }

    /// Refused for want of buffers: again, but not at once.
    func testRefusedByTheHub() {
        var ask = WeatherAsk()
        ask.welcomed(hub())
        ask.fetching(now)
        ask.fetched(now)
        ask.sent()
        ask.refused(now)
        XCTAssertEqual(ask.next(now + 899), .nothing)
        XCTAssertEqual(ask.next(now + 900), .send)
    }

    // MARK: Days gone by, for a hub that has never measured the panels

    private var wanting: HubWelcome { HubWelcome(can: ["weather"], weatherGot: now, weatherSince: now - 7 * 86400) }

    func testWelcomeAsksForDaysGoneBy() throws {
        let w = try XCTUnwrap(
            HubWelcome.decode(Data(#"{"t":"welcome","can":["weather"],"weatherSince":1798111200}"#.utf8)))
        XCTAssertEqual(w.weatherSince, Date(timeIntervalSince1970: 1_798_111_200))
    }

    func testDaysGoneByComeAfterTheDaysAhead() {
        var ask = WeatherAsk()
        var w = wanting
        w.weatherGot = nil
        ask.welcomed(w)
        XCTAssertEqual(ask.next(now), .fetch)
        ask.fetching(now)
        ask.fetched(now)
        XCTAssertEqual(ask.next(now), .send)
        ask.sent()
        XCTAssertEqual(ask.next(now), .fetchPast(now - 7 * 86400))
        ask.fetching(now)
        XCTAssertEqual(ask.next(now + 2), .nothing)
        ask.fetchedPast()
        XCTAssertEqual(ask.next(now + 3), .sendPast)
        ask.sentPast()
        XCTAssertEqual(ask.next(now + 4), .nothing)
    }

    /// A hub that starts over asks again, and Juno needn't be quit and opened for it.
    func testDaysGoneByAreSentWheneverTheHubAsks() {
        var ask = WeatherAsk()
        for t in [now, now + 60] {
            ask.welcomed(wanting)
            XCTAssertEqual(ask.next(t), .fetchPast(now - 7 * 86400))
            ask.fetching(t)
            ask.fetchedPast()
            XCTAssertEqual(ask.next(t + 1), .sendPast)
            ask.sentPast()
            XCTAssertEqual(ask.next(t + 2), .nothing)  // once for each time it asks
        }
        ask.lost()
        ask.welcomed(hub(got: 0))  // it has them
        XCTAssertEqual(ask.next(now + 70), .nothing)
    }

    func testDaysGoneByFailingWaitThreeHours() {
        var ask = WeatherAsk()
        ask.welcomed(wanting)
        ask.fetching(now)
        ask.failedPast(now)
        XCTAssertEqual(ask.next(now + 60), .nothing)
        ask.lost()
        var later = wanting
        later.weatherGot = now + 3 * 3600 - 10  // the days ahead go on as ever
        ask.welcomed(later)
        XCTAssertEqual(ask.next(now + 3 * 3600 - 1), .nothing)
        XCTAssertEqual(ask.next(now + 3 * 3600), .fetchPast(now - 7 * 86400))
    }

    func testDaysGoneByRefusedAreSentAgainLater() {
        var ask = WeatherAsk()
        ask.welcomed(wanting)
        ask.fetching(now)
        ask.fetchedPast()
        ask.sentPast()
        ask.refused(now)
        XCTAssertEqual(ask.next(now + 899), .nothing)
        XCTAssertEqual(ask.next(now + 900), .sendPast)
    }

    func testDaysGoneBySayTheyAre() throws {
        let h = [WeatherMessage.Hour(at: now, cloud: 0.5)]
        let d = try XCTUnwrap(WeatherMessage.data(h, got: now, latitude: 1, longitude: 1, past: true))
        XCTAssertEqual((try JSONSerialization.jsonObject(with: d) as? [String: Any])?["past"] as? Bool, true)
        let ahead = try XCTUnwrap(WeatherMessage.data(h, got: now, latitude: 1, longitude: 1))
        XCTAssertNil((try JSONSerialization.jsonObject(with: ahead) as? [String: Any])?["past"])
    }

    /// Closing Juno isn't a failure: the next opening asks.
    func testClosedWhileFetching() {
        var ask = WeatherAsk()
        ask.welcomed(hub())
        ask.fetching(now)
        ask.stopped()
        XCTAssertEqual(ask.next(now + 2), .fetch)
    }
}
