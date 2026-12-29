import XCTest

@testable import JunoKit

final class FanOffButtonTests: XCTestCase {
    private let t = Date(timeIntervalSince1970: 1_800_000_000)
    private func fan(on: Bool, busy: Bool = false) -> FanOffButton {
        var b = FanOffButton()
        b.heard(on: on, busy: busy, at: t, now: t)
        return b
    }

    func testWhatTheHubSays() {
        XCTAssertEqual(FanOffButton().look(at: t), .unknown)
        XCTAssertEqual(fan(on: true).look(at: t), .on)
        XCTAssertEqual(fan(on: false).look(at: t), .off)
        XCTAssertEqual(fan(on: false, busy: true).look(at: t), .turningOff)
        XCTAssertEqual(fan(on: false, busy: true).look(at: t + 61), .unknown)  // never heard how it ended
    }

    func testAPressThatWorks() {
        var b = fan(on: true)
        b.pressed(at: t + 1)
        XCTAssertEqual(b.look(at: t + 1), .turningOff)  // at once
        b.heard(on: true, busy: false, at: t + 1.5, now: t + 1.5)  // from before the hub had it
        XCTAssertEqual(b.look(at: t + 2), .turningOff)
        b.answered(ok: true, at: t + 2)
        b.heard(on: true, busy: false, at: t + 2, now: t + 2.5)  // just behind the answer
        XCTAssertEqual(b.look(at: t + 3), .turningOff)
        b.heard(on: false, busy: true, at: t + 5, now: t + 5)
        XCTAssertEqual(b.look(at: t + 5), .turningOff)
        b.heard(on: false, busy: false, at: t + 9, now: t + 9)
        XCTAssertEqual(b.look(at: t + 9), .off)
    }

    func testAPressThatFails() {
        var refused = fan(on: true)
        refused.pressed(at: t + 1)
        refused.answered(ok: false, at: t + 3)
        XCTAssertEqual(refused.look(at: t + 3), .didntStop)
        XCTAssertEqual(refused.look(at: t + 64), .on)  // and can be tapped again meanwhile

        var gaveUp = fan(on: true)
        gaveUp.pressed(at: t + 1)
        gaveUp.answered(ok: true, at: t + 1)
        gaveUp.heard(on: true, busy: false, at: t + 12, now: t + 12)
        XCTAssertEqual(gaveUp.look(at: t + 12), .didntStop)
        gaveUp.heard(on: false, busy: false, at: t + 20, now: t + 20)  // turned off some other way
        XCTAssertEqual(gaveUp.look(at: t + 20), .off)
    }

    /// The answer was lost, or the server only passed it on: an old copy from before says nothing.
    func testAPressNobodyAnswered() {
        var b = fan(on: true)
        b.pressed(at: t)
        b.answered(ok: nil, at: t + 1)
        b.heard(on: true, busy: false, at: t + 4, now: t + 9)
        XCTAssertEqual(b.look(at: t + 9), .turningOff)
        var worked = b
        worked.heard(on: false, busy: false, at: t + 8, now: t + 10)
        XCTAssertEqual(worked.look(at: t + 10), .off)
        b.heard(on: true, busy: false, at: t + 8, now: t + 10)
        XCTAssertEqual(b.look(at: t + 10), .didntStop)
    }

    func testNothingHeardAfterAPress() {
        var b = fan(on: true)
        b.pressed(at: t)
        b.answered(ok: true, at: t + 1)
        XCTAssertEqual(b.look(at: t + 61), .on)
    }

    func testAnOlderReadingIsLeftOut() {
        var b = fan(on: false)
        b.heard(on: true, busy: false, at: t - 30, now: t + 1)
        XCTAssertEqual(b.look(at: t + 1), .off)
    }
}
