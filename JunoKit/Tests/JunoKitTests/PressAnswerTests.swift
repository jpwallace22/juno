import XCTest

@testable import JunoKit

final class PressAnswerTests: XCTestCase {
    private let id = "3FA9C1D2-0E1D-4586-9999-000000000000"
    private func report(_ st: String, _ why: String? = nil, id: String? = nil, up: Int64 = 1000) -> PressReport {
        .init(
            up: up, at: nil, from: 0, list: [.init(id: PressReport.short(id ?? self.id), dev: "fan", st: st, why: why)])
    }
    private func ended(_ r: PressReport?, for d: PressWatch.Device = .fan) -> PressAnswer? {
        var w = PressWatch(id: id, for: d, made: 0)
        w.apply(r, written: 100, now: 100)
        return w.answer
    }

    func testWaitsUntilTheHubSaysItEnded() {
        XCTAssertNil(ended(nil))
        XCTAssertNil(ended(report("done", id: "another")))
        var w = PressWatch(id: id, for: .fan, made: 0)
        w.apply(report("working"), written: 100, now: 100)
        XCTAssertNil(w.answer)
        w.apply(report("done"), written: 200, now: 200)
        XCTAssertEqual(w.answer, .init(.done))
        w.apply(report("failed"), written: 300, now: 300)
        XCTAssertEqual(w.answer, .init(.done))  // it has been told
    }

    func testSaysWhyItFailed() {
        XCTAssertEqual(ended(report("failed", "no change")), .init(.failed, "Fan didn't change"))
        XCTAssertEqual(ended(report("failed", "timeout"), for: .heater), .init(.failed, "Heater didn't respond"))
        XCTAssertEqual(ended(report("refused", "bad command")), .init(.failed, "Fan can't do that"))
        XCTAssertEqual(ended(report("overtaken")), .init(.failed, "Something else was asked of it since"))
        XCTAssertEqual(ended(report("refused", "nothing to do")), .init(.failed, "Nothing was asked of it"))
    }

    func testOneThatNeverArrivedFailed() {
        var w = PressWatch(id: id, for: .fan, made: 0)
        let later = report("done", id: "another", up: 20_000)
        w.apply(later, written: 7_000, now: 7_000)
        XCTAssertNil(w.answer)  // it might still
        w.apply(later, written: 9_000, now: 9_000)
        XCTAssertEqual(w.answer, .init(.failed, "Fan didn't respond"))
    }

    func testARefusalIsItsOwn() {
        var w = PressWatch(id: id, for: .heater, made: 0)
        w.refused(.init(id: "another", why: "van-offline"))
        XCTAssertNil(w.answer)
        w.refused(.init(id: id, why: "van-offline"))
        XCTAssertEqual(w.answer, .init(.failed, "Van offline"))
    }

    // The locks and engine.

    private func van(_ state: String, words: String? = nil) -> VanNow {
        .init(now: 1_000_000, until: nil, last: .init(id: id, state: state, words: words))
    }

    func testAVanPressIsSentOnceTheServerHasIt() {
        var c = VanControl()
        let t = Date(timeIntervalSince1970: 1000)
        _ = c.press(.engine, .start, id: id, at: t)
        XCTAssertNil(c.answer(id))
        XCTAssertNil(c.answer("another"))
        c.taken(id)
        XCTAssertEqual(c.answer(id), .init(.sent))
        c.apply(van("failed", words: "Ram is down"), about: id, took: 0, at: t)
        XCTAssertEqual(c.answer(id), .init(.failed, "Ram is down"))
    }

    func testAVanPressThatMayHaveArrived() {
        var c = VanControl()
        let t = Date(timeIntervalSince1970: 1000)
        _ = c.press(.unlock, .unlock, id: id, at: t)
        c.lost(id, at: t)
        XCTAssertEqual(c.answer(id), .init(.noAnswer))
        c.apply(van("pending"), about: id, took: 0, at: t)  // it had
        XCTAssertEqual(c.answer(id), .init(.sent))
        c.apply(van("done"), about: id, took: 0, at: t)
        XCTAssertEqual(c.answer(id), .init(.done))
    }

    func testStopRightAfterStart() {
        var c = VanControl()
        XCTAssertNotNil(c.press(.engine, .start, id: id, at: .now))
        XCTAssertNil(c.press(.engine, .stop, id: "tap", at: .now))  // a finger waits
        XCTAssertNil(c.press(.engine, .start, id: "again", at: .now, over: true))
        XCTAssertNotNil(c.press(.engine, .stop, id: "stop", at: .now, over: true))
        c.taken("stop")
        XCTAssertEqual(c.answer("stop"), .init(.sent))
        XCTAssertNil(c.answer(id))
    }

    func testAVanPressThatNeverLeft() {
        var c = VanControl()
        _ = c.press(.lock, .lock, id: id, at: .now)
        c.failed(id, "No internet", at: .now)
        XCTAssertEqual(c.answer(id), .init(.failed, "No internet"))
    }
}
