import XCTest
@testable import JunoKit

/// Leveling's messages, against the examples the hub's tests read (firmware/test/fixtures/leveling.json), and which count.
final class HubLevelingTests: XCTestCase {
    private func example(_ group: String, _ name: String) throws -> Data {
        let repo = URL(fileURLWithPath: #filePath).deletingLastPathComponent().deletingLastPathComponent()
            .deletingLastPathComponent().deletingLastPathComponent()
        let data = try Data(contentsOf: repo.appendingPathComponent("firmware/test/fixtures/leveling.json"))
        let all = try XCTUnwrap(JSONSerialization.jsonObject(with: data) as? [String: [String: Any]])
        return try JSONSerialization.data(withJSONObject: XCTUnwrap(all[group]?[name]))
    }
    private func same(_ a: Data, _ b: Data, line: UInt = #line) throws {
        let x = try XCTUnwrap(JSONSerialization.jsonObject(with: a) as? NSDictionary)
        XCTAssertEqual(x, try JSONSerialization.jsonObject(with: b) as? NSDictionary, line: line)
    }
    private func message(_ name: String) throws -> HubLeveling {
        try XCTUnwrap(HubLeveling.decode(example("messages", name)))
    }

    func testReadsTheHubsMessages() throws {
        let m = try message("blocks")
        XCTAssertEqual(m.head, .init(word: "Head up", value: "0.9°", level: false))
        XCTAssertEqual(m.ends?.word, "Nose down")
        XCTAssertEqual(m.blocks, [1, 0, 2, 1])
        XCTAssertEqual(m.freshS, 5)
        XCTAssertNil(try message("level").head?.value)
        XCTAssertEqual(try message("notSet").head?.word, "Not set")
        XCTAssertFalse(try message("over").on)
    }

    func testWhatToShow() throws {
        let lean = try message("blocks"), level = try message("level"), notSet = try message("notSet")
        XCTAssertEqual([lean.isLevel, level.isLevel, notSet.isLevel], [false, true, false])
        XCTAssertEqual([lean.nothing, level.nothing, notSet.nothing], [nil, nil, "Not set"])
        XCTAssertEqual([lean.biggerLean, level.biggerLean], ["0.9°", nil])
        var steep = lean
        steep.ends?.value = "10.2°"
        XCTAssertEqual(steep.biggerLean, "10.2°")
    }

    func testAsksAsTheHubExpects() throws {
        var ask = LevelingAsk()
        try same(ask.now, example("requests", "off"))
        ask.start(id: "3fa9c1d2")
        try same(ask.now, example("requests", "start"))
        XCTAssertEqual(ask.heard(try message("blocks")), .reading(try message("blocks")))
        XCTAssertTrue(ask.answered)
        try same(ask.now, example("requests", "resume"))
        try same(ask.stop(), example("requests", "stop"))
        try same(ask.now, example("requests", "off"))
    }

    /// No answer, so the press failed: a sign-in later must not start it.
    func testAStartGivenUpIsNotSentLater() throws {
        var ask = LevelingAsk()
        ask.start(id: "3fa9c1d2")
        _ = ask.stop()
        try same(ask.now, example("requests", "off"))
        XCTAssertEqual(ask.heard(try message("blocks")), .nothing)
    }

    /// Stop, then Level at once: the old session's last messages neither show nor end the new one.
    func testAnOldSessionsMessagesDontCount() throws {
        var ask = LevelingAsk()
        ask.start(id: "3fa9c1d2")
        _ = ask.stop()
        ask.start(id: "new")
        XCTAssertEqual(ask.heard(try message("blocks")), .nothing)
        XCTAssertEqual(ask.heard(try message("over")), .nothing)
        XCTAssertEqual(ask.id, "new")
        XCTAssertFalse(ask.answered)
    }

    func testOverEndsIt() throws {
        var ask = LevelingAsk()
        ask.pickUp(id: "3fa9c1d2")
        try same(ask.now, example("requests", "resume"))
        XCTAssertEqual(ask.heard(try message("over")), .over("stopped"))
        XCTAssertNil(ask.id)
    }
}
