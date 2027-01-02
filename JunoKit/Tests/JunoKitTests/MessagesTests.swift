import XCTest
@testable import JunoKit

/// Messages from the hub and the server (JunoKit HubProtocol, VanSnapshot).
final class MessagesTests: XCTestCase {
    /// The Bluetooth backup: problems from the hub, named as the push names them; hello with the install.
    func testProblemsOverBluetooth() {
        let json =
            #"{"t":"problems","boot":"b1","changes":[{"id":3,"episode":2,"type":"started","key":"fridge-warm","title":"Fridge","tap":"fridge","level":"normal","text":"Fridge warm: 42.1 °F for 30 min","at":0,"late":"2:49 PM"}]}"#
        guard case .problems(let boot, let c) = ServerMessage.decode(Data(json.utf8)) else {
            return XCTFail("not problems")
        }
        XCTAssertEqual(c.first?.identifier(boot: boot), "fridge-warm.b1.2")
        XCTAssertEqual(c.first?.late, "2:49 PM")
    }

    /// The notification catalogue and the switches in the hub's settings.
    func testProblemKindsAndNotifySettings() {
        let json =
            #"{"t":"problemKinds","kinds":[{"key":"battery-low","title":"Battery","level":"timeSensitive","tap":"battery","group":"battery","groupTitle":"Battery","name":"Low"}]}"#
        guard case .problemKinds(let k) = ServerMessage.decode(Data(json.utf8)) else { return XCTFail("not kinds") }
        XCTAssertEqual(k.first?.name, "Low")
        XCTAssertEqual(k.first?.groupTitle, "Battery")
        let settings = #"{"t":"settings","v":4,"notify":{"propane-low":false},"tz":"x"}"#
        guard case .settings(let s) = ServerMessage.decode(Data(settings.utf8)) else { return XCTFail("not settings") }
        XCTAssertEqual(s.notify?["propane-low"], false)
        XCTAssertNil(s.notify?["battery-low"])
    }

