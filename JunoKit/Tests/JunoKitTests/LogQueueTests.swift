import XCTest

@testable import JunoKit

final class LogQueueTests: XCTestCase {
    private let at = Date(timeIntervalSince1970: 1_798_200_000)

    func testBodyAndAnswer() throws {
        var q = LogQueue(name: "q1")
        XCTAssertNil(q.body(source: "phone"))
        q.add(.info, "cmd 3fa9c1d2: sent over Bluetooth", at: at)
        q.add(.warn, "hub: connection lost", at: at + 1)
        let body = try XCTUnwrap(
            JSONSerialization.jsonObject(with: XCTUnwrap(q.body(source: "phone"))) as? NSDictionary)
        XCTAssertEqual(
            body,
            [
                "src": "phone", "boot": "q1",
                "lines": [
                    [1, 1_798_200_000, "info", "cmd 3fa9c1d2: sent over Bluetooth"],
                    [2, 1_798_200_001, "warn", "hub: connection lost"],
                ],
            ] as NSDictionary)
        q.add(.error, "while that was on its way", at: at + 2)
        XCTAssertTrue(q.sent(Data(#"{"upTo":2}"#.utf8)))
        XCTAssertEqual(q.lines.map(\.id), [3])
        XCTAssertFalse(q.sent(Data("unauthorized".utf8)))
        XCTAssertFalse(q.sent(Data(#"{"upTo":2}"#.utf8)))  // nothing new taken: don't send again at once
        XCTAssertEqual(q.lines.count, 1)
    }

    func testCarriesOnAfterTheAppWasClosed() throws {
        var q = LogQueue()
        q.add(.warn, "a")
        _ = q.sent(Data(#"{"upTo":1}"#.utf8))
        var later = try JSONDecoder().decode(LogQueue.self, from: JSONEncoder().encode(q))
        later.add(.warn, "b")
        XCTAssertEqual(later.name, q.name)
        XCTAssertEqual(later.lines.map(\.id), [2])  // never a number the server already has
    }

    func testKeepsTheNewestAndSendsInBatches() throws {
        var q = LogQueue()
        for i in 1...(LogQueue.kept + 5) { q.add(.info, "\(i)") }
        XCTAssertEqual(q.lines.count, LogQueue.kept)
        XCTAssertEqual(q.lines.first?.text, "6")
        let body = try JSONSerialization.jsonObject(with: XCTUnwrap(q.body(source: "watch"))) as? [String: Any]
        XCTAssertEqual((body?["lines"] as? [Any])?.count, LogQueue.batch)
    }

    func testSaysHowManyWerePushedOut() throws {
        var q = LogQueue()
        for i in 1...(LogQueue.kept + 5) { q.add(.info, "\(i)") }
        q = try JSONDecoder().decode(LogQueue.self, from: JSONEncoder().encode(q))  // the app closed in between
        XCTAssertTrue(q.sent(Data(#"{"upTo":\#(LogQueue.kept + 5)}"#.utf8)))
        XCTAssertEqual(q.lines.map(\.level), [.warn])
        XCTAssertEqual(q.lines[0].text, "log: 5 older lines are gone: it filled up without internet")
        XCTAssertTrue(q.sent(Data(#"{"upTo":\#(q.lines[0].id)}"#.utf8)))
        XCTAssertTrue(q.lines.isEmpty)  // told once
    }

    func testReadsAQueueSavedBeforeItCountedThem() throws {
        let old = #"{"name":"q1","lines":[{"id":4,"at":1,"level":"info","text":"a"}],"nextID":5}"#
        XCTAssertEqual(try JSONDecoder().decode(LogQueue.self, from: Data(old.utf8)).lines.map(\.id), [4])
    }

    func testHowACommandReads() {
        XCTAssertEqual(Velit.Command.turnOn(thermostat: true).remote.logged, #"heater {"on":true,"thermostat":true}"#)
        XCTAssertEqual(RemoteFanCommand(mode: .manual, speed: 6).logged, #"fan {"mode":"manual","speed":6}"#)
    }

    func testCommandLines() {
        let id = "3FA9C1D2-0E1D-4586-9787-30944A426A07"
        var c = CommandLog()
        let ack = { (id: String, ok: Bool, why: String?) in
            ServerMessage.HeaterAck(id: id, ok: ok, why: why, heater: nil, lastSeen: nil)
        }
        XCTAssertNil(c.answered(ack("another phone's", true, nil)))
        c.sent(id, at: at)
        XCTAssertEqual(c.answered(ack(id, true, nil), at: at + 1.24)?.text, "cmd 3fa9c1d2: answered after 1.2 s: ok")
        XCTAssertNil(c.gaveUp(id))  // it was answered
        c.sent(id, at: at)
        let failed = c.answered(ack(id, false, "heater-not-responding"), at: at + 8)
        XCTAssertEqual(failed?.level, .warn)
        XCTAssertEqual(failed?.text, "cmd 3fa9c1d2: answered after 8.0 s: heater-not-responding")
        c.sent(id, at: at)
        XCTAssertEqual(c.gaveUp(id, at: at + 20), "cmd 3fa9c1d2: no answer in 20 s")
        XCTAssertEqual(CommandLog.shortID("—"), "no-id")
    }
}
