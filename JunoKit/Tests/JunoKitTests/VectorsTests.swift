import XCTest
@testable import JunoKit

/// Checks JunoKit against Fixtures/vectors.json, the same file the hub firmware's native tests use,
/// so the Swift and C++ decoders can't drift apart.
final class VectorsTests: XCTestCase {
    private var v: [String: Any] = [:]

    override func setUpWithError() throws {
        let url = try XCTUnwrap(Bundle.module.url(forResource: "vectors", withExtension: "json", subdirectory: "Fixtures"))
        v = try XCTUnwrap(JSONSerialization.jsonObject(with: Data(contentsOf: url)) as? [String: Any])
    }

    private func list(_ key: String) -> [[String: Any]] { v[key] as? [[String: Any]] ?? [] }

    private func hex(_ s: String) -> [UInt8] {
        var out: [UInt8] = []
        var i = s.startIndex
        while i < s.endIndex {
            let j = s.index(i, offsetBy: 2)
            out.append(UInt8(s[i..<j], radix: 16)!)
            i = j
        }
        return out
    }

    private func dbl(_ x: Any?) -> Double { (x as? NSNumber)?.doubleValue ?? .nan }
    private func int(_ x: Any?) -> Int { (x as? NSNumber)?.intValue ?? Int.min }

    func testRedodo() throws {
        for c in list("redodo") {
            let r = try XCTUnwrap(Redodo.parse(hex(c["frame"] as! String)))
            XCTAssertEqual(r.volts, dbl(c["volts"]), accuracy: 0.0001)
            XCTAssertEqual(r.amps, dbl(c["amps"]), accuracy: 0.0001)
            XCTAssertEqual(r.socPercent, int(c["soc"]))
            XCTAssertEqual(r.remainingAh, dbl(c["remainingAh"]), accuracy: 0.001)
            XCTAssertEqual(r.capacityAh, int(c["capacityAh"]))
            XCTAssertEqual(r.cellMillivolts, c["cells"] as? [Int])
            XCTAssertEqual(r.cellTempC, int(c["cellTempC"]))
            XCTAssertEqual(r.cycles, int(c["cycles"]))
        }
    }

    func testVelitFrames() throws {
        for c in list("velitFrames") {
            let fn = try XCTUnwrap(Velit.Function(rawValue: UInt8(int(c["fn"]))))
            XCTAssertEqual(Velit.frame(fn, hex(c["data"] as! String)), hex(c["hex"] as! String), c["name"] as! String)
        }
    }

    func testVelitReplies() throws {
        for c in list("velitStatus") {
            let u = try XCTUnwrap(Velit.unwrap(hex(c["hex"] as! String)))
            XCTAssertEqual(Int(u.function), int(c["function"]))
            let s = try XCTUnwrap(Velit.parseStatus(u.payload))
            XCTAssertEqual(s.fault, int(c["fault"]))
            XCTAssertEqual(s.thermostatMode, c["thermostat"] as? Bool)
            XCTAssertEqual(s.gear, int(c["gear"]))
            XCTAssertEqual(s.setTemp, int(c["setTemp"]))
            XCTAssertEqual(s.unit == .fahrenheit, c["fahrenheit"] as? Bool)
            XCTAssertEqual(s.machineState, int(c["state"]))
        }
        for c in list("velitSensors") {
            let u = try XCTUnwrap(Velit.unwrap(hex(c["hex"] as! String)))
            XCTAssertEqual(Int(u.function), int(c["function"]))
            let unit: Velit.Unit = (c["fahrenheit"] as? Bool) == true ? .fahrenheit : .celsius
            let s = try XCTUnwrap(Velit.parseSensors(u.payload, unit: unit))
            XCTAssertEqual(s.roomTemp, int(c["roomTemp"]))
            XCTAssertEqual(s.supplyVolts ?? .nan, dbl(c["supplyVolts"]), accuracy: 0.001)
            XCTAssertEqual(s.altitude, int(c["altitude"]))
        }
    }

    func testVictron() throws {
        for c in list("victron") {
            let key = hex(c["key"] as! String)
            let iv = UInt16(int(c["iv"]))
            let ct = try XCTUnwrap(Victron.aesCTR(hex(c["plain"] as! String), key: key, iv: iv))
            let payload: [UInt8] = [0x10, 0x02, 0x56, 0xA0, 0x01, UInt8(iv & 0xFF), UInt8(iv >> 8), key[0]] + ct
            let (model, r) = try Victron.decode(payload: payload, key: key)
            XCTAssertEqual(Int(model), int(c["model"]))
            XCTAssertEqual(r.chargeState, int(c["chargeState"]))
            XCTAssertEqual(r.batteryVolts ?? .nan, dbl(c["volts"]), accuracy: 0.001)
            XCTAssertEqual(r.batteryAmps ?? .nan, dbl(c["amps"]), accuracy: 0.001)
            XCTAssertEqual(r.yieldTodayWh, int(c["yieldWh"]))
            XCTAssertEqual(r.pvWatts, int(c["pvW"]))
            XCTAssertNil(r.loadAmps)
        }
    }