    /// A switch goes on its own to a hub that keeps when each was changed; an older one gets the whole map.
    func testSwitchingOneNotification() throws {
        func last(_ json: String) throws -> HubSettings {
            guard case .settings(let s) = ServerMessage.decode(Data(json.utf8)) else { throw CancellationError() }
            return s
        }
        let off: Set = ["propane-low", "van-cold"]
        let new = try last(#"{"t":"settings","v":4,"timesV":4,"times":{"tz":0},"notify":{"propane-low":false}}"#)
        let alone = HubSettings.switching("van-cold", on: false, off: off, last: new)
        XCTAssertEqual(alone as NSDictionary, ["notifySet": ["van-cold": false]])
        for older in [nil, try last(#"{"t":"settings","v":4}"#), try last(#"{"t":"settings","v":5,"timesV":4}"#)] {
            let whole = HubSettings.switching("van-cold", on: false, off: off, last: older)
            XCTAssertEqual(whole as NSDictionary, ["notify": ["propane-low": false, "van-cold": false]])
        }
    }

    /// `told` names the problem by the id the hub keeps through restarts, as the notification's name does.
    func testToldNamesTheProblem() throws {
        let json =
            #"{"t":"problems","boot":"b1","changes":[{"episode":3,"type":"started","key":"van-cold","title":"Van","tap":"heater","level":"normal","text":"Van cold","at":0}]}"#
        guard case .problems(let boot, let changes) = ServerMessage.decode(Data(json.utf8)), let c = changes.first
        else { return XCTFail("not problems") }
        XCTAssertEqual(c.identifier(boot: boot), "van-cold.b1.3")
        let told = try JSONSerialization.jsonObject(with: HubMessage.told(id: c.id(boot: boot), episode: c.episode))
        XCTAssertEqual(told as? NSDictionary, ["t": "told", "id": "b1.3", "episode": 3])
    }

    /// The hub's day series: nulls stay gaps; lows and highs as sent.
    func testDayMessage() {
        let json =
            #"{"t":"day","bucketMin":30,"battery":{"p":[null,98,99],"lo":97,"hi":99},"fridge":{"p":[36.9,37.2],"lo":35.1,"hi":39.2}}"#
        guard case .day(let d) = ServerMessage.decode(Data(json.utf8)) else { return XCTFail("not a day") }
        XCTAssertEqual(d.bucketMin, 30)
        XCTAssertEqual(d.battery?.p, [nil, 98, 99])
        XCTAssertEqual(d.battery?.lo, 97)
        XCTAssertTrue(d.battery?.drawable ?? false)
        XCTAssertEqual(d.fridge?.hi, 39.2)
        XCTAssertNil(d.solar)
        XCTAssertFalse(HubDay.Series(p: [nil, 5]).drawable)
    }

    /// Solar's day, for its card; an older hub doesn't send it.
    func testSolarToday() {
        let solar = { (today: String) -> HubDay.Series? in
            guard
                case .day(let d) = ServerMessage.decode(
                    Data(#"{"t":"day","bucketMin":30,"solar":{"p":[0,90],"lo":0,"hi":95\#(today)}}"#.utf8))
            else { return nil }
            return d.solar
        }
        XCTAssertEqual(solar(#","today":{"p":[0,90,null],"top":210}"#)?.today, .init(p: [0, 90, nil], top: 210))
        XCTAssertEqual(solar("")?.p, [0, 90])
        XCTAssertNil(solar("")?.today)
    }

    /// A finger on a 24-hour graph: the nearest point, held at the ends, and its time.
    func testAPointUnderAFinger() {
        XCTAssertEqual(HubDay.point(at: 0.5, of: 48), 24)
        XCTAssertEqual(HubDay.point(at: -0.3, of: 48), 0)
        XCTAssertEqual(HubDay.point(at: 1.4, of: 48), 47)
        let end = Date(timeIntervalSince1970: 1_798_000_000)
        XCTAssertEqual(HubDay.time(of: 47, of: 48, endingAt: end), end)
        XCTAssertEqual(HubDay.time(of: 0, of: 48, endingAt: end), end - 86400)
    }

    /// A finger on the month's bars: each day by Starlink's own date, and the days to come give the latest.
    func testADayUnderAFinger() throws {
        let day = #"{"t":"day","bucketMin":30,"usage":{"days":[0.5,0,2.3],"start":1796342400,"length":31,"hi":2.3}}"#
        guard case .day(let d) = ServerMessage.decode(Data(day.utf8)), let u = d.usage else {
            return XCTFail("no usage")
        }
        XCTAssertEqual(u.day(at: 0), 0)
        XCTAssertEqual(u.day(at: 1.5 / 31), 1)
        XCTAssertEqual(u.day(at: 0.9), 2)
        XCTAssertEqual(u.name(of: 0), "Dec 4")
        XCTAssertEqual(u.name(of: 28), "Jan 1")
        XCTAssertNil(HubDay.Usage(days: [], length: 31, hi: 0).day(at: 0.5))
        XCTAssertNil(HubDay.Usage(days: [1], length: 31, hi: 1).name(of: 0))  // an older hub
    }

    /// Yesterday's low isn't "today" when the hub hasn't been heard since.
    func testADayIsNamedForWhatItIs() {
        let noon = Calendar.current.date(from: DateComponents(year: 2026, month: 12, day: 27, hour: 12))!
        let from = noon.timeIntervalSince1970 - 12 * 3600
        let day = HubDay(from: from, to: from + 86400)
        XCTAssertEqual(day.name(now: noon), "today")
        XCTAssertEqual(day.name(now: noon + 11.9 * 3600), "today")
        XCTAssertEqual(day.name(now: noon + 12 * 3600), noon.formatted(.dateTime.weekday(.wide)))
        XCTAssertEqual(day.name(now: noon + 9 * 86400), noon.formatted(.dateTime.month(.abbreviated).day()))
        XCTAssertEqual(HubDay().name(), "today")
    }

    /// Warnings come worded from the hub, on each card that has one; the dish keeps its schedule too.
    func testWarnings() throws {
        let json =
            #"{"battery":{"soc":80,"v":13.1,"a":-1,"ah":200,"cap":280,"tC":15,"warn":"BMS fault 0x00000004"},"heater":{"state":0,"on":false,"thermo":true,"set":68,"f":true,"gear":3,"fault":14,"warn":"Fault 14: CO exceeded"},"starlink":{"state":"online","dishUptimeS":60,"dropouts":[],"alert":"Update pending","warn":"Update pending","age":2,"freshS":30}}"#
        let s = try JSONDecoder().decode(VanSnapshot.self, from: Data(json.utf8))
        XCTAssertEqual(s.battery?.warn, "BMS fault 0x00000004")
        XCTAssertEqual(s.heater?.warn, "Fault 14: CO exceeded")
        XCTAssertNil(s.solar?.warn)
        XCTAssertEqual(s.starlink?.warn, "Update pending")
        XCTAssertEqual(s.starlink?.freshS, 30)
        XCTAssertEqual(s.starlink?.age, 2)
    }

    /// What the hub sends when it can't reach the dish (firmware messages.cpp).
    func testUnreachableDish() throws {
        let json = #"{"starlink":{"state":"offline","dishUptimeS":0,"dropouts":[],"age":0,"freshS":15}}"#
        let d = try XCTUnwrap(JSONDecoder().decode(VanSnapshot.self, from: Data(json.utf8)).starlink)
        XCTAssertEqual(d.summary.stateName, "Offline")
        XCTAssertNil(d.summary.latencyMs)
        XCTAssertEqual(d.age, 0)
    }

    /// The data used: a hub without it, one whose sign-in ended before it had a figure, and the days.
    func testUsage() throws {
        let decode = { (json: String) in try JSONDecoder().decode(VanSnapshot.self, from: Data(json.utf8)).usage }
        XCTAssertNil(try decode("{}"))
        let ended = try XCTUnwrap(decode(#"{"usage":{"ended":true,"age":null,"freshS":2100}}"#))
        XCTAssertNil(ended.gb)
        XCTAssertEqual(ended.ended, true)
        let day = #"{"t":"day","bucketMin":30,"usage":{"days":[0.5,0,2.3],"length":31,"hi":2.3}}"#
        guard case .day(let d) = ServerMessage.decode(Data(day.utf8)) else { return XCTFail("not a day") }
        XCTAssertEqual(d.usage, .init(days: [0.5, 0, 2.3], length: 31, hi: 2.3))
        guard case .day(let old) = ServerMessage.decode(Data(#"{"t":"day","bucketMin":30}"#.utf8)) else {
            return XCTFail("not a day")
        }
        XCTAssertNil(old.usage)
    }
}
