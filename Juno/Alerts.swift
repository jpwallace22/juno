import Foundation
import Observation
#if canImport(JunoKit)
import JunoKit
#endif

/// The hub's alerts (heater on/off, battery low, fridge warm, …) as Juno shows them, with unread tracking.
@Observable
final class Alerts {
    struct Item: Identifiable, Equatable {
        var id: String          // boot + per-boot id
        var date: Date
        var level: Level
        var rule: String
        var text: String
    }
    enum Level { case info, warning, urgent }

    /// Newest first, with false "silent" alerts removed (see `LocalPresence`).
    private(set) var items: [Item] = []
    private(set) var unread = 0
    var unreadUrgent: Bool { items.prefix(unread).contains { $0.level == .urgent } }

    @ObservationIgnored private var raw: [ServerMessage.HubEvent] = []
    @ObservationIgnored let presence = LocalPresence()
    private static let readKey = "alerts.readUpTo"
    private static let clearedKey = "alerts.clearedUpTo"
    /// Read and cleared are the hub's (its settings `alertsReadAt` / `alertsClearedAt`), so the phone,
    /// the watch and the hub agree. Kept here too, as the last copy seen, for when nothing is reachable.
    private var readUpTo = UserDefaults.standard.double(forKey: Alerts.readKey)
    private var clearedUpTo = UserDefaults.standard.double(forKey: Alerts.clearedKey)
    /// Sends a change to the hub's settings (set by the app: Bluetooth in the van, the server away).
    @ObservationIgnored var sendToHub: (([String: Double]) -> Void)?
    private static let keep = 200

    /// The newest time already held, so the next fetch only asks for newer ones.
    var newestAt: Double? { raw.map(\.at).max() }

    func add(_ events: [ServerMessage.HubEvent]) {
        var known = Set(raw.map { "\($0.boot)-\($0.id)" })
        for e in events where known.insert("\(e.boot)-\(e.id)").inserted { raw.append(e) }
        raw.sort { $0.at < $1.at }
        if raw.count > Self.keep { raw.removeFirst(raw.count - Self.keep) }
        rebuild()
    }

    /// Hides every alert so far (everywhere: it's the hub's setting; the server keeps them). New ones
    /// appear as usual.
    func clear() {
        guard let newest = raw.map(\.at).max() else { return }
        set(read: newest, cleared: newest)
        sendToHub?(["alertsReadAt": newest, "alertsClearedAt": newest])
    }

    func markRead() {
        guard let newest = items.first?.date.timeIntervalSince1970, newest > readUpTo else { return }
        set(read: newest, cleared: clearedUpTo)
        sendToHub?(["alertsReadAt": newest])
    }

    /// The hub's read state arrived (its settings): it's the source.
    func apply(_ s: HubSettings) {
        if s.alertsReadAt == nil, s.alertsClearedAt == nil, readUpTo > 0 || clearedUpTo > 0 {
            // The hub has none yet (read state used to live on the phone): give it this phone's, once.
            sendToHub?(["alertsReadAt": readUpTo, "alertsClearedAt": clearedUpTo])
            return
        }
        set(read: s.alertsReadAt ?? 0, cleared: s.alertsClearedAt ?? 0)
    }

    private func set(read: Double, cleared: Double) {
        readUpTo = read
        clearedUpTo = cleared
        UserDefaults.standard.set(read, forKey: Self.readKey)
        UserDefaults.standard.set(cleared, forKey: Self.clearedKey)
        rebuild()
    }

    private func rebuild() {
        // A "silent" alert for the battery or heater while this phone itself held that device isn't
        // real: the hub can't hear a device the phone is connected to. Drop it and its "back".
        var out: [Item] = []
        var hidden: Set<String> = []
        for e in raw {
            let date = Date(timeIntervalSince1970: e.at)
            if let device = Self.heldDevice(e.rule) {
                if e.text.hasSuffix(" back") {
                    if hidden.remove(e.rule) != nil { continue }
                } else if presence.held(device, at: date) {
                    hidden.insert(e.rule)
                    continue
                }
            }
            if e.at <= clearedUpTo { continue }
            let level: Level = e.lvl == "urgent" ? .urgent : e.lvl == "warning" ? .warning : .info
            out.append(Item(id: "\(e.boot)-\(e.id)", date: date, level: level, rule: e.rule, text: e.text))
        }
        items = out.reversed()
        unread = items.prefix { $0.date.timeIntervalSince1970 > readUpTo }.count
    }

    private static func heldDevice(_ rule: String) -> VanBLE.Device? {
        switch rule {
        case "silent-battery": .battery
        case "silent-heater": .heater
        default: nil
        }
    }

    // MARK: Demo

    static func demo() -> Alerts {
        let a = Alerts()
        let now = Date.now.timeIntervalSince1970
        a.add([
            .init(boot: "d", id: 1, at: now - 26 * 3600, lvl: "info", rule: "hub-restart", text: "Hub restarted (power on)"),
            .init(boot: "d", id: 2, at: now - 5 * 3600, lvl: "info", rule: "heater-on", text: "Heater on (thermostat, set 67°F)"),
            .init(boot: "d", id: 3, at: now - 3 * 3600, lvl: "info", rule: "heater-off", text: "Heater off"),
            .init(boot: "d", id: 4, at: now - 40 * 60, lvl: "warning", rule: "fridge-warm", text: "Fridge warm: 41.2 °F for 30 min"),
        ])
        return a
    }
}

/// When this phone itself was connected to the battery and the heater (they take one connection at a
/// time, so the hub hears nothing from them then). Kept as time ranges for 30 days.
final class LocalPresence {
    private static let key = "presence.held"
    private static let joinWithin: TimeInterval = 120
    private static let keepFor: TimeInterval = 30 * 86_400
    private var ranges: [String: [[Double]]]
    private var lastSave = Date.distantPast

    init() {
        ranges = (UserDefaults.standard.dictionary(forKey: Self.key) as? [String: [[Double]]]) ?? [:]
    }

    /// Called whenever the phone hears the device over its own connection.
    func heard(_ d: VanBLE.Device, at date: Date = .now) {
        let t = date.timeIntervalSince1970
        var list = ranges[d.rawValue] ?? []
        if let last = list.last, last.count == 2, t - last[1] <= Self.joinWithin {
            list[list.count - 1][1] = t
        } else {
            list.append([t, t])
        }
        list.removeAll { $0[1] < t - Self.keepFor }
        ranges[d.rawValue] = list
        if date.timeIntervalSince(lastSave) > 30 {   // don't write to disk on every notification
            lastSave = date
            UserDefaults.standard.set(ranges, forKey: Self.key)
        }
    }

    /// Whether the phone held the device at that moment (the hub's "silent" alert fires 30 min in,
    /// so the whole half hour before it must be covered).
    func held(_ d: VanBLE.Device, at date: Date) -> Bool {
        let t = date.timeIntervalSince1970
        return (ranges[d.rawValue] ?? []).contains { $0[0] <= t - 25 * 60 && t <= $0[1] + Self.joinWithin }
    }
}
