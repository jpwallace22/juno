import XCTest
@testable import JunoKit

/// Whether the hub is here, lost or not known, and where a press goes. Pure: nothing here connects to anything.
final class HubSessionTests: XCTestCase {
    private typealias Way = HubSession.Way
    private let t0 = Date(timeIntervalSince1970: 1_000_000)
    private var hub = HubSession()

    override func setUp() { hub = HubSession() }

    private func route(_ s: Double, _ bluetooth: Way, _ server: Way, answers: Bool = true) -> HubSession.Route? {
        hub.update(bluetooth: bluetooth, server: server, answers: answers, now: t0 + s)
        return hub.route(now: t0 + s)
    }

    func testStates() {
        XCTAssertEqual(Way(.none, heard: t0).state(at: t0), .lost)
        XCTAssertEqual(Way(.opening).state(at: t0), .notKnown)
        XCTAssertEqual(Way(.up).state(at: t0), .notKnown)
        let asked = Way(.up, heard: t0, asked: t0 - 60)
        XCTAssertEqual(asked.state(at: t0 + 11), .here)
        XCTAssertEqual(asked.state(at: t0 + 13), .lost)
        XCTAssertEqual(Way(.up, heard: t0 - 600, asked: t0).state(at: t0 + 11), .notKnown)  // only just asked
        XCTAssertEqual(Way(.up, heard: t0 - 600).state(at: t0), .notKnown)  // nobody asked it to speak
    }

    func testWhatTheServerSays() {
        let heard = HubHeard(heardMs: 4000, askedMs: 30_000)
        XCTAssertEqual(heard.way(online: true, at: t0), Way(.up, heard: t0 - 4, asked: t0 - 30))
        XCTAssertEqual(heard.way(online: false, at: t0).state(at: t0), .lost)
        XCTAssertEqual(HubHeard().way(online: true, at: t0).state(at: t0), .notKnown)  // an older server
        // A silent socket isn't a hub.
        XCTAssertEqual(HubHeard(heardMs: 60_000, askedMs: 20_000).way(online: true, at: t0).state(at: t0), .lost)
    }

    func testWhereAPressGoes() {
        let here = Way(.up, heard: t0, asked: t0), none = Way(.none), opening = Way(.opening)
        XCTAssertEqual(route(0, here, none, answers: false), .bluetooth)
        XCTAssertEqual(route(0, here, here), .bluetooth)
        hub = HubSession()
        XCTAssertEqual(route(0, none, here), .server)
        XCTAssertEqual(route(0, none, opening, answers: false), .server)  // Juno was only just opened
        XCTAssertNil(route(0, none, none, answers: false))
        XCTAssertNil(route(0, none, none))  // the server answers, but the van's offline
    }

    func testTheOtherWayWhenOneIsLost() {
        let silent = Way(.up, heard: t0 - 60, asked: t0 - 60), quiet = Way(.up, heard: t0 - 60, asked: t0)
        XCTAssertEqual(route(0, silent, Way(.up, heard: t0)), .server)
        XCTAssertEqual(route(0, quiet, silent), .bluetooth)
        XCTAssertNil(route(0, silent, silent))
    }

    func testClockOffset() {
        var c = ClockOffset()
        XCTAssertNil(c.theirs(0))
        c.answered(asked: 1000, theirs: 5_000_000, now: 3500)  // took too long to go by
        XCTAssertNil(c.theirs(0))
        c.answered(asked: 1000, theirs: 5_000_900, now: 2800)
        c.answered(asked: 3000, theirs: 5_002_050, now: 3100)  // the quickest
        c.answered(asked: 5000, theirs: 5_004_900, now: 6000)
        XCTAssertEqual(c.theirs(3000), 5_002_000)
        for _ in 0..<4 { c.answered(asked: 10_000, theirs: 6_000_100, now: 10_200) }
        XCTAssertEqual(c.theirs(10_000), 6_000_000)
    }

    func testTicksGoForward() {
        let a = Ticks.now()
        XCTAssertGreaterThan(a, 0)
        XCTAssertGreaterThanOrEqual(Ticks.now(), a)
    }
}
