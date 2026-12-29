import XCTest
@testable import JunoKit

/// What an app may say of a press of its own, from the hub's list (docs/MESSAGES.md, "Presses"). Times are `Ticks`, ms; the
/// pretend hub's uptime runs 100 s behind.
final class PressesTests: XCTestCase {
    private typealias P = Presses<RemoteHeaterCommand>
    private let id = "3FA9C1D2-0B7E-4A11-9C00-000000000000"
    private let warm = RemoteHeaterCommand(temp: 71)
    private let made: Int64 = 1_000_000

    private func list(_ st: String? = nil, why: String? = nil, at t: Int64, from: Int64 = 0) -> PressReport {
        let item = st.map { PressReport.Item(id: PressReport.short(id), dev: "heater", st: $0, why: why) }
        return .init(up: t - 100_000, at: nil, from: from, list: item.map { [$0] } ?? [])
    }
    private func pressed() -> P {
        var p = P()
        _ = p.apply(list(at: made - 1000), written: made - 1000, now: made - 1000)
        p.ask(warm, id: id, made: made)
        return p
    }
    private func ack(_ ok: Bool, _ why: String? = nil) -> ServerMessage.HeaterAck {
        .init(id: id, ok: ok, why: why, heater: nil, lastSeen: nil)
    }

    /// The hub's own tests write the same.
    func testTheSharedExample() throws {
        struct Example: Decodable { var ids: [String], presses: PressReport }
        let repo = URL(fileURLWithPath: #filePath).deletingLastPathComponent().deletingLastPathComponent()
            .deletingLastPathComponent().deletingLastPathComponent()
        let ex = try JSONDecoder().decode(
            Example.self, from: Data(contentsOf: repo.appendingPathComponent("firmware/test/fixtures/presses.json")))
        XCTAssertEqual(ex.presses[ex.ids[0]]?.st, "working")
        XCTAssertEqual(ex.presses[ex.ids[1]]?.why, "late")
        XCTAssertEqual(ex.presses.at, 1_798_480_000_123)
    }

    func testTheHubTakesItOver() {
        var p = pressed()
        XCTAssertEqual(p.held, [warm])
        XCTAssertEqual(p.apply(list("working", at: made + 300), written: made + 300, now: made + 400), [])
        XCTAssertEqual(p.held, [])  // the hub's own state shows it from here
        XCTAssertEqual(p.apply(list("failed", why: "no change", at: made + 9000), written: made + 9000), ["no change"])
        XCTAssertEqual(
            p,
            {
                var q = P(); _ = q.apply(list(at: 0), written: 0); return q
            }())  // told once
    }

    /// The connection drops before it left, on its way, once the hub has it, and before its answer is back.
    func testTheConnectionCutAtEachStep() {
        // Never arrived. A list from too early doesn't say so; one from later does.
        var p = pressed()
        XCTAssertEqual(p.answer(ack(false, "link-lost")), .open)
        XCTAssertEqual(p.apply(list(at: made + 6000), written: made + 6000, now: made + 6000), [])
        XCTAssertEqual(p.held, [warm])
        XCTAssertEqual(p.apply(list(at: made + 9000), written: made + 9000, now: made + 9000), ["never-arrived"])
        XCTAssertEqual(p.held, [])
        // It arrived, and only the answer was lost.
        for (st, failures) in [("working", []), ("done", []), ("overtaken", []), ("failed", ["x"]), ("refused", ["x"])]
        {
            p = pressed()
            XCTAssertEqual(p.answer(ack(false, "link-lost")), .open)
            let r = list(st, why: failures.first, at: made + 9000)
            XCTAssertEqual(p.apply(r, written: made + 9000, now: made + 9000), failures, st)
            XCTAssertEqual(p.held, [], st)
        }
    }

    /// Never "failed" when it can't be told: the hub restarted since, or when it wrote the list isn't known.
    func testWhatCantBeToldIsntAFailure() {
        var restarted = pressed(), noClock = pressed()
        let after = PressReport(up: 2000, at: nil, from: 0, list: [])
        XCTAssertEqual(restarted.apply(after, written: made + 20_000, now: made + 20_000), [])
        XCTAssertEqual(noClock.apply(list(at: made + 20_000), written: nil, now: made + 20_000), [])
        for var p in [restarted, noClock] {
            XCTAssertEqual(p.held, [warm])
            XCTAssertTrue(p.giveUp(id)); XCTAssertFalse(p.giveUp(id))
            XCTAssertEqual(p.held, [])
            // A later list may still know.
            XCTAssertEqual(
                p.apply(list("failed", why: "x", at: made + 30_000), written: nil, now: made + 30_000), ["x"])
        }
        // Dropped in the end.
        XCTAssertEqual(noClock.apply(list(at: made + 61_000), written: nil, now: made + 61_000), [])
        XCTAssertEqual(noClock.held, [])
    }

    /// Too full to go back that far.
    func testAListThatStartsLater() {
        var p = pressed()
        let r = list(at: made + 20_000, from: made - 100_000 + 5000)
        XCTAssertEqual(p.apply(r, written: made + 20_000, now: made + 20_000), [])
        XCTAssertEqual(p.held, [warm])
    }

    func testAnAnswerThatIsCertain() {
        var p = pressed()
        XCTAssertEqual(p.answer(ack(true)), .open)  // the list tells how it ends
        XCTAssertEqual(p.answer(ack(false, "van-offline")), .failed("van-offline"))
        XCTAssertEqual(p.answer(ack(false, "van-offline")), .notMine)
    }

    /// An older hub sends no list: its answer decides, as it always did.
    func testAnOlderHub() {
        var p = P()
        p.ask(warm, id: id, made: made)
        XCTAssertEqual(p.apply(nil, written: nil), [])
        XCTAssertEqual(p.held, [warm])
        var lost = p, silent = p
        XCTAssertEqual(p.answer(ack(true)), .done); XCTAssertEqual(p.held, [])
        XCTAssertEqual(lost.answer(ack(false, "link-lost")), .failed("link-lost"))
        XCTAssertTrue(silent.giveUp(id)); XCTAssertEqual(silent.held, [])
    }
}
