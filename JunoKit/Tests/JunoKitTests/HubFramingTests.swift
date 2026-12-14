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

    func testHelloAndType() {
        let hello = HubMessage.hello(token: "secret", client: "phone", app: "0.1")
        XCTAssertEqual(HubMessage.type(of: hello), "hello")
        let obj = try? JSONSerialization.jsonObject(with: hello) as? [String: String]
        XCTAssertEqual(obj?["token"], "secret")
        XCTAssertEqual(obj?["client"], "phone")
        XCTAssertEqual(HubMessage.type(of: Data(#"{"t":"welcome","fw":"0.6.0"}"#.utf8)), "welcome")
        XCTAssertNil(HubMessage.type(of: Data("nope".utf8)))
    }

    /// A real hub snapshot (from the bench hub over Bluetooth) decodes as the server's `snap`.
    func testSnapFromTheHubDecodes() {
        let snap = Data(#"{"t":"snap","at":0,"s":{"battery":{"soc":78,"v":13.29,"a":-4.4,"ah":218.4,"cap":280,"tC":19,"cells":[3310,3312],"fault":0,"cycles":41,"health":100,"age":1},"air":{"co2":720,"tC":31.4,"rh":38,"age":2}},"h":{"fw":"0.6.0","heapKB":149}}"#.utf8)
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
        let old = try JSONDecoder().decode(VanSnapshot.Propane.self, from: Data(#"{"mm":144,"q":3,"tC":12,"batV":2.9}"#.utf8))
        XCTAssertNil(old.pct)
    }
}
