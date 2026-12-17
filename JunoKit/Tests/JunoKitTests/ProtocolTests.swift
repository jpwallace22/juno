import XCTest
@testable import JunoKit

/// Test vectors are real captures from the van (2026-11-29) unless noted.
final class ProtocolTests: XCTestCase {
    func hex(_ s: String) -> [UInt8] {
        var out: [UInt8] = []
        var i = s.startIndex
        while i < s.endIndex {
            let j = s.index(i, offsetBy: 2)
            out.append(UInt8(s[i..<j], radix: 16)!)
            i = j
        }
        return out
    }

    let redodoFrame = "000065019355AA007338000002370000C50DC40DB70DC20D0000000000000000000000000000000000000000000000000000000011001100000000000000FF6FFF6F000048000100040000000000000000000000000000000000640068000000120000004915000099"

    func testRedodoRealFrame() throws {
        let f = hex(redodoFrame)
        var asm = Redodo.FrameAssembler()
        XCTAssertNil(asm.append(Array(f[..<20])))          // split delivery
        let frame = try XCTUnwrap(asm.append(Array(f[20...])))
        let r = try XCTUnwrap(Redodo.parse(frame))
        XCTAssertEqual(r.volts, 14.082, accuracy: 0.0001)
        XCTAssertEqual(r.cellMillivolts, [3525, 3524, 3511, 3522])
        XCTAssertEqual(r.socPercent, 100)
        XCTAssertEqual(r.remainingAh, 286.71, accuracy: 0.001)
        XCTAssertEqual(r.capacityAh, 286)
        XCTAssertEqual(r.cellTempC, 17)
        XCTAssertEqual(r.cycles, 18)
        XCTAssertEqual(r.amps, 0)
        XCTAssertEqual(r.cellDeltaMillivolts, 14)
    }

    func testRedodoEstimate() throws {
        var r = try XCTUnwrap(Redodo.parse(hex(redodoFrame)))   // 100%, 286.71 Ah, 286 Ah capacity
        r.amps = 0
        XCTAssertEqual(r.estimate, .full)
        r.amps = -10
        XCTAssertEqual(r.estimate, .toEmpty(hours: 28.6))        // remaining capped at capacity
        r.socPercent = 50; r.remainingAh = 143; r.amps = 14.3
        XCTAssertEqual(r.estimate, .toFull(hours: 10))
        r.amps = 0.1
        XCTAssertEqual(r.estimate, .steady)
    }

    func testRedodoBadChecksumRejected() {
        var f = hex(redodoFrame)
        f[f.count - 1] = 0x00
        var asm = Redodo.FrameAssembler()
        XCTAssertNil(asm.append(f))
    }

    func testVelitQueries() {
        XCTAssertEqual(Velit.statusQuery, hex("550C000000010000002D0A000099"))
        XCTAssertEqual(Velit.sensorQuery, hex("550C000000010000002D0B00009A"))
    }

    /// The Bluetooth backup: problems from the hub, named as the push names them; hello with the install.
    func testProblemsOverBluetooth() {
        let json = #"{"t":"problems","boot":"b1","changes":[{"id":3,"episode":2,"type":"started","key":"fridge-warm","title":"Fridge","tap":"fridge","level":"normal","text":"Fridge warm: 42.1 °F for 30 min","at":0,"late":"2:49 PM"}]}"#
        guard case .problems(let boot, let c) = ServerMessage.decode(Data(json.utf8)) else { return XCTFail("not problems") }
        XCTAssertEqual(c.first?.identifier(boot: boot), "fridge-warm.b1.2")
        XCTAssertEqual(c.first?.late, "2:49 PM")
        let hello = try? JSONSerialization.jsonObject(with: HubMessage.hello(token: "t", client: "phone", app: "1", install: "abc")) as? [String: Any]
        XCTAssertEqual(hello?["install"] as? String, "abc")
    }

    /// The notification catalogue and the switches in the hub's settings.
    func testProblemKindsAndNotifySettings() {
        let json = #"{"t":"problemKinds","kinds":[{"key":"battery-low","title":"Battery","level":"timeSensitive","tap":"battery","group":"battery","groupTitle":"Battery","name":"Low"}]}"#
        guard case .problemKinds(let k) = ServerMessage.decode(Data(json.utf8)) else { return XCTFail("not kinds") }
        XCTAssertEqual(k.first?.name, "Low")
        XCTAssertEqual(k.first?.groupTitle, "Battery")
        let settings = #"{"t":"settings","v":4,"notify":{"propane-low":false},"tz":"x"}"#
        guard case .settings(let s) = ServerMessage.decode(Data(settings.utf8)) else { return XCTFail("not settings") }
        XCTAssertEqual(s.notify?["propane-low"], false)
        XCTAssertNil(s.notify?["battery-low"])
    }

