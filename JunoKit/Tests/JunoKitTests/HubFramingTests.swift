import XCTest
@testable import JunoKit

/// The hub link's framing: the same cases as the hub's C++ tests (firmware/test/test_link).
final class HubFramingTests: XCTestCase {
    private func message(_ n: Int) -> Data { Data((0..<n).map { UInt8(ascii: "a") + UInt8($0 % 26) }) }

    func testSplitAndJoinAtCommonMTUs() {
        for mtu in [23, 185, 517] {
            for len in [0, 1, 699, 700, 4000] {
                let m = message(len)
                let chunks = HubFraming.split(number: 7, message: m, maxChunk: mtu - 3)
                XCTAssertFalse(chunks.isEmpty)
                var r = HubFraming.Reassembler()
                var out: Data?
                for (i, c) in chunks.enumerated() {
                    XCTAssertLessThanOrEqual(c.count, mtu - 3)
                    XCTAssertEqual([c[0], c[1], c[2]], [7, UInt8(i), UInt8(chunks.count)])
                    out = r.add(c)
                    XCTAssertEqual(out == nil, i + 1 < chunks.count)
                }
                XCTAssertEqual(out, m)
            }
        }
    }

    func testSplitRefusesWhatCannotFit() {
        XCTAssertTrue(HubFraming.split(number: 0, message: message(300), maxChunk: 3).isEmpty)
        XCTAssertTrue(HubFraming.split(number: 0, message: message(17 * 255 + 1), maxChunk: 20).isEmpty)
        XCTAssertFalse(HubFraming.split(number: 0, message: message(17 * 255), maxChunk: 20).isEmpty)
        XCTAssertTrue(HubFraming.split(number: 0, message: message(HubFraming.maxMessage + 1), maxChunk: 514).isEmpty)
    }

