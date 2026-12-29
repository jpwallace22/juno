import XCTest
@testable import JunoKit

/// Decodes a whole snapshot as the hub sent it to the server on 2026-12-25 (Fixtures/hub-snap.json; the sensor's id,
/// altitude and tilt are made up), so the Swift side matches what the firmware produces. A new field goes in it too.
final class VanSnapshotTests: XCTestCase {
    private func fixture() throws -> Data {
        try Data(
            contentsOf: XCTUnwrap(
                Bundle.module.url(forResource: "hub-snap", withExtension: "json", subdirectory: "Fixtures")))
    }

    func testRealSnapDecodes() throws {
        guard case let .snap(at, s, _) = ServerMessage.decode(try fixture()) else { return XCTFail("not a snap") }
        XCTAssertEqual(at.timeIntervalSince1970, 1_798_244_944)

        let battery = try XCTUnwrap(s.battery), b = battery.reading
        XCTAssertEqual(b.socPercent, 98)
        XCTAssertEqual(b.volts, 13.276, accuracy: 0.0001)
        XCTAssertEqual(b.capacityAh, 286)
        XCTAssertEqual(b.cellMillivolts, [3319, 3319, 3319, 3319])
        XCTAssertEqual(battery.level, "good")
        XCTAssertEqual(battery.eta?.estimate, .toEmpty(hours: 65.7))
        XCTAssertEqual(VanSnapshot.readingDate(at: at, age: battery.age)?.timeIntervalSince1970, 1_798_244_928)

        let solar = try XCTUnwrap(s.solar).reading
        XCTAssertEqual(solar.pvWatts, 3)
        XCTAssertEqual(solar.chargeStateName, "Bulk")

        let h = try XCTUnwrap(s.heater)
        XCTAssertEqual(h.status.stateName, "Standby")
        XCTAssertFalse(h.status.thermostatMode)
        XCTAssertEqual(h.status.setTemp, 75)
        XCTAssertEqual(h.status.takes, 40...99)
        XCTAssertEqual(h.status.unit, .fahrenheit)
        XCTAssertEqual(h.sensors.roomTemp, 69)

        let p = try XCTUnwrap(s.propane)
        XCTAssertEqual(p.reading.levelMM, 129.57, accuracy: 0.01)
        XCTAssertEqual(p.reading.quality, .high)
        XCTAssertEqual(p.reading.sensorID, "A1B2C3")
        XCTAssertEqual(p.pct, 43)
        XCTAssertEqual(p.lb, 4.5)
        XCTAssertEqual(p.level, "good")

        let f = try XCTUnwrap(s.fridge)
        XCTAssertEqual(f.reading.temperatureF ?? 0, 40.28, accuracy: 0.01)
        XCTAssertEqual(f.state, "warm")
        XCTAssertEqual(f.lo, .init(f: 33.4, agoS: 24780))

        let dish = try XCTUnwrap(s.starlink).summary
        XCTAssertEqual(dish.state, .online)
        XCTAssertEqual(dish.dropouts.first?.cause, "Obstructed")
        XCTAssertNotNil(dish.powerNowW)

        XCTAssertEqual(s.usage?.gb, 37.6)
        XCTAssertEqual(s.usage?.limitGB, 300)
        XCTAssertEqual(s.usage?.to, "Jan 4")
        XCTAssertNil(s.usage?.ended)

        XCTAssertEqual(s.fan?.mode, .off)
        XCTAssertEqual(s.fan?.set, 76)
        XCTAssertEqual(s.air?.co2, 1308)
        XCTAssertEqual(s.air?.word, "Stuffy")

        let fresh = [
            battery.freshS, s.solar?.freshS, h.freshS, p.freshS, f.freshS, s.starlink?.freshS, s.fan?.freshS,
            s.air?.freshS,
        ]
        XCTAssertEqual(fresh, [300, 60, 300, 150, 150, 130, 60, 15])
    }

    func testStateAndAckAndHub() {
        let state =
            #"{"t":"state","snapshot":null,"at":null,"lastSeen":1796595818,"hubOnline":false,"health":{"fw":"0.5.0","heapLowKB":72,"reset":"task watchdog","rssi":{"battery":-70}}}"#
        guard case let .state(snap, _, lastSeen, online, health, _) = ServerMessage.decode(Data(state.utf8)) else {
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
            let d = try c.remote.message(id: "x", made: 7)
            let o = try XCTUnwrap(JSONSerialization.jsonObject(with: d) as? [String: Any])
            XCTAssertEqual(o["made"] as? Int, 7)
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
