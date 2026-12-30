import XCTest
@testable import JunoKit

final class HeaterControlTests: XCTestCase {
    private let t = Date(timeIntervalSince1970: 1_800_000_000)
    private let ms: Int64 = 1_000_000

    /// A hub with a list, `s` seconds on.
    private func hear(
        _ c: inout HeaterControl, _ s: Int, on: Bool = false, set: Int = 65, want: String? = nil,
        _ list: [(String, String)] = []
    ) -> (taken: Bool, failed: String?) {
        let want = want.map { #","want":\#($0)"# } ?? ""
        let json =
            #"{"state":\#(on ? 1 : 0),"on":\#(on),"thermo":true,"set":\#(set),"f":true,"gear":1,"fault":0\#(want)}"#
        let h = try! JSONDecoder().decode(VanSnapshot.Heater.self, from: Data(json.utf8))
        let items = list.map { PressReport.Item(id: $0.0, dev: "heater", st: $0.1, why: nil) }
        let now = ms + Int64(s) * 1000
        return c.apply(
            h, .init(up: Int64(s) * 1000 + 500_000, at: nil, from: 0, list: items), at: t + Double(s), written: now,
            now: now)
    }

    func testATapThenTheHubsWantThenTheReading() {
        var c = HeaterControl()
        XCTAssertNil(c.shown)
        _ = hear(&c, 0)
        c.ask(.init(on: true), id: "a", made: ms)
        XCTAssertEqual(c.shown?.isOn, true); XCTAssertEqual(c.power, true); XCTAssertTrue(c.waiting)
        c.ask(.init(temp: 71), id: "b", made: ms + 500)
        // The hub has one of the two: both still show.
        _ = hear(&c, 1, want: #"{"on":true,"thermo":true}"#, [("a", "working")])
        XCTAssertEqual(c.shown?.isOn, true); XCTAssertEqual(c.shown?.setTemp, 71)
        _ = hear(&c, 5, on: true, want: #"{"set":71}"#, [("a", "done"), ("b", "working")])
        XCTAssertNil(c.power); XCTAssertEqual(c.shown?.setTemp, 71); XCTAssertTrue(c.waiting)
        _ = hear(&c, 9, on: true, set: 71, [("a", "done"), ("b", "done")])
        XCTAssertFalse(c.waiting); XCTAssertEqual(c.shown?.setTemp, 71)
    }

    /// −/+ shows at once, isn't waiting for the hub yet, and goes out once, as made at the last tap.
    func testStepsShowUntilTheyAreSent() {
        var c = HeaterControl()
        _ = hear(&c, 0, set: 65)
        c.set(temp: 66)
        let last = Ticks.now()
        c.set(temp: 67)
        let after = Ticks.now()
        XCTAssertEqual(c.shown?.setTemp, 67); XCTAssertFalse(c.waiting)
        _ = hear(&c, 1, set: 65)
        XCTAssertEqual(c.shown?.setTemp, 67)  // a snapshot in between changes nothing
        let d = c.takeDraft()
        XCTAssertEqual(d?.command, .init(temp: 67))
        XCTAssertTrue((last...after).contains(d?.made ?? 0))
        XCTAssertNil(c.takeDraft()); XCTAssertEqual(c.shown?.setTemp, 65)
        c.set(gear: 3)
        XCTAssertEqual(c.shown?.gear, 3); XCTAssertEqual(c.takeDraft()?.command, .init(gear: 3))
    }

    /// Suspended between the tap and sending it: too late, by the rule the hub and the server go by.
    func testAPressSentTooLate() {
        XCTAssertFalse(Waits.isLate(ms, now: ms)); XCTAssertFalse(Waits.isLate(ms, now: ms + 5000))
        XCTAssertTrue(Waits.isLate(ms, now: ms + 5001)); XCTAssertTrue(Waits.isLate(ms, now: ms + 3_600_000))
    }

    func testSomeoneElsesPressShowsToo() {
        var c = HeaterControl()
        _ = hear(&c, 0, on: true, want: #"{"on":false}"#, [("theirs", "working")])
        XCTAssertEqual(c.shown?.isOn, false); XCTAssertEqual(c.shown?.machineState, 2); XCTAssertEqual(c.power, false)
    }

    func testAFailureGoesBackAndSaysSo() {
        var c = HeaterControl()
        _ = hear(&c, 0)
        c.ask(.init(on: true), id: "a", made: ms)
        XCTAssertEqual(hear(&c, 10, [("a", "failed")]).failed, "Heater didn't respond")
        XCTAssertEqual(c.shown?.isOn, false); XCTAssertFalse(c.waiting)
        c.ask(.init(on: true), id: "b", made: ms + 11_000)
        XCTAssertEqual(c.refused(.init(id: "b", why: "van-offline")), "Van offline")
        XCTAssertFalse(c.waiting)
    }

    /// By the other way, late; and two in one second.
    func testAnOlderSnapshotIsLeftOut() {
        var c = HeaterControl()
        XCTAssertTrue(hear(&c, 5, on: true).taken)
        XCTAssertFalse(hear(&c, 4).taken); XCTAssertFalse(hear(&c, 5).taken)
        XCTAssertEqual(c.shown?.isOn, true)
        let h = try! JSONDecoder().decode(
            VanSnapshot.Heater.self,
            from: Data(#"{"state":0,"on":false,"thermo":true,"set":65,"f":true,"gear":1,"fault":0}"#.utf8))
        let r = PressReport(up: 505_200, at: nil, from: 0, list: [])
        XCTAssertTrue(c.apply(h, r, at: t + 5, written: nil).taken)
        XCTAssertEqual(c.shown?.isOn, false)
    }
}