    func testBTHome() throws {
        for c in list("bthome") {
            let r = try BTHome.decode(hex(c["hex"] as! String))
            if c["battery"] != nil { XCTAssertEqual(r.batteryPercent, int(c["battery"])) }
            if c["humidity"] != nil { XCTAssertEqual(r.humidityPercent ?? .nan, dbl(c["humidity"]), accuracy: 0.001) }
            if c["packetID"] != nil { XCTAssertEqual(r.packetID, int(c["packetID"])) }
            XCTAssertEqual(r.temperatureC ?? .nan, dbl(c["tempC"]), accuracy: 0.001)
            XCTAssertEqual(r.buttonPressed, c["button"] as? Bool)
        }
        for c in list("bthomeErrors") {
            XCTAssertThrowsError(try BTHome.decode(hex(c["hex"] as! String))) { e in
                XCTAssertEqual("\(e as! BTHome.DecodeError)", c["error"] as? String)
            }
        }
    }

    func testMopeka() throws {
        for c in list("mopeka") {
            let r = try XCTUnwrap(Mopeka.decode(payload: hex(c["payload"] as! String)))
            XCTAssertEqual(Int(r.sensorType), int(c["sensorType"]))
            XCTAssertEqual(r.quality.rawValue, int(c["quality"]))
            XCTAssertEqual(r.levelMM, dbl(c["levelMM"]), accuracy: dbl(c["levelTol"]))
            XCTAssertEqual(r.sensorID, c["sensorID"] as? String)
            if c["batteryVolts"] != nil { XCTAssertEqual(r.batteryVolts, dbl(c["batteryVolts"]), accuracy: 0.001) }
            if c["temperatureC"] != nil { XCTAssertEqual(r.temperatureC, int(c["temperatureC"])) }
            if c["sync"] != nil { XCTAssertEqual(r.syncPressed, c["sync"] as? Bool) }
            if c["tiltX"] != nil { XCTAssertEqual(r.tiltX, dbl(c["tiltX"]) / 1024, accuracy: 0.0001) }
            if c["tiltY"] != nil { XCTAssertEqual(r.tiltY, dbl(c["tiltY"]) / 1024, accuracy: 0.0001) }
        }
        for p in v["mopekaRejects"] as? [String] ?? [] {
            XCTAssertNil(Mopeka.decode(payload: hex(p)), p)
        }
    }

    func testStarlink() throws {
        let c = try XCTUnwrap(v["starlink"] as? [String: Any])
        let e = try XCTUnwrap(c["expect"] as? [String: Any])
        func file(_ key: String) throws -> Data {
            let name = (c[key] as! String).replacingOccurrences(of: ".bin", with: "")
            return try Data(contentsOf: XCTUnwrap(Bundle.module.url(forResource: name, withExtension: "bin", subdirectory: "Fixtures")))
        }
        let s = try Starlink.decodeStatus(file("statusFile"))
        let h = try Starlink.decodeHistory(file("historyFile"))
        let sum = Starlink.summary(status: s, history: h)
        XCTAssertEqual(s.uptimeS, dbl(e["uptimeS"]), accuracy: 0.5)
        XCTAssertEqual(s.timeObstructed ?? .nan, dbl(e["timeObstructed"]), accuracy: 1e-6)
        XCTAssertEqual(s.obstructionMapValid, e["mapValid"] as? Bool)
        XCTAssertEqual(s.disablementCode, int(e["disablementCode"]))
        XCTAssertEqual(s.alerts.count, (e["alerts"] as? [Any])?.count)
        XCTAssertEqual(h.powerW.count, int(e["powerSamples"]))
        XCTAssertEqual(h.outages.count, int(e["outages"]))
        XCTAssertEqual(sum.stateName, e["state"] as? String)
        XCTAssertEqual(sum.latencyMs ?? .nan, dbl(e["latencyMs"]), accuracy: 1e-3)
        XCTAssertEqual(sum.upFraction ?? .nan, dbl(e["upFraction"]), accuracy: 1e-5)
        XCTAssertEqual(sum.packetLoss ?? .nan, dbl(e["packetLoss"]), accuracy: 1e-5)
        XCTAssertEqual(sum.powerNowW ?? .nan, dbl(e["powerNowW"]), accuracy: 1e-3)
        XCTAssertEqual(sum.powerAvgW ?? .nan, dbl(e["powerAvgW"]), accuracy: 1e-3)
        let drops = try XCTUnwrap(e["dropouts"] as? [[String: Any]])
        XCTAssertEqual(sum.dropouts.count, drops.count)
        for (d, x) in zip(sum.dropouts, drops) {
            XCTAssertEqual(d.cause, x["cause"] as? String)
            XCTAssertEqual(d.count, int(x["count"]))
            XCTAssertEqual(d.seconds, dbl(x["seconds"]), accuracy: 1e-3)
        }
    }
}
