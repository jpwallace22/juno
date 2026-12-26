import Foundation
import Observation
#if canImport(JunoKit)
import JunoKit
#endif

/// How Juno reaches the hub: Bluetooth in the van, the server away from it. `LinkChoice` (JunoKit) decides.
@Observable
final class HubLink {
    let bluetooth = HubBLE()
    private var choice = LinkChoice()
    /// Juno is on screen. In the background Bluetooth alone stays.
    @ObservationIgnored private var active = false

    /// Nothing from the hub over Bluetooth for this long: it's not usable, even if it looks connected.
    private static let lostAfter: TimeInterval = 10

    /// Juno launched, perhaps by iOS in the background: pick the Bluetooth link up again, without snapshots until it's on screen.
    func launched() {
        bluetooth.setLive(false)
        bluetooth.start()
    }

    /// Juno on screen. Coming back from Notification Center isn't a new start: what's connected stays.
    func foreground() {
        if !active {
            Log.info("app: opened")
            choice = LinkChoice()
        }
        active = true
        bluetooth.start()
        bluetooth.setLive(true)
    }

    /// Juno in the background: the Bluetooth link stays (the notification backup) but stops snapshots.
    func background() {
        if active { Log.info("app: closed") }
        active = false
        bluetooth.setLive(false)
    }

    /// Called when either connection changes, and every couple of seconds: picks the way, and opens or closes the
    /// server's live view to match.
    func update(_ remote: RemoteVan) {
        guard active else { return }
        let fresh = bluetooth.lastHeard.map { Date.now.timeIntervalSince($0) < Self.lostAfter } ?? false
        let before = choice.way
        choice.update(
            bluetooth: bluetooth.state == .signedIn && fresh, server: remote.live, hubOnServer: remote.reachesHub)
        if choice.way != before { Log.info("way to the hub: \(label)") }
        remote.setLive(choice.wantsServer())
    }

    /// The hub's answer to a command arrived.
    func answered(_ id: String) { choice.answered(id) }

    /// A heater command, by whichever way is up.
    func send(_ command: Velit.Command, id: String, viaServer remote: RemoteVan) {
        send(try? command.remote.message(id: id), id: id, what: command.remote.logged, viaServer: remote)
    }

    /// A fan command, the same way.
    func send(_ command: RemoteFanCommand, id: String, viaServer remote: RemoteVan) {
        send(try? command.message(id: id), id: id, what: command.logged, viaServer: remote)
    }

    /// One way only, never both: the other is tried when the first has no connection to send it on.
    private func send(_ message: Data?, id: String, what: String, viaServer remote: RemoteVan) {
        if choice.way == .bluetooth, sendOverBluetooth(message, id: id, what: what) { return }
        if remote.send(message, id: id) {
            choice.sentToServer(id)
            return Log.info(CommandLog.line(id, "\(what) sent to the server"))
        }
        if choice.way != .bluetooth, sendOverBluetooth(message, id: id, what: what) { return }
        Log.warn(CommandLog.line(id, "\(what) not sent: no connection to the hub or the server"))
    }

    private func sendOverBluetooth(_ message: Data?, id: String, what: String) -> Bool {
        guard bluetooth.send(command: message, id: id) else { return false }
        Log.info(CommandLog.line(id, "\(what) sent over Bluetooth"))
        return true
    }

    /// A settings change, by whichever way is up (the server merges it into the hub's copy away).
    func sendSettings(_ fields: [String: Any], viaServer remote: RemoteVan) {
        if choice.way == .bluetooth, bluetooth.sendSettings(fields) { return }
        remote.putSettings(fields)
    }

    var label: String {
        switch choice.way {
        case .searching: "Looking for the hub"
        case .bluetooth: "Via Bluetooth"
        case .server: "Via the server"
        }
    }
}
