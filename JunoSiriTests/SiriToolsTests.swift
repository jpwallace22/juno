import AppIntents
import AppIntentsTesting
import XCTest

/// Siri's tools, run by iOS from outside Juno as Siri runs them, on the simulator's demo van. Juno is launched with no arguments, so
/// nothing here can reach the hub or the server (`Van.useDemo`); it skips anywhere but the simulator.
final class SiriToolsTests: XCTestCase {
    private let juno = IntentDefinitions(bundleIdentifier: "com.justinwallace.juno")

    override func setUpWithError() throws {
        #if !targetEnvironment(simulator)
        throw XCTSkip("the simulator only: on a phone these would work the real van")
        #endif
        // Puts it on the simulator, and starts each test from the same demo van.
        XCUIApplication().launch()
    }

    func testReadsTheVan() async throws {
        let r = try await juno.intents["GetVanState"].makeIntent().run()
        let percent: Int = try r.value.battery.percent
        XCTAssertTrue((1...100).contains(percent))
        let used: Int = try r.value.battery.usedTodayWh
        XCTAssertEqual(used, 310)
        let collected: Int = try r.value.solar.collectedTodayWh
        XCTAssertGreaterThan(collected, 0)
        let old: Bool = try r.value.battery.isOld
        XCTAssertFalse(old)
        let inside: Int = try r.value.heater.inside
        XCTAssertGreaterThan(inside, 0)
        let unit: String = try r.value.heater.unit
        XCTAssertEqual(unit, "°F")
    }

    func testReadsHistory() async throws {
        let midnight = Calendar.current.startOfDay(for: .now)
        let r = try await juno.intents["GetVanHistory"].makeIntent(
            reading: juno.enums["HistoryReading"].makeCase("solar"), from: midnight - 2 * 86400, to: midnight - 60
        ).run()
        let unit: String = try r.value.unit
        XCTAssertEqual(unit, "W")
        let points: [AnyTransientAppEntity] = try r.value.points
        XCTAssertEqual(points.count, 48)
        let days: [AnyTransientAppEntity] = try r.value.days
        XCTAssertEqual(days.count, 2)
        let collected: Int = try days[0].collectedWh, used: Int = try days[0].usedWh
        XCTAssertEqual([collected, used], [800, 692])
    }

    /// Each goes by what the demo's server and Ram do: taken at once.
    func testWorksTheEngineAndLocks() async throws {
        for (tool, action) in [
            ("StartEngine", "Start the engine"), ("StopEngine", "Stop the engine"), ("UnlockVan", "Unlock the van"),
            ("LockVan", "Lock the van"),
        ] {
            let r = try await juno.intents[tool].makeIntent().run()
            let what: String = try r.value.action, outcome: String = try r.value.outcome
            XCTAssertEqual(what, action)
            XCTAssertEqual(outcome, "sent", tool)
        }
    }

    func testSetsTheFanAndSaysHowItWas() async throws {
        let set = juno.intents["SetRoofFan"], mode = juno.enums["FanMode"]
        let first = try await set.makeIntent(mode: mode.makeCase("manual"), speed: 7).run()
        let outcome: String = try first.value.outcome
        XCTAssertEqual(outcome, "done")
        let came: Int = try first.value.fanAfter.speed
        XCTAssertEqual(came, 7)

        let off = try await set.makeIntent(mode: mode.makeCase("off")).run()
        let speed: Int = try off.value.fanBefore.speed
        XCTAssertEqual(speed, 7)
        let was: String = try off.value.fanBefore.mode
        XCTAssertEqual(was, "manual")

        let now = try await juno.intents["GetVanState"].makeIntent().run()
        let isNow: String = try now.value.fan.mode
        XCTAssertEqual(isNow, "off")
    }

    func testSetsTheHeater() async throws {
        let set = juno.intents["SetHeater"]
        let on = try await set.makeIntent(on: true, temperature: 68).run()
        let outcome: String = try on.value.outcome
        XCTAssertEqual(outcome, "done")

        let off = try await set.makeIntent(on: false).run()
        let was: Int = try off.value.heaterBefore.setTemperature
        XCTAssertEqual(was, 68)
        let wasOn: Bool = try off.value.heaterBefore.isOn
        XCTAssertTrue(wasOn)
        let isOn: Bool = try off.value.heaterAfter.isOn
        XCTAssertFalse(isOn)
    }
}
