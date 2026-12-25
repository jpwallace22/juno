import XCTest
@testable import JunoKit

/// The heater's and fan's tiles say what the hub sent, and only "running" is solid.
final class DeviceStateTests: XCTestCase {
    private func heater(_ state: Int, on: Bool, thermo: Bool = true, room: Int = 64) throws -> Velit.Status {
        let j =
            #"{"state":\#(state),"on":\#(on),"thermo":\#(thermo),"set":70,"f":true,"gear":3,"fault":0,"room":\#(room)}"#
        return try JSONDecoder().decode(VanSnapshot.Heater.self, from: Data(j.utf8)).status
    }
    private func fan(
        _ mode: VanSnapshot.Fan.Mode, running: Bool = false, speed: Int = 0, lid: Bool = true, timerS: Int = 0
    ) -> VanSnapshot.Fan {
        .init(
            mode: mode, running: running, speed: speed, lidOpen: lid, airOut: true, set: 72, timerS: timerS,
            timerSteps: nil,
            w: 0, busy: false, resyncing: false, note: nil, age: 0, freshS: 30)
    }

    func testHeaterStates() throws {
        XCTAssertEqual(DeviceState.heater(nil), .unknown)
        XCTAssertEqual(DeviceState.heater(try heater(0, on: false)), .init(look: .off, word: "Off"))
        XCTAssertEqual(
            DeviceState.heater(try heater(1, on: true)),
            .init(look: .running, word: "Heating", line: "to 70°", barOf: 5))
        XCTAssertEqual(
            DeviceState.heater(try heater(1, on: true, thermo: false)),
            .init(look: .running, word: "Heating", line: "Manual", bar: 3, barOf: 5))
        XCTAssertEqual(
            DeviceState.heater(try heater(2, on: false)), .init(look: .waiting, word: "Cooling", note: "Shutting down"))
        XCTAssertEqual(
            DeviceState.heater(try heater(3, on: true)), .init(look: .waiting, word: "Waiting", line: "set 70°"))
        XCTAssertEqual(DeviceState.heater(try heater(5, on: false)), .init(look: .off, word: "Clean complete"))
    }

    /// The hub says it's heating: warmer than the set temperature or not, the phone doesn't argue.
    func testTheRoomTemperatureDecidesNothing() throws {
        XCTAssertEqual(DeviceState.heater(try heater(1, on: true, room: 90)).word, "Heating")
    }

    /// On or off is the hub's `on`, not worked out from the state's number.
    func testOnIsTheHubs() throws {
        XCTAssertTrue(try heater(9, on: true).isOn)
        XCTAssertFalse(try heater(1, on: false).isOn)
    }

    func testHeaterTapsAndProblems() throws {
        let off = try heater(0, on: false)
        XCTAssertEqual(
            DeviceState.heater(off, starting: true), .init(look: .waiting, word: "Starting…", line: "to 70°"))
        XCTAssertEqual(DeviceState.heater(off, starting: false).word, "Stopping…")
        XCTAssertEqual(
            DeviceState.heater(off, problem: "Fault 14: CO exceeded"),
            .init(look: .off, word: "Off", note: "Fault 14: CO exceeded", fault: true))
    }

    func testFanStates() {
        XCTAssertEqual(DeviceState.fan(nil), .unknown)
        XCTAssertEqual(DeviceState.fan(fan(.off, lid: false)), .init(look: .off, word: "Off", note: "Lid closed"))
        XCTAssertEqual(DeviceState.fan(fan(.vent)), .init(look: .off, word: "Vent", note: "Lid open, fan off"))
        XCTAssertEqual(DeviceState.fan(fan(.auto)), .init(look: .waiting, word: "Waiting", line: "Auto 72°"))
        XCTAssertEqual(
            DeviceState.fan(fan(.auto, running: true, speed: 3)),
            .init(look: .running, word: "Running", line: "Auto 72°", note: "Air out", bar: 3))
        XCTAssertEqual(DeviceState.fan(fan(.manual, running: true, speed: 6, timerS: 2700)).note, "45m left")
        XCTAssertEqual(DeviceState.fan(fan(.manual, running: true, speed: 9, lid: false)).note, "Recirc")
        // A failed command doesn't make a running fan look stopped.
        XCTAssertEqual(
            DeviceState.fan(fan(.auto, running: true, speed: 3), problem: "No change"),
            .init(look: .running, word: "Running", note: "No change", bar: 3, fault: true))
    }
}
