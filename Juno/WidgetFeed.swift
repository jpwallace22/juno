import Foundation
import WidgetKit
#if canImport(JunoKit)
import JunoKit
#endif

/// Keeps the iPhone widget's readings (`WidgetState`): whatever the hub sends while Juno is on screen, its `glance` with each
/// minute's `day` in the background, and new ones for a tap on the widget. iOS decides when to draw them. Also its fan button.
@MainActor
final class WidgetFeed {
    private let hub: HubBLE
    private let remote: RemoteVan
    private var glances = 0
    /// The fan button's presses, until the hub's list has them.
    private var presses = Presses<RemoteFanCommand>()
    /// Its command, and the hub's answer to it.
    private var asked: (id: String, answer: ServerMessage.HeaterAck?)?

    private static let hubAnswersWithin: Duration = .seconds(3)
    /// iOS gives a widget's button about 30 s. The fan and its lid take a few seconds; later, the next reading shows it.
    private static let fanStopsWithin: Duration = .seconds(12)

    init(hub: HubBLE, remote: RemoteVan) {
        self.hub = hub
        self.remote = remote
        hub.onGlance = { [weak self] g in MainActor.assumeIsolated { self?.heard(g) } }
    }

    /// A tap: the hub over Bluetooth, and the server at the same time in case it isn't in reach.
    func refresh() async {
        if Van.useDemo { return demo() }
        let server = Task { await remote.refresh() }
        if await askHub() { return }
        await server.value
        Log.note("widget: readings from the server")
    }

    /// True once the hub has answered.
    func askHub() async -> Bool {
        hub.start()
        let before = glances, deadline = ContinuousClock.now + Self.hubAnswersWithin
        var asked = false
        while glances == before, ContinuousClock.now < deadline {
            asked = asked || hub.readGlance()
            try? await Task.sleep(for: .milliseconds(50))
        }
        return glances != before
    }

    // MARK: The fan button

    /// Turns the fan off: over Bluetooth, or through the server if that isn't connected. Never both, and never later.
    func fanOff() async {
        change { $0.fan.pressed(at: .now) }
        if Van.useDemo {
            try? await Task.sleep(for: .seconds(2))
            return change { $0.fan = Self.demoFan(on: false) }
        }
        let ok = await sendFanOff()
        change { $0.fan.answered(ok: ok, at: .now) }
        guard ok != false else { return }
        let deadline = ContinuousClock.now + Self.fanStopsWithin
        while WidgetState.load().fan.look(at: .now) == .turningOff, ContinuousClock.now < deadline {
            try? await Task.sleep(for: .seconds(1))
            if hub.state != .signedIn || !hub.readGlance() { await remote.refresh() }
        }
    }

    /// Whether the hub took it; nil if that isn't known.
    private func sendFanOff() async -> Bool? {
        let command = RemoteFanCommand(mode: .off), id = UUID().uuidString, made = Ticks.now()
        hub.start()
        await wait(Self.hubAnswersWithin) { self.hub.state == .signedIn }
        asked = (id, nil)
        presses.ask(command, id: id, made: made)
        defer { asked = nil }
        let answer: ServerMessage.HeaterAck?
        if hub.send(command, id: id, made: made) {
            Log.info(CommandLog.line(id, "\(command.logged) sent over Bluetooth, from the widget"))
            await wait(Self.hubAnswersWithin) { self.asked?.answer != nil }
            answer = asked?.answer
        } else {
            Log.info(CommandLog.line(id, "\(command.logged) sent to the server, from the widget"))
            answer = await remote.route.press(command, id: id, made: made, answerWithin: 10)
        }
        let line = CommandLog.line(id, "answered: " + (answer?.ok == true ? "ok" : answer?.why ?? "nothing yet"))
        if answer?.ok ?? true { Log.info(line) } else { Log.warn(line) }
        guard let answer, answer.why != "link-lost", answer.why != "no-answer" else { return nil }
        return answer.ok
    }

    func answered(_ a: ServerMessage.HeaterAck) {
        if asked?.id == a.id { asked?.answer = a }
    }

    private func wait(_ most: Duration, until done: () -> Bool) async {
        let deadline = ContinuousClock.now + most
        while !done(), ContinuousClock.now < deadline { try? await Task.sleep(for: .milliseconds(50)) }
    }

    /// And has iOS draw it now, if the fan's button looks different: in the background it allows that a few dozen times a day.
    private func change(_ change: (inout WidgetState) -> Void) {
        let before = WidgetState.load().fan.look(at: .now)
        WidgetState.update(change)
        if WidgetState.load().fan.look(at: .now) != before { WidgetCenter.shared.reloadAllTimelines() }
    }

    // MARK: Readings

    func heard(_ g: HubGlance) {
        glances += 1
        let now = Date.now
        if let f = g.fan { change { $0.fan.heard(on: f.on, busy: f.busy, at: now - f.age, now: now) } }
        keep(
            battery: g.battery.map { .init(value: Double($0.percent), at: now - $0.age, level: $0.level) },
            amps: g.battery.map { .init(value: $0.amps, at: now - $0.age) },
            inside: g.heater.flatMap { h in h.room.map { .init(value: Double($0), at: now - h.age) } },
            solar: g.solarW.map { .init(value: Double($0), at: now - (g.solarAge ?? 0)) })
    }

    /// `written`: when the hub wrote it, by `Ticks`, if that can be told.
    func heard(_ s: VanSnapshot, at: Date, written: Int64?) {
        if !presses.apply(s.presses, written: written).isEmpty { change { $0.fan.answered(ok: false, at: .now) } }
        if let f = s.fan, let read = VanSnapshot.readingDate(at: at, age: f.age) {
            change { $0.fan.heard(on: f.mode != .off, busy: f.busy, at: read, now: .now) }
        }
        func read(_ value: Double?, _ age: Double?, _ level: String? = nil) -> WidgetState.Reading? {
            guard let value, let read = VanSnapshot.readingDate(at: at, age: age) else { return nil }
            return .init(value: value, at: read, level: level)
        }
        keep(
            battery: read(s.battery.map { Double($0.soc) }, s.battery?.age, s.battery?.level),
            amps: read(s.battery?.a, s.battery?.age),
            inside: read(s.heater?.room.map(Double.init), s.heater?.age),
            solar: read(s.solar?.w.map(Double.init), s.solar?.age))
    }

    /// The server's copy can be older than what the hub said itself.
    private func keep(
        battery: WidgetState.Reading?, amps: WidgetState.Reading?, inside: WidgetState.Reading?,
        solar: WidgetState.Reading?
    ) {
        func newer(_ a: WidgetState.Reading?, _ b: WidgetState.Reading?) -> WidgetState.Reading? {
            guard let a, let b else { return a ?? b }
            return b.at >= a.at ? b : a
        }
        WidgetState.update {
            $0.battery = newer($0.battery, battery)
            $0.amps = newer($0.amps, amps)
            $0.inside = newer($0.inside, inside)
            $0.solar = newer($0.solar, solar)
        }
    }

    /// The Simulator has no hub.
    private func demo() {
        change { $0.fan = Self.demoFan(on: true) }
        keep(
            battery: .init(value: 84, at: .now, level: "good"), amps: .init(value: 18.4, at: .now),
            inside: .init(value: 65, at: .now),
            solar: .init(value: 320, at: .now))
    }
    private static func demoFan(on: Bool) -> FanOffButton {
        var b = FanOffButton()
        b.heard(on: on, busy: false, at: .now, now: .now)
        return b
    }
}
