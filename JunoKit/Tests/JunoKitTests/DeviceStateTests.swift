import XCTest

@testable import JunoKit

/// The heater's and fan's words and looks, against the cases the hub's tests read too
/// (firmware/test/fixtures/device_states.json).
final class DeviceStateTests: XCTestCase {
    private struct Examples: Decodable { var cases: [Case] }
    private struct Case: Decodable {
        struct Heater: Decodable { var state: Int, on: Bool, thermo: Bool, set: Int, gear: Int }
        struct Fan: Decodable {
            var mode: VanSnapshot.Fan.Mode, running: Bool, speed: Int, lidOpen: Bool, airOut: Bool, set: Int
            var timerS: Int, w: Double
        }
        var name: String
        var heater: Heater?, fan: Fan?
        var starting: Bool?, problem: String?
        var look: String, word: String, line: String, note: String, phoneNote: String?
        var bar: Int, barOf: Int, fault: Bool
    }

    private func heater(_ h: Case.Heater, room: Int = 64) throws -> Velit.Status {
        let j =
            #"{"state":\#(h.state),"on":\#(h.on),"thermo":\#(h.thermo),"set":\#(h.set),"f":true,"gear":\#(h.gear),"#
            + #""fault":0,"room":\#(room)}"#
        return try JSONDecoder().decode(VanSnapshot.Heater.self, from: Data(j.utf8)).status
    }

    func testEveryState() throws {
        let repo = URL(fileURLWithPath: #filePath).deletingLastPathComponent().deletingLastPathComponent()
            .deletingLastPathComponent().deletingLastPathComponent()
        let data = try Data(contentsOf: repo.appendingPathComponent("firmware/test/fixtures/device_states.json"))
        let cases = try JSONDecoder().decode(Examples.self, from: data).cases
        XCTAssertFalse(cases.isEmpty)
        for c in cases {
            let d: DeviceState
            if let h = c.heater {
                d = .heater(try heater(h), starting: c.starting, problem: c.problem)
            } else {
                let f = try XCTUnwrap(c.fan, c.name)
                d = .fan(
                    .init(
                        mode: f.mode, running: f.running, speed: f.speed, lidOpen: f.lidOpen, airOut: f.airOut,
                        set: f.set, timerS: f.timerS, timerSteps: nil, w: f.w, busy: false, resyncing: false, note: nil,
                        age: 0, freshS: 30), problem: c.problem)
            }
            XCTAssertEqual("\(d.look)", c.look, c.name)
            XCTAssertEqual(d.word, c.word, c.name)
            XCTAssertEqual(d.line ?? "", c.line, c.name)
            XCTAssertEqual(d.note ?? "", c.phoneNote ?? c.note, c.name)
            XCTAssertEqual(d.bar ?? 0, c.bar, c.name)
            XCTAssertEqual(d.barOf, c.barOf, c.name)
            XCTAssertEqual(d.fault, c.fault, c.name)
        }
    }

    func testNeverHeard() {
        XCTAssertEqual(DeviceState.heater(nil), .unknown)
        XCTAssertEqual(DeviceState.fan(nil), .unknown)
    }

    /// The hub says it's heating: warmer than the set temperature or not, the phone doesn't argue.
    func testTheRoomTemperatureDecidesNothing() throws {
        let s = try heater(.init(state: 1, on: true, thermo: true, set: 70, gear: 3), room: 90)
        XCTAssertEqual(DeviceState.heater(s).word, "Heating")
    }

    /// On or off is the hub's `on`, not worked out from the state's number.
    func testOnIsTheHubs() throws {
        XCTAssertTrue(try heater(.init(state: 9, on: true, thermo: true, set: 70, gear: 3)).isOn)
        XCTAssertFalse(try heater(.init(state: 1, on: false, thermo: true, set: 70, gear: 3)).isOn)
    }
}
