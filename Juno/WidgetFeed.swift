import Foundation
#if canImport(JunoKit)
import JunoKit
#endif

/// Keeps the iPhone widget's readings (`WidgetState`): whatever the hub sends while Juno is on screen, its `glance` with each
/// minute's `day` in the background, and new ones for a tap on the widget. iOS decides when to draw them.
@MainActor
final class WidgetFeed {
    private let hub: HubBLE
    private let remote: RemoteVan
    private var glances = 0

    private static let hubAnswersWithin: Duration = .seconds(3)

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

    func heard(_ g: HubGlance) {
        glances += 1
        let now = Date.now
        keep(
            battery: g.battery.map { .init(value: $0.percent, at: now - $0.age, level: $0.level) },
            inside: g.heater.flatMap { h in h.room.map { .init(value: $0, at: now - h.age) } },
            solar: g.solarW.map { .init(value: $0, at: now - (g.solarAge ?? 0)) })
    }

    func heard(_ s: VanSnapshot, at: Date) {
        func read(_ value: Int?, _ age: Double?, _ level: String? = nil) -> WidgetState.Reading? {
            guard let value, let read = VanSnapshot.readingDate(at: at, age: age) else { return nil }
            return .init(value: value, at: read, level: level)
        }
        keep(
            battery: read(s.battery?.soc, s.battery?.age, s.battery?.level),
            inside: read(s.heater?.room, s.heater?.age), solar: read(s.solar?.w, s.solar?.age))
    }

    /// The server's copy can be older than what the hub said itself.
    private func keep(battery: WidgetState.Reading?, inside: WidgetState.Reading?, solar: WidgetState.Reading?) {
        func newer(_ a: WidgetState.Reading?, _ b: WidgetState.Reading?) -> WidgetState.Reading? {
            guard let a, let b else { return a ?? b }
            return b.at >= a.at ? b : a
        }
        WidgetState.update {
            $0.battery = newer($0.battery, battery)
            $0.inside = newer($0.inside, inside)
            $0.solar = newer($0.solar, solar)
        }
    }

    /// The Simulator has no hub.
    private func demo() {
        keep(
            battery: .init(value: 84, at: .now, level: "good"), inside: .init(value: 65, at: .now),
            solar: .init(value: 320, at: .now))
    }
}
