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
        struct Dish: Decodable { var state: String, latencyMs: Double? }
        var heater: Heater?, fan: Fan?, dish: Dish?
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
            } else if let x = c.dish {
                let ms = x.latencyMs.map { #""latencyMs":\#($0),"# } ?? ""
                let j = #"{"state":"\#(x.state)",\#(ms)"dishUptimeS":60,"dropouts":[]}"#
                d = .spaceBeam(
                    try JSONDecoder().decode(Starlink.Summary.self, from: Data(j.utf8)), problem: c.problem)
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
        XCTAssertEqual(DeviceState.spaceBeam(nil), .unknown)
    }

    /// Away from the van the hub's word comes through the dish itself: once that's old, "online" is no longer true.
    func testSpaceBeamIsOfflineOnceTheHubsWordIsOld() throws {
        let j = #"{"state":"online","latencyMs":25,"dishUptimeS":60,"dropouts":[]}"#
        let s = try JSONDecoder().decode(Starlink.Summary.self, from: Data(j.utf8))
        XCTAssertEqual(DeviceState.spaceBeam(s, connected: false), .init(look: .off, word: "Offline"))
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