    /// The hub's day series: nulls stay gaps; lows and highs as sent.
    func testDayMessage() {
        let json = #"{"t":"day","bucketMin":30,"battery":{"p":[null,98,99],"lo":97,"hi":99},"fridge":{"p":[36.9,37.2],"lo":35.1,"hi":39.2}}"#
        guard case .day(let d) = ServerMessage.decode(Data(json.utf8)) else { return XCTFail("not a day") }
        XCTAssertEqual(d.bucketMin, 30)
        XCTAssertEqual(d.battery?.p, [nil, 98, 99])
        XCTAssertEqual(d.battery?.lo, 97)
        XCTAssertTrue(d.battery?.drawable ?? false)
        XCTAssertEqual(d.fridge?.hi, 39.2)
        XCTAssertNil(d.solar)
        XCTAssertFalse(HubDay.Series(p: [nil, 5]).drawable)
    }

    /// Altitude is signed: below sea level comes as e.g. 0xFFCF (-49); 0xFFFF is "no reading".
    func testVelitAltitudeIsSigned() {
        func payload(_ hi: UInt8, _ lo: UInt8) -> [UInt8] {
            var p = [UInt8](repeating: 0xFF, count: 13)
            p[0] = 0; p[1] = 0x00; p[2] = 0x84
            p[11] = hi; p[12] = lo
            return p
        }
        XCTAssertEqual(Velit.parseSensors(payload(0xFF, 0xCF), unit: .fahrenheit)?.altitude, -49)
        XCTAssertEqual(Velit.parseSensors(payload(0x00, 0xF6), unit: .fahrenheit)?.altitude, 246)
        XCTAssertNil(Velit.parseSensors(payload(0xFF, 0xFF), unit: .fahrenheit)?.altitude)
    }

    func testVelitCommands() {
        XCTAssertEqual(Velit.Command.turnOff.frame, hex("550C000000010000002D02000091"))
        XCTAssertEqual(Velit.Command.turnOn(thermostat: true).frame, hex("550C000000010000002D01020092"))
        XCTAssertEqual(Velit.Command.turnOn(thermostat: false).frame, hex("550C000000010000002D01010091"))
        XCTAssertEqual(Velit.Command.setTemp(70, .fahrenheit).frame, hex("550C000000010000002D084600DD"))
        // No limits: sent as chosen; the heater decides what it accepts.
        XCTAssertEqual(Velit.Command.setTemp(150, .fahrenheit).frame.dropLast(2).last, 150)
        XCTAssertEqual(Velit.Command.setTemp(1, .celsius).frame.dropLast(2).last, 1)
        XCTAssertEqual(Velit.Command.setGear(9).frame.dropLast(2).last, 9)
        XCTAssertEqual(Velit.Command.setTemp(150, .fahrenheit).remote.temp, 150)
        XCTAssertEqual(Velit.Command.setGear(9).remote.gear, 9)
        XCTAssertEqual(Velit.Command.setMode(thermostat: false).frame, hex("550C000000010000002D00010090"))
    }

    func testVelitRealStatusAndSensors() throws {
        let st = try XCTUnwrap(Velit.unwrap(hex("AA14000000010000002D53460A000201440050000226")))
        XCTAssertEqual(st.function, 0x0A)
        let status = try XCTUnwrap(Velit.parseStatus(st.payload))
        XCTAssertEqual(status.setTemp, 68)
        XCTAssertEqual(status.unit, .fahrenheit)
        XCTAssertTrue(status.thermostatMode)
        XCTAssertEqual(status.stateName, "Standby")
        XCTAssertNil(status.faultName)

        let se = try XCTUnwrap(Velit.unwrap(hex("AA1A000000010000002D53460B00008000000092006D006300F6046E")))
        let sensors = try XCTUnwrap(Velit.parseSensors(se.payload, unit: status.unit))
        XCTAssertEqual(sensors.roomTemp, 86)                // user-confirmed accurate
        XCTAssertEqual(sensors.supplyVolts ?? 0, 12.8, accuracy: 0.001)
        XCTAssertEqual(sensors.altitude, 246)               // user-confirmed accurate
    }