    func testNewMessageDropsAnIncompleteOne() {
        let a = HubFraming.split(number: 1, message: message(100), maxChunk: 40)
        let live = Data(#"{"t":"live","on":true}"#.utf8)
        let b = HubFraming.split(number: 2, message: live, maxChunk: 40)
        var r = HubFraming.Reassembler()
        XCTAssertNil(r.add(a[0]))
        var out: Data?
        for c in b { out = r.add(c) }
        XCTAssertEqual(out, live)
        XCTAssertNil(r.add(a[1]))  // the rest of the dropped message isn't glued on
    }

    func testOutOfOrderOrMalformedChunksAreDropped() {
        let a = HubFraming.split(number: 3, message: message(100), maxChunk: 40)
        var r = HubFraming.Reassembler()
        _ = r.add(a[0])
        XCTAssertNil(r.add(a[2]))
        XCTAssertNil(r.add(Data([0, 0])))
        XCTAssertNil(r.add(Data([0, 3, 2, UInt8(ascii: "x")])))
        var out: Data?
        for c in a { out = r.add(c) }
        XCTAssertEqual(out, message(100))
    }

    func testType() {
        XCTAssertEqual(HubMessage.type(of: Data(#"{"t":"welcome","fw":"0.6.0"}"#.utf8)), "welcome")
        XCTAssertNil(HubMessage.type(of: Data("nope".utf8)))
    }

    // Signing in turns live updates on at the hub, so Juno corrects it when nobody is looking.

    func testSignInOffScreenTurnsLiveOff() {
        var live = HubLive()
        XCTAssertNil(live.welcomed())
        XCTAssertEqual(live.set(false), HubMessage.live(false))
        live.lost()
        XCTAssertEqual(live.welcomed(), HubMessage.live(false))
        XCTAssertEqual(live.set(true), HubMessage.live(true))
    }

    func testSignInOnScreenSendsNothingExtra() {
        var live = HubLive()
        XCTAssertNil(live.set(true))  // not signed in yet
        XCTAssertNil(live.welcomed())
        live.lost()
        XCTAssertNil(live.welcomed())
    }

    func testLeavingWhileConnectingTurnsLiveOffAfterWelcome() {
        var live = HubLive()
        XCTAssertNil(live.set(true))
        XCTAssertNil(live.set(false))
        XCTAssertEqual(live.welcomed(), HubMessage.live(false))
    }

    func testLeavingAndComingBackWhileConnectingSendsNothingExtra() {
        var live = HubLive()
        XCTAssertNil(live.set(false))
        XCTAssertNil(live.set(true))
        XCTAssertNil(live.welcomed())
    }

    /// The watch never calls `set`: it disconnects when it leaves the screen.
    func testNeverSetStaysLive() {
        var live = HubLive()
        XCTAssertNil(live.welcomed())
    }

    /// A real hub snapshot (from the bench hub over Bluetooth) decodes as the server's `snap`.
    func testSnapFromTheHubDecodes() {
        let snap = Data(
            #"{"t":"snap","at":0,"s":{"battery":{"soc":78,"v":13.29,"a":-4.4,"ah":218.4,"cap":280,"tC":19,"cells":[3310,3312],"fault":0,"cycles":41,"health":100,"age":1},"air":{"co2":720,"tC":31.4,"rh":38,"age":2}},"h":{"fw":"0.6.0","heapKB":149}}"#
                .utf8)
        guard case let .snap(_, s, h) = ServerMessage.decode(snap) else { return XCTFail("not a snap") }
        XCTAssertEqual(s.battery?.soc, 78)
        XCTAssertEqual(h?.heapKB, 149)
    }

    /// The hub sends propane's fill and pounds from its own full mark; an older hub doesn't.
    func testPropaneFillComesFromTheHub() throws {
        let json = Data(#"{"mm":144,"pct":50,"lb":5.3,"q":3,"tC":12,"batV":2.9}"#.utf8)
        let p = try JSONDecoder().decode(VanSnapshot.Propane.self, from: json)
        XCTAssertEqual(p.pct, 50)
        XCTAssertEqual(p.lb, 5.3)
        let old = try JSONDecoder().decode(
            VanSnapshot.Propane.self, from: Data(#"{"mm":144,"q":3,"tC":12,"batV":2.9}"#.utf8))
        XCTAssertNil(old.pct)
    }
}

/// The glance layout: the same values as the hub's C++ test (firmware/test/test_link, test_glance_layout).
final class HubGlanceTests: XCTestCase {
    private func bytes() -> Data {
        var b = [UInt8](repeating: 0, count: 31)
        func u16(_ i: Int, _ v: Int) { b[i] = UInt8(v & 0xFF); b[i + 1] = UInt8((v >> 8) & 0xFF) }
        b[0] = 1
        let t: UInt32 = 1_765_000_000
        for i in 0..<4 { b[1 + i] = UInt8((t >> (8 * UInt32(i))) & 0xFF) }
        b[5] = 78; u16(6, 1329); u16(8, Int(UInt16(bitPattern: -21))); u16(10, 12)
        b[12] = 1; b[13] = 0b111; b[14] = 68; b[15] = UInt8(bitPattern: -5); u16(16, 0)
        u16(18, 383); u16(20, 0)
        b[22] = 60; u16(23, 0)
        u16(25, 240); u16(27, 0)
        b[29] = 1; b[30] = 0b11
        return Data(b)
    }

    func testLayout() throws {
        let g = try XCTUnwrap(HubGlance(bytes()))
        XCTAssertEqual(g.version, 1)
        XCTAssertEqual(g.at, Date(timeIntervalSince1970: 1_765_000_000))
        XCTAssertEqual(g.battery, .init(percent: 78, volts: 13.29, amps: -2.1, age: 12, level: "good"))
        XCTAssertEqual(g.heater?.on, true)
        XCTAssertEqual(g.heater?.fahrenheit, true)
        XCTAssertEqual(g.heater?.setTemp, 68)
        XCTAssertEqual(g.heater?.room, -5)
        XCTAssertEqual(g.fridgeF, 38.3)
        XCTAssertEqual(g.propanePercent, 60)
        XCTAssertEqual(g.solarW, 240)
        XCTAssertTrue(g.serverConnected && g.watching)
    }

    func testFan() throws {
        XCTAssertNil(try XCTUnwrap(HubGlance(bytes())).fan)  // an older hub: 31 bytes
        XCTAssertEqual(HubGlance(bytes() + [0b11, 3, 0])?.fan, .init(on: true, busy: true, age: 3))
        XCTAssertEqual(HubGlance(bytes() + [0, 3, 0])?.fan, .init(on: false, busy: false, age: 3))
        XCTAssertNil(try XCTUnwrap(HubGlance(bytes() + [0, 0xFF, 0xFF])).fan)  // never heard
    }

    func testRoomUnknown() throws {
        var b = bytes(); b[15] = 0x80
        XCTAssertNil(try XCTUnwrap(HubGlance(b)?.heater).room)
    }

    func testBatteryLevel() throws {
        for (byte, level) in [0: nil, 1: "good", 2: "low", 3: "critical", 9: nil] as [UInt8: String?] {
            var b = bytes(); b[29] = byte  // 0: an older hub
            XCTAssertEqual(HubGlance(b)?.battery?.level, level)
        }
    }

    func testUnknownsAndShortData() throws {
        var b = [UInt8](repeating: 0, count: 31)
        for i in [10, 16, 20, 23, 27] { b[i] = 0xFF; b[i + 1] = 0xFF }
        let g = try XCTUnwrap(HubGlance(Data(b)))
        XCTAssertNil(g.battery); XCTAssertNil(g.heater); XCTAssertNil(g.fridgeF); XCTAssertNil(g.propanePercent)
        XCTAssertNil(g.at)
        XCTAssertNil(HubGlance(Data(b.prefix(30))))
    }
}

/// What a reading means comes from the hub (firmware readings.h): its schedule, levels, estimate and
/// the fridge's state. An older hub sends none of them.
final class HubMeaningTests: XCTestCase {
    func testHubAnswersDecode() throws {
        let json = Data(
            #"""
            {"battery":{"soc":78,"v":13.2,"a":-4.4,"ah":218,"cap":280,"tC":15,"level":"good","eta":{"k":"toEmpty","h":49.5},"freshS":660,"age":3},
             "fridge":{"f":42.1,"state":"warm","freshS":150,"age":20},
             "propane":{"mm":120,"pct":39,"lb":4.1,"level":"good","q":3,"tC":12,"batV":2.9,"freshS":150}}
            """#.utf8)
        let s = try JSONDecoder().decode(VanSnapshot.self, from: json)
        XCTAssertEqual(s.battery?.level, "good")
        XCTAssertNil(s.battery?.fullIn)  // it's draining
        XCTAssertNil(s.battery?.runsOut)  // a hub from before it
        XCTAssertEqual(s.battery?.freshS, 660)
        XCTAssertEqual(s.fridge?.state, "warm")
        XCTAssertEqual(s.propane?.level, "good")
    }

    func testBatteryRunsOutAndFills() throws {
        func battery(_ more: String) throws -> VanSnapshot.Battery {
            try JSONDecoder().decode(
                VanSnapshot.Battery.self,
                from: Data(#"{"soc":78,"v":13.2,"a":9,"ah":218,"cap":280,"tC":15,\#(more)}"#.utf8))
        }
        let b = try battery(#""eta":{"k":"toFull","h":7.3},"runsOut":{"k":"never","to":10,"level":"good"}"#)
        XCTAssertEqual(try XCTUnwrap(b.fullIn), 7.3 * 3600, accuracy: 0.1)
        XCTAssertEqual(b.runsOut?.never, true)
        XCTAssertNil(b.runsOut?.text)
        XCTAssertNil(try battery(#""eta":{"k":"full"}"#).fullIn)
        XCTAssertNil(try battery(#""eta":{"k":"toFull"}"#).fullIn)  // hours missing
    }

    func testOlderHubSendsNone() throws {
        let s = try JSONDecoder().decode(
            VanSnapshot.self, from: Data(#"{"battery":{"soc":78,"v":13.2,"a":0,"ah":218,"cap":280,"tC":15}}"#.utf8))
        XCTAssertNil(s.battery?.level)
        XCTAssertNil(s.battery?.eta)
        XCTAssertNil(s.battery?.freshS)
    }
}

/// The hub's settings message: its version and the notification switches; other fields are ignored here.
final class HubSettingsTests: XCTestCase {
    func testSettingsDecode() {
        let m = ServerMessage.decode(
            Data(#"{"t":"settings","v":6,"propaneFullMM":231,"alertsReadAt":1765000500}"#.utf8))
        guard case .settings(let s) = m else { return XCTFail("not settings") }
        XCTAssertEqual(s.v, 6)
        XCTAssertNil(s.notify)  // none switched off
    }
}
