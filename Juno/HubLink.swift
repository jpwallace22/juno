import Foundation
import Observation
#if canImport(JunoKit)
import JunoKit
#endif

/// How Juno reaches the hub: Bluetooth in the van, the server away from it. `HubSession` (JunoKit) decides.
@Observable
final class HubLink {
    let bluetooth = HubBLE()
    private var hub = HubSession()
    /// Juno is on screen. In the background Bluetooth alone stays.
    @ObservationIgnored private var active = false

    /// Juno launched, perhaps by iOS in the background: pick the Bluetooth link up again, without snapshots until it's on screen.
    func launched() {
        bluetooth.setLive(false)
        bluetooth.start()
    }

    /// Juno on screen. Coming back from Notification Center isn't a new start: what's connected stays.
    func foreground() {
        if !active {
            Log.info("app: opened")
            hub = HubSession()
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
        let before = hub.choice.way
        hub.update(bluetooth: bluetooth.way, server: remote.way, answers: remote.live)
        if hub.choice.way != before { Log.info("way to the hub: \(label)") }
        remote.setLive(hub.choice.wantsServer())
    }

    /// The hub's answer to a command arrived.
    func answered(_ id: String) { hub.answered(id) }

    /// A command, by the one way that's up: never both, and never later. If the hub is lost it fails at once.
    func send(_ command: any HubCommand, id: String, viaServer remote: RemoteVan) {
        let made = Ticks.now(), what = command.logged
        update(remote)
        switch hub.route() {
        case .bluetooth where bluetooth.send(command, id: id, made: made):
            Log.info(CommandLog.line(id, "\(what) sent over Bluetooth"))
        case .server where remote.send(command, id: id, made: made):
            hub.sentToServer(id)
            Log.info(CommandLog.line(id, "\(what) sent to the server"))
        case .server:
            Log.info(CommandLog.line(id, "\(what) sent to the server, without the live view"))
            remote.press(command, id: id, made: made)
        case .bluetooth, nil:
            Log.warn(CommandLog.line(id, "\(what) not sent: the hub can't be reached"))
            remote.onAck?(
                .init(id: id, ok: false, why: remote.live ? "van-offline" : "no-connection", heater: nil, lastSeen: nil)
            )
        }
    }

    /// A settings change, by whichever way is up (the server merges it into the hub's copy away).
    func sendSettings(_ fields: [String: Any], viaServer remote: RemoteVan) {
        if hub.choice.way == .bluetooth, bluetooth.sendSettings(fields) { return }
        remote.putSettings(fields)
    }

    var label: String {
        switch hub.choice.way {
        case .searching: "Looking for the hub"
        case .bluetooth: "Via Bluetooth"
        case .server: "Via the server"
        }
    }
}
