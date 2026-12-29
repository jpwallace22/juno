import XCTest
@testable import JunoKit

/// What the phone and watch show of the roof fan and what their controls ask the hub (docs/HUB.md, "Roof fan").
final class FanControlTests: XCTestCase {
    typealias Fan = VanSnapshot.Fan
    private let t0 = Date(timeIntervalSince1970: 1_790_000_000)

    private func fan(
        _ mode: Fan.Mode, running: Bool? = nil, speed: Int = 0, lid: Bool = false, out: Bool = true,
        set: Int = 72, timerS: Int = 0, w: Double = 0, note: String? = nil
    ) -> Fan {
        Fan(
            mode: mode, running: running ?? (speed > 0), speed: speed, lidOpen: lid, airOut: out, set: set,
            timerS: timerS,
            timerSteps: Array(stride(from: 5, through: 240, by: 5)), w: w, busy: false, resyncing: false, note: note,
            age: 0, freshS: 30)
    }
    private func control(_ f: Fan) -> FanControl { var c = FanControl(); c.apply(f, at: t0); return c }
    private func ack(_ id: String, _ ok: Bool, why: String? = nil, _ f: Fan? = nil) -> ServerMessage.HeaterAck {
        .init(id: id, ok: ok, why: why, heater: nil, fan: f, lastSeen: nil)
    }

    // MARK: Words, the hub screen's

    func testAuto() {
        let f = fan(.auto, speed: 3, lid: true, w: 8.4)
        XCTAssertEqual(f.hero, "72°"); XCTAssertEqual(f.heroWord, "Set temperature")
        XCTAssertEqual(f.air, "Air out"); XCTAssertEqual(f.reading, "Speed 3 · Air out")
        XCTAssertEqual(f.watts, "8 W")
        XCTAssertTrue(f.canSet && f.canAir)
        XCTAssertFalse(f.canSpeed || f.canLid || f.canTimer)
    }

    func testAutoWaiting() {
        let f = fan(.auto)
        XCTAssertEqual(f.air, "Standby"); XCTAssertEqual(f.reading, "Speed 0 · Standby")
        XCTAssertFalse(f.canAir)
    }

    func testManual() {
        let f = fan(.manual, speed: 6, lid: true, out: false, timerS: 2220)
        XCTAssertEqual(f.hero, "6"); XCTAssertEqual(f.heroWord, "Speed")
        XCTAssertEqual(f.reading, "Air in"); XCTAssertEqual(f.timerLeft, "37m left")
        XCTAssertTrue(f.canSpeed && f.canAir && f.canLid && f.canTimer)
        XCTAssertFalse(f.canSet)
    }

    func testLidClosedInManualIsRecirc() {
        let f = fan(.manual, speed: 6)
        XCTAssertEqual(f.reading, "Recirc")
        XCTAssertFalse(f.canAir)
        XCTAssertTrue(f.canLid)
    }

    func testOffAndVent() {
        for (f, word) in [(fan(.off), "Off"), (fan(.vent, lid: true), "Vent")] {
            XCTAssertEqual(f.hero, word); XCTAssertEqual(f.heroWord, "Fan stopped"); XCTAssertEqual(f.reading, "")
            XCTAssertNil(f.timerLeft)
            XCTAssertTrue(f.canSpeed)  // moving the slider starts Manual
            XCTAssertFalse(f.canAir || f.canLid || f.canSet || f.canTimer)
        }
    }

    func testTimerText() {
        for (s, text) in [(0, "Off"), (30, "1m"), (2220, "37m"), (5400, "90m"), (6000, "1h 40m"), (7200, "2h")] {
            XCTAssertEqual(fan(.manual, speed: 1, timerS: s).timerText, text)
        }
    }

    // MARK: Asking