    func testVictronSyntheticRoundTrip() throws {
        // Synthetic: encrypt a known solar record with a test key, then decode.
        let key: [UInt8] = [0x7B] + (1...15).map { UInt8($0) }
        let plain: [UInt8] = [4, 0, 0x8C, 0x05, 25, 0, 50, 0, 37, 0, 0xFF, 0x01]
        let ct = try XCTUnwrap(Victron.aesCTR(plain, key: key, iv: 0xBEEF))
        let payload: [UInt8] = [0x10, 0x02, 0x56, 0xA0, 0x01, 0xEF, 0xBE, key[0]] + ct
        let (model, r) = try Victron.decode(payload: payload, key: key)
        XCTAssertEqual(model, 0xA056)
        XCTAssertEqual(r.chargeStateName, "Absorption")
        XCTAssertEqual(r.batteryVolts ?? 0, 14.20, accuracy: 0.001)
        XCTAssertEqual(r.batteryAmps ?? 0, 2.5, accuracy: 0.001)
        XCTAssertEqual(r.yieldTodayWh, 500)
        XCTAssertEqual(r.pvWatts, 37)
        XCTAssertNil(r.loadAmps)

        var wrongKey = key; wrongKey[0] = 0
        XCTAssertThrowsError(try Victron.decode(payload: payload, key: wrongKey))
    }

    func testVictronIgnoresOtherCompanies() throws {
        XCTAssertNil(try Victron.decode(manufacturerData: Data([0x4C, 0x00, 0x10]), key: [UInt8](repeating: 0, count: 16)))
    }

    // BTHome: built from the Shelly BLU H&T ZB docs (no capture from the van yet).

    func testBTHomeShellyBeacon() throws {
        // v2, trigger-based; battery 100 %, humidity 55 %, temperature 3.5 °C
        let r = try BTHome.decode(hex("4401642E374523 00".replacingOccurrences(of: " ", with: "")))
        XCTAssertEqual(r.batteryPercent, 100)
        XCTAssertEqual(r.humidityPercent, 55)
        XCTAssertEqual(try XCTUnwrap(r.temperatureC), 3.5, accuracy: 0.001)
        XCTAssertEqual(try XCTUnwrap(r.temperatureF), 38.3, accuracy: 0.001)
        XCTAssertFalse(r.buttonPressed)
    }

    func testBTHomeNegativeTempButtonAndSkippedObjects() throws {
        // packet id 7, battery 90, button press, temperature -1.0 °C, then device type + firmware (skipped)
        let r = try BTHome.decode(hex("440007015A3A0145F6FFF01100F101020304"))
        XCTAssertEqual(r.packetID, 7)
        XCTAssertEqual(r.batteryPercent, 90)
        XCTAssertTrue(r.buttonPressed)
        XCTAssertEqual(try XCTUnwrap(r.temperatureC), -1.0, accuracy: 0.001)
    }

    func testBTHomeEncryptedAndWrongVersion() {
        XCTAssertThrowsError(try BTHome.decode([0x45, 0x01, 0x64])) { XCTAssertEqual($0 as? BTHome.DecodeError, .encrypted) }
        XCTAssertThrowsError(try BTHome.decode([0x02, 0x01, 0x64])) { XCTAssertEqual($0 as? BTHome.DecodeError, .unsupportedVersion) }
    }

    // Mopeka: built from ESPHome's mopeka_pro_check decoder (no capture from the van yet).

    func testMopekaProCheck() throws {
        // Pro Check, 3.0 V, 20 °C with SYNC held, raw level 400 at high quality, MAC tail, accelerometer
        let m = Data(hex("5900" + "03" + "60" + "BC" + "90" + "C1" + "AABBCC" + "0102"))
        let r = try XCTUnwrap(Mopeka.decode(manufacturerData: m))
        XCTAssertEqual(r.batteryVolts, 3.0, accuracy: 0.001)
        XCTAssertEqual(r.batteryPercent, 100)
        XCTAssertEqual(r.temperatureC, 20)
        XCTAssertTrue(r.syncPressed)
        XCTAssertEqual(r.quality, .high)
        XCTAssertEqual(r.levelMM, 400 * (0.573045 - 0.002822 * 60 - 0.00000535 * 3600), accuracy: 0.001)

        let tank = Mopeka.Tank(emptyMM: 38, fullMM: 250, capacityLb: 10.5)
        XCTAssertEqual(tank.fraction(144), 0.5, accuracy: 0.001)
        XCTAssertEqual(tank.fraction(10), 0)
        XCTAssertEqual(tank.fraction(300), 1)
    }

