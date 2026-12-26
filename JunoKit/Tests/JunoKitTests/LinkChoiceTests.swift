import XCTest
@testable import JunoKit

/// Which way the phone reaches the hub, and noticing a dead server connection. Pure: nothing here connects to anything.
final class LinkChoiceTests: XCTestCase {
    private let t0 = Date(timeIntervalSince1970: 1_000_000)
    private var link = LinkChoice()

    override func setUp() { link = LinkChoice() }

    @discardableResult
    private func at(_ s: Double, bluetooth: Bool, server: Bool, hubOnServer: Bool? = nil) -> LinkChoice.Way {
        link.update(bluetooth: bluetooth, server: server, hubOnServer: hubOnServer ?? server, now: t0 + s)
        return link.way
    }
    private func wantsServer(_ s: Double) -> Bool { link.wantsServer(now: t0 + s) }

    func testTheServerIsTriedAtOnce() {
        XCTAssertEqual(at(0, bluetooth: false, server: false), .searching)
        XCTAssertTrue(wantsServer(0))
        XCTAssertEqual(at(0.5, bluetooth: false, server: true), .server)
    }

    func testBluetoothTakesOverAtOnceTheFirstTime() {
        at(0, bluetooth: false, server: true)
        XCTAssertEqual(at(1, bluetooth: true, server: true), .bluetooth)
        XCTAssertFalse(wantsServer(1))
    }

    func testADropGoesStraightToTheServer() {
        at(0, bluetooth: true, server: false)
        XCTAssertEqual(at(60, bluetooth: false, server: false), .searching)
        XCTAssertTrue(wantsServer(60))
        XCTAssertEqual(at(61, bluetooth: false, server: true), .server)
    }

    func testAfterADropBluetoothHasToHoldSteady() {
        at(0, bluetooth: true, server: false)
        at(60, bluetooth: false, server: true)
        XCTAssertEqual(at(62, bluetooth: true, server: true), .server)
        XCTAssertEqual(at(69, bluetooth: false, server: true), .server)  // it dropped again: start over
        XCTAssertEqual(at(70, bluetooth: true, server: true), .server)
        XCTAssertEqual(at(79, bluetooth: true, server: true), .server)
        XCTAssertTrue(wantsServer(79))
        XCTAssertEqual(at(80, bluetooth: true, server: true), .bluetooth)
        XCTAssertFalse(wantsServer(80))
    }

    func testAfterADropWithNoServerBluetoothIsUsedAtOnce() {
        at(0, bluetooth: true, server: false)
        at(60, bluetooth: false, server: false)
        XCTAssertEqual(at(62, bluetooth: true, server: false), .bluetooth)
    }

    /// Space Beam off, the phone on mobile data: the server answers but can't reach the hub.
    func testAServerWithoutTheHubDoesntHoldBluetoothBack() {
        at(0, bluetooth: true, server: false)
        XCTAssertEqual(at(60, bluetooth: false, server: true, hubOnServer: false), .server)
        XCTAssertEqual(at(62, bluetooth: true, server: true, hubOnServer: false), .bluetooth)
    }

    /// The hub answers a command on the connection it came by.
    func testTheServerStaysOpenUntilItsCommandsAreAnswered() {
        at(0, bluetooth: false, server: true)
        link.sentToServer("a", now: t0); link.sentToServer("b", now: t0)
        XCTAssertEqual(at(1, bluetooth: true, server: true), .bluetooth)
        link.answered("a")
        XCTAssertTrue(wantsServer(1))
        link.answered("b")
        XCTAssertFalse(wantsServer(1))
    }

    func testAnUnansweredCommandDoesntKeepTheServerOpenForever() {
        at(0, bluetooth: false, server: true)
        link.sentToServer("a", now: t0)
        at(1, bluetooth: true, server: true)
        XCTAssertTrue(wantsServer(19))
        XCTAssertFalse(wantsServer(21))
    }

    // MARK: A dead connection

    func testAConnectionThatIsHeardIsLeftAlone() {
        var q = QuietCheck(now: t0)
        for s in stride(from: 0.0, through: 60, by: 5) {
            q.heard(now: t0 + s)
            XCTAssertEqual(q.check(now: t0 + s + 4), .fine)
        }
    }

    func testAQuietOneIsAskedOnceThenGivenUp() {
        var q = QuietCheck(now: t0)
        XCTAssertEqual(q.check(now: t0 + 7), .fine)
        XCTAssertEqual(q.check(now: t0 + 8), .ask)
        XCTAssertEqual(q.check(now: t0 + 10), .fine)
        XCTAssertEqual(q.check(now: t0 + 12), .dead)
    }

    /// The server is there but the hub is off: nothing arrives except the answers, and that's fine.
    func testAnAnswerKeepsIt() {
        var q = QuietCheck(now: t0)
        XCTAssertEqual(q.check(now: t0 + 8), .ask)
        q.heard(now: t0 + 9)
        XCTAssertEqual(q.check(now: t0 + 12), .fine)
        XCTAssertEqual(q.check(now: t0 + 17), .ask)
    }

    func testANewNetworkAsksAtOnce() {
        var q = QuietCheck(now: t0)
        q.heard(now: t0 + 5)
        q.networkChanged()
        XCTAssertEqual(q.check(now: t0 + 6), .ask)
        XCTAssertEqual(q.check(now: t0 + 8), .fine)
        XCTAssertEqual(q.check(now: t0 + 10), .dead)
    }
}