    /// What's asked for shows at once; the hub's answer then decides.
    func testATapShowsAtOnceAndTheAnswerDecides() {
        var c = control(fan(.off))
        c.ask(.init(mode: .vent), id: "a")
        XCTAssertEqual(c.mode, .vent)
        XCTAssertTrue(c.waiting)
        XCTAssertTrue(c.answer(ack("a", true, fan(.vent, lid: true))))
        XCTAssertEqual(c.mode, .vent); XCTAssertEqual(c.shown?.lidOpen, true)
        XCTAssertFalse(c.waiting)
        // Later the hub finds the fan didn't do it.
        c.apply(fan(.off, note: "no change"), at: t0 + 5)
        XCTAssertEqual(c.mode, .off); XCTAssertEqual(c.notice, "No change")
    }

    func testAFailureGoesBackAndSaysWhy() {
        var c = control(fan(.off))
        c.ask(.init(mode: .manual), id: "a")
        XCTAssertTrue(c.answer(ack("a", false, why: "fan-not-responding", fan(.off, note: "fan not responding"))))
        XCTAssertEqual(c.mode, .off); XCTAssertEqual(c.notice, "Fan not responding"); XCTAssertFalse(c.waiting)
        c.ask(.init(mode: .manual), id: "b")
        XCTAssertNil(c.notice)  // a new tap clears it
        XCTAssertTrue(c.answer(ack("b", false, why: "van-offline")))
        XCTAssertEqual(c.mode, .off); XCTAssertEqual(c.notice, "Van offline")
        c.apply(fan(.off), at: t0 + 5)
        XCTAssertNil(c.notice)
    }

    /// The latest tap stays on screen while earlier ones are answered.
    func testTheLatestTapWins() {
        var c = control(fan(.off))
        c.ask(.init(mode: .vent), id: "a"); c.ask(.init(mode: .auto), id: "b")
        _ = c.answer(ack("a", true, fan(.vent, lid: true)))
        XCTAssertEqual(c.mode, .auto)
        _ = c.answer(ack("b", true, fan(.auto)))
        XCTAssertEqual(c.mode, .auto); XCTAssertFalse(c.waiting)
    }

    /// The server sends every answer to every app: the heater's aren't the fan's, and someone else's fan
    /// answer still brings its state.
    func testWhoseAnswerItIs() {
        var c = control(fan(.off))
        XCTAssertFalse(c.answer(ack("heater-1", true)))
        XCTAssertFalse(c.answer(ack("heater-2", false, why: "heater-not-responding")))
        XCTAssertTrue(c.answer(ack("someone", true, fan(.vent, lid: true))))
        XCTAssertEqual(c.mode, .vent)
        XCTAssertTrue(c.answer(ack("someone", false, why: "fan-not-responding")))
        XCTAssertNil(c.notice)
    }

    func testNoAnswerAtAll() {
        var c = control(fan(.off))
        c.ask(.init(mode: .vent), id: "a")
        c.giveUp("other"); XCTAssertTrue(c.waiting)
        c.giveUp("a")
        XCTAssertEqual(c.mode, .off); XCTAssertEqual(c.notice, "Fan not responding")
    }

    /// With the hub's list: it decides, not a lost connection.
    func testTheHubsListDecides() {
        func list(_ st: String?, _ up: Int64) -> PressReport {
            .init(
                up: up, at: nil, from: 0,
                list: st.map { [.init(id: "a", dev: "fan", st: $0, why: "fan-not-responding")] } ?? [])
        }
        var c = FanControl()
        c.apply(fan(.off), list(nil, 1000), at: t0, written: 1000, now: 1000)
        c.ask(.init(mode: .vent), id: "a", made: 2000)
        XCTAssertTrue(c.answer(ack("a", false, why: "link-lost")))
        XCTAssertEqual(c.mode, .vent); XCTAssertTrue(c.waiting)
        var failed = c
        c.apply(fan(.vent, lid: true), list("working", 3000), at: t0 + 2, written: 3000, now: 3000)
        XCTAssertEqual(c.mode, .vent); XCTAssertFalse(c.waiting); XCTAssertNil(c.notice)
        failed.apply(fan(.off), list("failed", 3000), at: t0 + 2, written: 3000, now: 3000)
        XCTAssertEqual(failed.mode, .off); XCTAssertEqual(failed.notice, "Fan not responding")
    }

