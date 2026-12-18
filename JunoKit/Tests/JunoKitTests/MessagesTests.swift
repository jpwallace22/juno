import XCTest
@testable import JunoKit

/// Messages from the hub and the server (JunoKit HubProtocol, VanSnapshot).
final class MessagesTests: XCTestCase {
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
}
