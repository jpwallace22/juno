import ActivityKit
import AppIntents
import Foundation

// What Juno and its widgets share about leveling (docs/MESSAGES.md, "Leveling"). iOS runs the button in Juno, which has the
// Bluetooth link; the widget only draws.

/// The Live Activity: in CarPlay, on the Lock Screen and at the top of the screen. While one is up, leveling is on.
struct LevelingAttributes: ActivityAttributes {
    struct ContentState: Codable, Hashable {
        var reading: HubLeveling?  // the hub's, as it came; nil before the first
        var at: Date
    }
    var id: String
    var started: Date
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

/// What the buttons do. Juno fills it in as it launches.
final class WidgetActions: Sendable {
    let level: @Sendable (Bool) async -> Void
    init(level: @escaping @Sendable (Bool) async -> Void) { self.level = level }
}

/// What the widget needs to know when iOS draws it, without Juno: kept in the App Group.
struct WidgetState: Codable, Equatable {
    enum Leveling: Codable, Equatable {
        case off
        case on(since: Date)
        case failed  // the hub didn't answer
    }
    var leveling: Leveling = .off

    /// The hub ends it by then (docs/MESSAGES.md, "Leveling"), even if Juno isn't there to hear it.
    static let levelingAtMost: TimeInterval = 30 * 60

    private static let key = "widget"
    private static var store: UserDefaults? { UserDefaults(suiteName: "group.com.justinwallace.juno") }

    static func load() -> WidgetState {
        store?.data(forKey: key).flatMap { try? JSONDecoder().decode(WidgetState.self, from: $0) } ?? WidgetState()
    }
    func save() { Self.store?.set(try? JSONEncoder().encode(self), forKey: Self.key) }
}
