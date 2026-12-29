import Foundation
#if canImport(JunoKit)
import JunoKit
#endif

/// What Siri's tools (SiriTools.swift) do and read, by the ways Juno has: `HubLink` and `VanLink`. Nothing is asked first, and nothing is
/// silent: each says what came of it, and an engine or lock press that fails later is told of by the server.
@MainActor
final class SiriVan {
    private let van: Van
    private let remote: RemoteVan
    private let hubLink: HubLink
    private let vanLink: VanLink

    init(van: Van, remote: RemoteVan, hubLink: HubLink, vanLink: VanLink) {
        self.van = van
        self.remote = remote
        self.hubLink = hubLink
        self.vanLink = vanLink
    }

    // MARK: Reading

    struct Now {
        var snapshot: VanSnapshot
        /// When the hub wrote it.
        var at: Date
        /// Its lows and highs, if they're today's.
        var day: HubDay?
        var remoteStartEnds: Date?
    }

    /// The van now, or the last that's known of it. Nil: nothing is.
    func now() async -> Now? {
        if Van.useDemo { return demoNow() }
        async let ends = vanLink.remoteStartEnds()
        guard let r = await hubLink.reading(viaServer: remote) else { return nil }
        if !today(remote.day) { await remote.fetchDay() }
        return Now(
            snapshot: r.snapshot, at: r.at, day: today(remote.day) ? remote.day : nil, remoteStartEnds: await ends)
    }

    private func today(_ d: HubDay?) -> Bool { d?.to.map { $0 > Date.now.timeIntervalSince1970 } ?? false }

    struct Past {
        var points: [VanHistory.Point]
        var days: [VanHistory.Day]
    }

    /// From the server: the hub's own history doesn't leave it any other way.
    func history(_ r: VanHistory.Reading, from: Date, to: Date) async throws -> Past {
        let minutes = VanHistory.minutes(from: from, to: min(to, .now))
        let days = VanHistory.days(from: from, to: to, now: .now)
        if Van.useDemo { return Self.demoPast(r, minutes, days, from: from) }
        do {
            async let points = readPoints(r, minutes, from: from)
            async let spans = readSpans(r.column, days)
            guard [.battery, .solar, .used].contains(r) else {
                return Past(points: try await points, days: VanHistory.days(days, r, try await spans))
            }
            async let solar = readSpans(VanHistory.solarCount, VanHistory.solarDays(days))
            async let used = readSpans(VanHistory.Reading.used.column, days)
            return Past(
                points: try await points,
                days: VanHistory.days(days, r, try await spans, solar: try await solar, used: try await used))
        } catch {
            Log.info("Siri: the history didn't come: \(error.localizedDescription)")
            throw error
        }
    }

    private func readPoints(_ r: VanHistory.Reading, _ minutes: [Int], from: Date) async throws -> [VanHistory.Point] {
        guard !minutes.isEmpty else { return [] }
        let rows: VanHistory.Rows = try await remote.route.get("/history?at=" + VanHistory.query(minutes))
        return VanHistory.values(r, in: rows.rows, since: from)
    }

    private func readSpans(_ column: Int, _ days: [Date]) async throws -> [VanHistory.Span] {
        guard days.count > 1 else { return [] }
        let at = VanHistory.query(days.map(VanHistory.minute))
        let answer: VanHistory.Spans = try await remote.route.get("/history/spans?col=\(column)&at=\(at)")
        return answer.spans
    }

    // MARK: Doing

    func vehicle(_ what: VanControl.Do) async -> PressAnswer {
        let install = Notifications.shared.install
        return await vanLink.press(what, by: "siri \(install.prefix(8))", tell: install)
    }

    func fan(_ c: RemoteFanCommand) async -> (answer: PressAnswer, before: VanSnapshot?, after: VanSnapshot?) {
        guard Van.useDemo else { return await hubLink.carryOut(c, for: .fan, viaServer: remote) }
        return await demo {
            van.fan(c)
        } until: {
            !van.fanControl.waiting
        }
    }

    func heater(_ c: RemoteHeaterCommand) async -> (answer: PressAnswer, before: VanSnapshot?, after: VanSnapshot?) {
        guard Van.useDemo else { return await hubLink.carryOut(c, for: .heater, viaServer: remote) }
        return await demo {
            if let on = c.on { van.heater(on ? .turnOn(thermostat: c.thermostat ?? true) : .turnOff) }
            if let t = c.temp { van.heater(.setTemp(t, van.heaterStatus?.unit ?? .fahrenheit)) }
        } until: {
            !van.heaterCommandPending
        }
    }
}

// MARK: - Demo: the simulators' van. Nothing leaves this Mac.

extension SiriVan {
    private func demoNow() -> Now? {
        guard Van.demoScenario != .empty else { return nil }
        var s = Van.demoSnapshot()
        s.fan = van.fan ?? s.fan
        if let h = van.heaterStatus {
            s.heater?.state = h.machineState; s.heater?.on = h.isOn; s.heater?.thermo = h.thermostatMode
            s.heater?.set = h.setTemp; s.heater?.gear = h.gear
        }
        return Now(snapshot: s, at: Van.demoScenario == .stale ? .now - 7200 : .now, day: remote.day)
    }

    private func demo(_ press: () -> Void, until done: () -> Bool) async -> (PressAnswer, VanSnapshot?, VanSnapshot?) {
        let before = demoNow()?.snapshot
        press()
        for _ in 0..<100 where !done() { try? await Task.sleep(for: .milliseconds(50)) }
        return (.init(done() ? .done : .noAnswer), before, demoNow()?.snapshot)
    }

    private static func demoPast(_ r: VanHistory.Reading, _ minutes: [Int], _ days: [Date], from: Date) -> Past {
        let rows = minutes.map { m -> [Double?]? in
            var row = [Double?](repeating: 50, count: 17)
            row[0] = Double(m)
            return row
        }
        let spans = days.dropLast().map { d in
            let m = Double(VanHistory.minute(d))
            return VanHistory.Span(n: 1440, lo: 40, loAt: m + 300, hi: 80, hiAt: m + 900, sum: 41_520)
        }
        return Past(
            points: VanHistory.values(r, in: rows, since: from),
            days: VanHistory.days(days, r, spans, solar: spans, used: spans))
    }
}
