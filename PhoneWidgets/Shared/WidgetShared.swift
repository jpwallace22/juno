import ActivityKit
import AppIntents
import Foundation
#if canImport(JunoKit)
import JunoKit
#endif

// What Juno and its widgets share. iOS runs the buttons in Juno, which has the connections to the hub; the widgets only draw.

/// The Live Activity for leveling (docs/MESSAGES.md, "Leveling"): in CarPlay, on the Lock Screen and at the top of the screen.
/// While one is up, leveling is on.
struct LevelingAttributes: ActivityAttributes {
    struct ContentState: Codable, Hashable {
        var reading: HubLeveling?  // the hub's, as it came; nil before the first
    }
    var id: String
}

/// The widget's button. It says which it wants, as the button showed: a Stop that's out of date can't start it.
struct SetLeveling: LiveActivityIntent {
    static let title: LocalizedStringResource = "Level the van"
    /// With the phone locked too: it moves nothing.
    static let authenticationPolicy: IntentAuthenticationPolicy = .alwaysAllowed
    static let isDiscoverable = false

    @Parameter(title: "On") var on: Bool
    @Dependency private var juno: WidgetActions

    init() {}
    init(on: Bool) { self.on = on }

    func perform() async throws -> some IntentResult {
        await juno.level(on)
        return .result()
    }
}

/// A tap on the widget's readings: new ones. iOS redraws the widget when it's done.
struct RefreshReadings: AppIntent {
    static let title: LocalizedStringResource = "Refresh the van's readings"
    static let authenticationPolicy: IntentAuthenticationPolicy = .alwaysAllowed
    static let isDiscoverable = false
    static var allowedExecutionTargets: IntentExecutionTargets { .main }

    @Dependency private var juno: WidgetActions

    func perform() async throws -> some IntentResult {
        await juno.refresh()
        return .result()
    }
}

/// The widget's fan button. Only off: nothing on the widget can start the fan.
struct TurnFanOff: AppIntent {
    static let title: LocalizedStringResource = "Turn the roof fan off"
    /// With the phone locked too, as when driving.
    static let authenticationPolicy: IntentAuthenticationPolicy = .alwaysAllowed
    static let isDiscoverable = false
    static var allowedExecutionTargets: IntentExecutionTargets { .main }

    @Dependency private var juno: WidgetActions

    func perform() async throws -> some IntentResult {
        await juno.fanOff()
        return .result()
    }
}

/// What the buttons do. Juno fills it in as it launches.
final class WidgetActions: Sendable {
    let level: @Sendable (Bool) async -> Void
    let refresh: @Sendable () async -> Void
    let fanOff: @Sendable () async -> Void
    init(
        level: @escaping @Sendable (Bool) async -> Void, refresh: @escaping @Sendable () async -> Void,
        fanOff: @escaping @Sendable () async -> Void
    ) {
        self.level = level
        self.refresh = refresh
        self.fanOff = fanOff
    }
}

/// What the widget draws when iOS asks for it, without Juno: kept in the App Group.
struct WidgetState: Codable, Equatable {
    enum Leveling: Codable, Equatable {
        case off
        case on(since: Date)
        case failed(at: Date)  // the hub didn't answer
    }
    struct Reading: Codable, Equatable {
        var value: Double
        var at: Date
        var level: String?  // the hub's: "good", "low", "critical"
    }

    var leveling: Leveling = .off
    var fan = FanOffButton()
    var battery: Reading?  // %
    var amps: Reading?  // + charging
    var inside: Reading?  // °, in the heater's unit
    var solar: Reading?  // W

    var oldest: Date? { [battery?.at, inside?.at, solar?.at, fan.readAt].compactMap(\.self).min() }

    /// The hub ends leveling by then (docs/MESSAGES.md, "Leveling"), even if Juno isn't there to hear it.
    private static let levelingAtMost: TimeInterval = 30 * 60
    private static let showsFailureFor: TimeInterval = 60

    /// When leveling's button goes back to "Level" without Juno's help.
    var settles: Date? {
        switch leveling {
        case .off: nil
        case .on(let since): since + Self.levelingAtMost
        case .failed(let at): at + Self.showsFailureFor
        }
    }

    private static let key = "widget"
    private static var store: UserDefaults? { UserDefaults(suiteName: "group.com.justinwallace.juno") }

    static func load() -> WidgetState {
        store?.data(forKey: key).flatMap { try? JSONDecoder().decode(WidgetState.self, from: $0) } ?? WidgetState()
    }
    /// Only Juno writes, on the main actor.
    @MainActor static func update(_ change: (inout WidgetState) -> Void) {
        let before = load()
        var state = before
        change(&state)
        if state != before { store?.set(try? JSONEncoder().encode(state), forKey: key) }
    }
}
