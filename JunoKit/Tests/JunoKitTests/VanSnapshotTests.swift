import XCTest
@testable import JunoKit

/// Decodes a real live message the hub sent through the Juno server on 2026-12-06
/// (Fixtures/hub-snap.json), so the Swift side matches what the firmware actually produces.
final class VanSnapshotTests: XCTestCase {
    private func fixture() throws -> Data {
        try Data(
            contentsOf: XCTUnwrap(
                Bundle.module.url(forResource: "hub-snap", withExtension: "json", subdirectory: "Fixtures")))
    }

    func testRealSnapDecodes() throws {
        guard case let .snap(at, s, health) = ServerMessage.decode(try fixture()) else { return XCTFail("not a snap") }
        XCTAssertEqual(at.timeIntervalSince1970, 1_796_596_375)

        let b = try XCTUnwrap(s.battery).reading
        XCTAssertEqual(b.socPercent, 99)
        XCTAssertEqual(b.volts, 13.504, accuracy: 0.0001)
        XCTAssertEqual(b.capacityAh, 286)
        XCTAssertEqual(b.cellMillivolts, [3377, 3376, 3375, 3376])
        XCTAssertEqual(b.cellDeltaMillivolts, 2)
        XCTAssertEqual(VanSnapshot.readingDate(at: at, age: s.battery?.age)?.timeIntervalSince1970, 1_796_596_372)

        let solar = try XCTUnwrap(s.solar).reading
        XCTAssertEqual(solar.pvWatts, 80)
        XCTAssertEqual(solar.chargeStateName, "Float")

        let h = try XCTUnwrap(s.heater)
        XCTAssertEqual(h.status.stateName, "Standby")
        XCTAssertTrue(h.status.thermostatMode)
        XCTAssertEqual(h.status.setTemp, 67)
        XCTAssertEqual(h.status.unit, .fahrenheit)
        XCTAssertEqual(h.sensors.roomTemp, 79)

        let p = try XCTUnwrap(s.propane)
        XCTAssertEqual(p.reading.levelMM, 130.34, accuracy: 0.01)
        XCTAssertEqual(p.reading.quality, .high)
        XCTAssertEqual(p.reading.sensorID, "B620E3")

        XCTAssertEqual(try XCTUnwrap(s.fridge).reading.temperatureF ?? 0, 38.12, accuracy: 0.01)

        let dish = try XCTUnwrap(s.starlink).summary
        XCTAssertEqual(dish.state, .online)
        XCTAssertEqual(dish.dropouts.first?.cause, "Network")
        XCTAssertNotNil(dish.powerNowW)

        _ = health  // this capture predates the server passing health through; see testStateAndAckAndHub
    }

    func testStateAndAckAndHub() {
        let state =
            #"{"t":"state","snapshot":null,"at":null,"lastSeen":1796595818,"hubOnline":false,"health":{"fw":"0.5.0","heapLowKB":72,"reset":"task watchdog","rssi":{"battery":-70}}}"#
        guard case let .state(snap, _, lastSeen, online, health) = ServerMessage.decode(Data(state.utf8)) else {
            return XCTFail("not state")
        }
        XCTAssertNil(snap)
        XCTAssertFalse(online)
        XCTAssertEqual(lastSeen?.timeIntervalSince1970, 1_796_595_818)
        XCTAssertEqual(health?.rssi?["battery"], -70)
        XCTAssertTrue(health?.restartWasAProblem ?? false)

        let ack =
            #"{"t":"ack","id":"c42","ok":true,"heater":{"state":0,"on":false,"thermo":true,"set":67,"gear":1,"fault":0}}"#
        XCTAssertEqual(
            ServerMessage.decode(Data(ack.utf8)),
            .ack(
                .init(
                    id: "c42", ok: true, why: nil,
                    heater: .init(state: 0, on: false, thermo: true, set: 67, gear: 1, fault: 0),
                    lastSeen: nil)))
        let offline = #"{"t":"ack","id":"c1","ok":false,"why":"van-offline","lastSeen":1796595818}"#
        guard case let .ack(a) = ServerMessage.decode(Data(offline.utf8)) else { return XCTFail("not ack") }
        XCTAssertEqual(a.why, "van-offline")

        XCTAssertEqual(
            ServerMessage.decode(Data(#"{"t":"hub","online":false,"lastSeen":5}"#.utf8)),
            .hub(online: false, lastSeen: Date(timeIntervalSince1970: 5)))
        XCTAssertEqual(ServerMessage.decode(Data("not json".utf8)), .other)
    }

    /// Commands go out in exactly the shape the hub's firmware reads (main.cpp remoteHeater).
    func testHeaterCommandsMatchTheHub() throws {
        func json(_ c: Velit.Command) throws -> [String: Any] {
            let d = try c.remote.message(id: "x")
            let o = try XCTUnwrap(JSONSerialization.jsonObject(with: d) as? [String: Any])
            XCTAssertEqual(o["t"] as? String, "cmd")
            return try XCTUnwrap(o["heater"] as? [String: Any])
        }
        XCTAssertEqual(try json(.turnOn(thermostat: true)) as NSDictionary, ["on": true, "thermostat": true])
        XCTAssertEqual(try json(.turnOff) as NSDictionary, ["on": false])
        XCTAssertEqual(try json(.setMode(thermostat: false)) as NSDictionary, ["thermostat": false])
        XCTAssertEqual(try json(.setTemp(68, .fahrenheit)) as NSDictionary, ["temp": 68])
        XCTAssertEqual(try json(.setGear(3)) as NSDictionary, ["gear": 3])
    }
}