    func testMopekaRealUniversalPoorReading() throws {
        // Captured from the van's Pro Check Universal, 2026-12-03: low quality, impossible level.
        let r = try XCTUnwrap(Mopeka.decode(payload: hex("0c62412d44b620e3a31e")))
        XCTAssertEqual(r.sensorType, 0x0C)
        XCTAssertEqual(r.sensorID, "B620E3")
        XCTAssertEqual(r.temperatureC, 25)
        XCTAssertFalse(r.syncPressed)
        XCTAssertEqual(r.quality, .low)
        XCTAssertFalse(r.levelTrusted)
        XCTAssertEqual(r.levelMM, 392, accuracy: 1)
        XCTAssertEqual(r.tiltX, -93.0 / 1024, accuracy: 0.0001)
        XCTAssertEqual(r.tiltY, 30.0 / 1024, accuracy: 0.0001)
    }

    func testMopekaRealUniversalGoodReading() throws {
        // Same sensor after SYNC (hyper mode), 2026-12-03: 3 stars, raw 352, 24 °C
        // (rebuilt from the decoded capture).
        let r = try XCTUnwrap(Mopeka.decode(payload: hex("0c624060c1b620e3feba")))
        XCTAssertEqual(r.quality, .high)
        XCTAssertTrue(r.levelTrusted)
        XCTAssertEqual(r.levelMM, 130, accuracy: 1)
    }

    func testMopekaRejectsOthers() {
        XCTAssertNil(Mopeka.decode(manufacturerData: Data(hex("E102" + "03603C90C1AABBCC0102"))))   // Victron ID
        XCTAssertNil(Mopeka.decode(manufacturerData: Data(hex("5900" + "05603C90C1AABBCC0102"))))   // water sensor
        XCTAssertNil(Mopeka.decode(manufacturerData: Data(hex("5900" + "03603C"))))                 // too short
    }

    // Starlink: real gRPC-Web responses from the van's Mini (2026-12-03), cross-checked against
    // grpcurl output captured a moment later (uptime 7965 s, 0.15 % time obstructed, map valid).

    func fixture(_ name: String) throws -> Data {
        try Data(contentsOf: XCTUnwrap(Bundle.module.url(forResource: name, withExtension: "bin", subdirectory: "Fixtures")))
    }

    func testStarlinkStatus() throws {
        let s = try Starlink.decodeStatus(fixture("starlink-status"))
        XCTAssertEqual(s.uptimeS, 7965, accuracy: 3)
        XCTAssertEqual(try XCTUnwrap(s.timeObstructed), 0.0015058, accuracy: 0.0001)
        XCTAssertTrue(s.obstructionMapValid)
        XCTAssertTrue(s.snrAboveNoiseFloor)
        XCTAssertEqual(s.disablementCode, 1)   // OKAY
        XCTAssertEqual(s.alerts, [])
        XCTAssertEqual(try XCTUnwrap(s.latencyMs), 50, accuracy: 45)
    }

    func testStarlinkHistory() throws {
        let h = try Starlink.decodeHistory(fixture("starlink-history"))
        XCTAssertEqual(h.powerW.count, 900)
        XCTAssertEqual(h.latencyMs.count, 900)
        XCTAssertTrue(h.powerW.allSatisfy { (5...60).contains($0) })
        XCTAssertEqual(h.outages.count, 25)
        XCTAssertEqual(Set(h.outages.map(\.cause)), [1, 6, 8])   // booting, obstructed, no pings

        let sum = Starlink.summary(status: try Starlink.decodeStatus(fixture("starlink-status")), history: h)
        XCTAssertEqual(sum.state, .online)
        XCTAssertEqual(try XCTUnwrap(sum.upFraction), 0.99, accuracy: 0.01)
        XCTAssertFalse(sum.dropouts.contains { $0.cause == "Starting up" })
        XCTAssertNotNil(sum.powerNowW)
    }

    func testStarlinkRingBufferOrder() {
        // 4-slot ring, 6 samples written: slots hold [5, 6, 3, 4] → oldest first is 3, 4, 5, 6
        XCTAssertEqual(Starlink.ordered([5, 6, 3, 4], current: 6), [3, 4, 5, 6])
        XCTAssertEqual(Starlink.ordered([1, 2, 0, 0], current: 2), [1, 2])
    }
}
