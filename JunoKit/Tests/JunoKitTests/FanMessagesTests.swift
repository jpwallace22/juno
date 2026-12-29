import XCTest
@testable import JunoKit

/// The roof fan's messages, against the same examples the hub's and server's tests read
/// (firmware/test/fixtures/fan.json).
final class FanMessagesTests: XCTestCase {
    private func examples() throws -> [String: Any] {
        let repo = URL(fileURLWithPath: #filePath).deletingLastPathComponent().deletingLastPathComponent()
            .deletingLastPathComponent().deletingLastPathComponent()
        let data = try Data(contentsOf: repo.appendingPathComponent("firmware/test/fixtures/fan.json"))
        return try XCTUnwrap(JSONSerialization.jsonObject(with: data) as? [String: Any])
    }
    private func json(_ o: Any) throws -> Data { try JSONSerialization.data(withJSONObject: o) }

    func testSnapshot() throws {
        var card = try XCTUnwrap(examples()["snapshot"] as? [String: Any])
        card["age"] = 2; card["freshS"] = 60
        let s = try JSONDecoder().decode(VanSnapshot.self, from: json(["fan": card]))
        let fan = try XCTUnwrap(s.fan)
        XCTAssertEqual(fan.mode, .manual)
        XCTAssertTrue(fan.running && fan.lidOpen && fan.busy)
        XCTAssertFalse(fan.airOut || fan.resyncing)
        XCTAssertEqual(fan.speed, 6)
        XCTAssertEqual(fan.set, 72)
        XCTAssertEqual(fan.timerS, 2220)
        XCTAssertEqual(fan.timerSteps, Array(stride(from: 5, through: 240, by: 5)))
        XCTAssertEqual(fan.w, 31.2)
        XCTAssertEqual(fan.note, "no change")
        XCTAssertEqual(fan.freshS, 60)
    }

    /// A hub without a fan, or a mode this version doesn't know, costs nothing else.
    func testMissingOrNewerFanLeavesTheRest() throws {
        let air: [String: Any] = ["co2": 640]
        XCTAssertNil(try JSONDecoder().decode(VanSnapshot.self, from: json(["air": air])).fan)
        var card = try XCTUnwrap(examples()["snapshot"] as? [String: Any])
        card["mode"] = "breeze"
        let s = try JSONDecoder().decode(VanSnapshot.self, from: json(["air": air, "fan": card]))
        XCTAssertEqual(s.air?.co2, 640)
        XCTAssertEqual(s.fan?.mode, .unknown)
    }

    func testCommands() throws {
        let want = try XCTUnwrap(examples()["commands"] as? [String: Any])
        let made: [String: RemoteFanCommand] = [
            "speed": .init(mode: .manual, speed: 6),
            "auto": .init(mode: .auto, airOut: true, set: 72),
            "lid": .init(lidOpen: false),
            "timer": .init(timer: 45),
            "resync": .init(resync: true),
        ]
        XCTAssertEqual(Set(want.keys), Set(made.keys))
        for (name, command) in made {
            let sent = try JSONSerialization.jsonObject(with: command.message(id: name, made: 7)) as? NSDictionary
            XCTAssertEqual(sent, ["t": "cmd", "id": name, "made": 7, "fan": want[name]!] as NSDictionary, name)
        }
    }

    func testAcks() throws {
        let e = try examples()
        guard
            case .ack(let ok) = ServerMessage.decode(
                try json(["t": "ack", "id": "f1", "ok": true, "fan": e["snapshot"]!]))
        else { return XCTFail("not an ack") }
        XCTAssertEqual(ok.fan?.speed, 6)
        XCTAssertNil(ok.heater)
        guard case .ack(let no) = ServerMessage.decode(try json(e["failed"]!)) else { return XCTFail("not an ack") }
        XCTAssertFalse(no.ok)
        XCTAssertEqual(no.why, "fan-not-responding")
    }

    func testDayGraph() {
        guard
            case .day(let d) = ServerMessage.decode(
                Data(#"{"t":"day","bucketMin":30,"fan":{"p":[null,0,1.7],"lo":0,"hi":5}}"#.utf8))
        else { return XCTFail("not a day") }
        XCTAssertEqual(d.fan?.p, [nil, 0, 1.7])
        XCTAssertEqual(d.fan?.hi, 5)
    }
}
