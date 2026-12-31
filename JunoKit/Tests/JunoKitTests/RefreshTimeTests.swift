import XCTest
@testable import JunoKit

/// A background refresh ends in time, whatever the hub and the server do. The clock here is made up.
final class RefreshTimeTests: XCTestCase {
    private let t: Int64 = 5_000_000
    private func ms(_ s: Double) -> Int64 { t + Int64(s * 1000) }

    /// Runs one with a hub that fails after `hub` seconds (nil: silent), and a server that never answers.
    private func run(hub: Double?) -> (asked: [Double], ended: Double) {
        var r = RefreshTime(now: t), now = 0.0, asked: [Double] = [], failed = false
        while now < 60 {
            if let hub, !failed, now >= hub { failed = true; r.hubFailed() }
            switch r.next(now: ms(now)) {
            case .wait(let s):
                XCTAssertGreaterThan(s, 0)
                now += failed || hub == nil ? s : min(s, max(hub! - now, 0.001))
            case .askServer(let within):
                asked.append(now)
                XCTAssertEqual(now + within, RefreshTime.all, accuracy: 0.01)
            case .giveUp: return (asked, now)
            }
        }
        return (asked, .infinity)
    }

    func testItEndsInsideWatchOSsLimit() {
        XCTAssertLessThanOrEqual(RefreshTime.all, 12)  // watchOS stops the app at 15 s, and launching counts
        for hub in [nil, 0, 0.5, 3, 5.99, 6, 9] as [Double?] {
            let r = run(hub: hub)
            XCTAssertEqual(r.ended, RefreshTime.all, accuracy: 0.01)
            XCTAssertEqual(r.asked.count, 1, "asked once, hub \(String(describing: hub))")
            XCTAssertEqual(r.asked[0], min(hub ?? RefreshTime.hub, RefreshTime.hub), accuracy: 0.01)
        }
    }

    /// The watch slept through it: nothing is asked with no time left for an answer.
    func testWokenTooLate() {
        var r = RefreshTime(now: t)
        XCTAssertEqual(r.next(now: ms(40)), .giveUp)
    }

    func testWhatItWaitsFor() {
        var r = RefreshTime(now: t)
        XCTAssertEqual(r.waitingFor, "the hub")
        r.hubFailed()
        _ = r.next(now: ms(1))
        XCTAssertEqual(r.waitingFor, "the server")
    }
}
