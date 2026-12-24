import XCTest
@testable import JunoKit

/// Holding down a − or + button: the hub screen's rule (firmware test_hold).
final class HoldTests: XCTestCase {
    private func hold(_ k: Hold.Kind, _ seconds: Double) -> (steps: Int, big: Int) {
        var h = Hold(k), steps = 0, big = 0
        for i in 0...Int(seconds / 0.02) {
            if let s = h.held(Double(i) * 0.02) { steps += 1; big += s.big ? 1 : 0 }
        }
        return (steps, big)
    }

    func testATapIsOneStep() {
        var h = Hold(.timer)
        XCTAssertNil(h.held(0.1)); XCTAssertNil(h.held(0.39))
        XCTAssertTrue(h.release())
    }

    func testHeldItRepeatsAndLettingGoAddsNothing() {
        var h = Hold(.degrees)
        XCTAssertEqual(h.held(0.4), .init(big: false))
        XCTAssertNil(h.held(0.42))
        XCTAssertFalse(h.release())
    }

    func testHowFast() {
        XCTAssertEqual(Double(hold(.timer, 1.98).steps), 13, accuracy: 1)
        XCTAssertEqual(hold(.timer, 1.98).big, 0)
        XCTAssertEqual(Double(hold(.timer, 3).big), 8, accuracy: 1)
        XCTAssertEqual(Double(hold(.degrees, 1.98).steps), 13, accuracy: 1)
        XCTAssertEqual(Double(hold(.degrees, 3).steps), 25, accuracy: 2)
        XCTAssertEqual(hold(.degrees, 9).big, 0)
        XCTAssertEqual(Double(hold(.few, 3).steps), 14, accuracy: 1)
    }

    func testASlowMomentDoesntMakeItJump() {
        var h = Hold(.degrees)
        XCTAssertNotNil(h.held(3))
        XCTAssertNil(h.held(3.02))
    }

    /// The hub says where the heater's temperature ends.
    func testTheHeaterStopsAtItsRange() throws {
        func status(_ more: String) throws -> Velit.Status {
            let j = #"{"state":0,"on":false,"thermo":true,"set":70,"f":true,"gear":3,"fault":0"# + more + "}"
            return try JSONDecoder().decode(VanSnapshot.Heater.self, from: Data(j.utf8)).status
        }
        let s = try status(#","setLo":40,"setHi":99"#)
        XCTAssertTrue(s.goesOn(from: 41, up: false) && s.goesOn(from: 98, up: true))
        XCTAssertFalse(s.goesOn(from: 40, up: false) || s.goesOn(from: 99, up: true) || s.goesOn(from: 38, up: false))
        XCTAssertTrue(s.goesOn(from: 40, up: true) && s.goesOn(from: 99, up: false))
        XCTAssertFalse(try status("").goesOn(from: 70, up: false))  // a hub that doesn't say: taps only
    }
}
