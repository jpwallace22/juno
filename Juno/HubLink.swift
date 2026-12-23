import Foundation
import Observation
#if canImport(JunoKit)
import JunoKit
#endif

/// How Juno reaches the hub: Bluetooth in the van, the server away from it.
@Observable
final class HubLink {
    enum Way: Equatable { case searching, bluetooth, server }

    private(set) var way: Way = .searching

    let bluetooth = HubBLE()
    @ObservationIgnored private var searchingSince = Date.now

    /// No hub over Bluetooth this soon after starting: use the server.
    private static let findWithin: TimeInterval = 5
    /// Nothing from the hub over Bluetooth for this long: use the server until it's back.
    private static let lostAfter: TimeInterval = 10

    func start() {
        searchingSince = .now
        way = .searching
        bluetooth.start()
    }

    func stop() {
        bluetooth.stop()
        way = .searching
    }

    /// Juno in the background: the Bluetooth link stays (the notification backup) but stops snapshots.
    func background() { bluetooth.setLive(false) }
    /// Back on screen: snapshots again.
    func foreground() { bluetooth.setLive(true) }

    /// Called every couple of seconds: which way to read the van now. True if the server's live view
    /// is wanted.
    func update(now: Date = .now) -> Bool {
        let fresh = bluetooth.lastHeard.map { now.timeIntervalSince($0) < Self.lostAfter } ?? false
        if bluetooth.state == .signedIn && fresh {
            way = .bluetooth
        } else if way == .bluetooth || now.timeIntervalSince(searchingSince) >= Self.findWithin {
            way = .server
        }
        return way == .server
    }

    /// A heater command, by whichever way is up.
    func send(_ command: Velit.Command, viaServer remote: RemoteVan) {
        if way == .bluetooth, bluetooth.send(command) { return }
        remote.send(command)
    }

    /// A fan command, the same way.
    func send(_ command: RemoteFanCommand, id: String, viaServer remote: RemoteVan) {
        if way == .bluetooth, bluetooth.send(command, id: id) { return }
        remote.send(try? command.message(id: id))
    }

    /// A settings change, by whichever way is up (the server merges it into the hub's copy away).
    func sendSettings(_ fields: [String: Any], viaServer remote: RemoteVan) {
        if way == .bluetooth, bluetooth.sendSettings(fields) { return }
        remote.putSettings(fields)
    }

    var label: String {
        switch way {
        case .searching: "Looking for the hub"
        case .bluetooth: "Via Bluetooth"
        case .server: "Via the server"
        }
    }
}