    // MARK: Slider and -/+

    func testDraggingTheSliderInVentShowsManual() {
        var c = control(fan(.vent, lid: true))
        c.drag(4)
        XCTAssertEqual(c.shown?.speed, 4); XCTAssertEqual(c.mode, .manual)
        XCTAssertEqual(c.takeDraft(), .init(mode: .manual, speed: 4))
        XCTAssertNil(c.takeDraft())
    }

    func testSpeedWithTheLidClosedKeepsItClosed() {
        var c = control(fan(.manual, speed: 6))
        c.drag(3)
        XCTAssertEqual(c.shown?.lidOpen, false)
    }

    func testStepsAddUpUntilSent() {
        var c = control(fan(.auto, speed: 3, lid: true))
        c.step(up: true); c.step(up: true); c.step(up: false)
        XCTAssertEqual(c.shown?.hero, "73°")
        XCTAssertEqual(c.takeDraft(), .init(set: 73))
        c = control(fan(.manual, speed: 9, lid: true))
        c.step(up: true); c.step(up: true)
        XCTAssertEqual(c.takeDraft(), .init(mode: .manual, speed: 10))
        c = control(fan(.vent, lid: true))
        c.step(up: true)
        XCTAssertNil(c.takeDraft())
    }

    /// From the time left, by the hub's own steps.
    func testTimerSteps() {
        func next(_ leftS: Int, up: Bool, big: Bool = false) -> Int? {
            var c = control(fan(.manual, speed: 5, lid: true, timerS: leftS))
            c.stepTimer(up: up, big: big)
            return c.takeDraft()?.timer
        }
        XCTAssertEqual(next(2220, up: true), 40); XCTAssertEqual(next(2220, up: false), 35)
        XCTAssertEqual(next(0, up: true), 5); XCTAssertEqual(next(300, up: false), 0)
        XCTAssertEqual(next(2690, up: true), 50)  // reads "45m"
        XCTAssertEqual(next(2220, up: true, big: true), 45); XCTAssertEqual(next(2220, up: false, big: true), 30)
        XCTAssertEqual(next(600, up: false, big: true), 0); XCTAssertEqual(next(235 * 60, up: true, big: true), 240)
        XCTAssertNil(next(240 * 60, up: true)); XCTAssertNil(next(0, up: false))
    }

    /// The watch has one timer button: up a step at a time, then off.
    func testTheWatchsTimerButtonGoesRound() {
        var c = control(fan(.manual, speed: 5, lid: true, timerS: 235 * 60))
        c.cycleTimer(); XCTAssertEqual(c.shown?.timerText, "4h")
        c.cycleTimer(); XCTAssertEqual(c.shown?.timerText, "Off")
        c.cycleTimer(); XCTAssertEqual(c.takeDraft(), .init(timer: 5))
    }

    func testAModeTapDropsWhatWasntSent() {
        var c = control(fan(.manual, speed: 5, lid: true))
        c.stepTimer(up: true)
        c.ask(.init(mode: .off), id: "a")
        XCTAssertNil(c.takeDraft())
    }

    func testAModeAlreadyOnAsksNothing() {
        var c = control(fan(.auto))
        XCTAssertFalse(c.wants(.auto)); XCTAssertTrue(c.wants(.off))
        c.ask(.init(mode: .off), id: "a")
        XCTAssertFalse(c.wants(.off)); XCTAssertTrue(c.wants(.auto))
    }

    // MARK: Snapshots

    func testOlderSnapshotsAndNoFan() {
        var c = control(fan(.off))
        XCTAssertFalse(c.apply(fan(.vent), at: t0 - 1)); XCTAssertEqual(c.mode, .off)
        XCTAssertFalse(c.apply(fan(.vent), at: t0)); XCTAssertEqual(c.mode, .off)
        XCTAssertTrue(c.apply(nil, at: t0 + 1))  // the hub restarted and hasn't heard its board yet
        XCTAssertNil(c.shown)
    }
}
