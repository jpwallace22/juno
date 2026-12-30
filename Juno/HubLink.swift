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
        remote.setLive(hub.choice.wantsServer)
    }

    /// A command, by the one way that's up: never both, and never later. If the hub is lost it fails at once.
    /// `made`: when it was tapped, by `Ticks`.
    func send(_ command: any HubCommand, id: String, made: Int64, viaServer remote: RemoteVan) {
        let what = command.logged
        update(remote)
        switch hub.route() {
        case .bluetooth where bluetooth.send(command, id: id, made: made):
            Log.info(CommandLog.line(id, "\(what) sent over Bluetooth"))
        case .server where remote.send(command, id: id, made: made):
            Log.info(CommandLog.line(id, "\(what) sent to the server"))
        case .server:
            Log.info(CommandLog.line(id, "\(what) sent to the server, without the live view"))
            remote.press(command, id: id, made: made)
        case .bluetooth, nil:
            Log.warn(CommandLog.line(id, "\(what) not sent: the hub can't be reached"))
            remote.onRefused?(.init(id: id, why: remote.live ? "van-offline" : "no-connection"))
        }
    }

    // MARK: Juno in the background, and Siri

    private static let bluetoothWithin: Duration = .seconds(3)
    /// The fan has never taken 10 s, or the heater. iOS gives about 30 s in all.
    private static let endsWithin: Duration = .seconds(15)
    /// The last snapshot heard, by either way, and when the hub wrote it.
    @ObservationIgnored private var last: (snapshot: VanSnapshot, at: Date)?
    /// Presses somebody is waiting for.
    @ObservationIgnored private var watched: [String: PressWatch] = [:]

    func heard(_ s: VanSnapshot, at: Date, written: Int64?) {
        // A hub that doesn't know the time says 1970.
        let at = at.timeIntervalSince1970 > 1e9 ? at : .now
        if last.map({ at >= $0.at }) ?? true { last = (s, at) }
        for id in watched.keys { watched[id]?.apply(s.presses, written: written) }
    }

    func refused(_ r: PressRefused) {
        for id in watched.keys { watched[id]?.refused(r) }
    }

    /// Signed in to the hub over Bluetooth, or it isn't near.
    @MainActor
    func findBluetooth() async -> Bool {
        bluetooth.start()
        return await wait(Self.bluetoothWithin) { bluetooth.state == .signedIn }
    }

    /// A command with Juno in the background: over Bluetooth if that's signed in, else through the server. Never both, and never later.
    @MainActor
    func sendFromBackground(
        _ command: any HubCommand, id: String, made: Int64, by who: String, viaServer remote: RemoteVan
    ) async -> (overBluetooth: Bool, refused: PressRefused?) {
        if bluetooth.send(command, id: id, made: made) {
            Log.info(CommandLog.line(id, "\(command.logged) sent over Bluetooth, from \(who)"))
            return (true, nil)
        }
        Log.info(CommandLog.line(id, "\(command.logged) sent to the server, from \(who)"))
        return (false, await remote.route.press(command, id: id, made: made, answerWithin: 10))
    }

    /// A press for Siri, and how it went. `before`: the van just before it, if that's known, so it can be put back. `after`: once it's
    /// done, as "done" doesn't say what it came to: the hub leaves out what the mode doesn't have, such as a speed in Auto.
    @MainActor
    func carryOut(
        _ command: any HubCommand, for device: PressWatch.Device, viaServer remote: RemoteVan
    ) async -> (answer: PressAnswer, before: VanSnapshot?, after: VanSnapshot?) {
        let id = UUID().uuidString
        if !active {
            // The server's copy of how it is, while looking for the hub.
            let copy = Task { @MainActor in if !heardWithin(60) { await remote.refresh() } }
            if await findBluetooth(), !heardWithin(60) {
                bluetooth.setLive(true)  // it answers with one at once
                await wait(.seconds(1)) { heardWithin(60) }
            }
            copy.cancel()
        }
        defer { if !active { bluetooth.setLive(false) } }
        let before = last.flatMap { Date.now.timeIntervalSince($0.at) < 20 * 60 ? $0.snapshot : nil }

        let made = Ticks.now()
        watched[id] = PressWatch(id: id, for: device, made: made)
        defer { watched[id] = nil }
        if active {
            Log.info(CommandLog.line(id, "asked by Siri"))
            send(command, id: id, made: made, viaServer: remote)
        } else if let r = await sendFromBackground(command, id: id, made: made, by: "Siri", viaServer: remote).refused {
            refused(r)
        }
        let deadline = ContinuousClock.now + Self.endsWithin
        while watched[id]?.answer == nil, ContinuousClock.now < deadline {
            // Over Bluetooth and the live view the hub says it by itself.
            let alone = bluetooth.state != .signedIn && !remote.live
            if alone { await remote.refresh() }
            try? await Task.sleep(for: alone ? .seconds(1) : .milliseconds(50))
        }
        let answer = watched[id]?.answer ?? .init(.noAnswer)
        let line = CommandLog.line(
            id, "Siri was told: \(answer.outcome.rawValue)" + (answer.why.map { " (\($0))" } ?? ""))
        if answer.outcome == .done { Log.info(line) } else { Log.warn(line) }
        return (answer, before, answer.outcome == .done ? last?.snapshot : nil)
    }

    /// The van now, or the last that's known of it: over Bluetooth, else through the server. Nil: nothing is.
    @MainActor
    func reading(viaServer remote: RemoteVan) async -> (snapshot: VanSnapshot, at: Date)? {
        if !heardWithin(10) {
            if await findBluetooth() {
                bluetooth.setLive(true)
                await wait(.seconds(6)) { heardWithin(10) }
                if !active { bluetooth.setLive(false) }
            }
            if !heardWithin(10) { await remote.freshen() }
        }
        return last.map { ($0.snapshot, $0.at) }
    }

    /// Heard from the hub, and its word is no older than this.
    private func heardWithin(_ s: TimeInterval) -> Bool {
        last.map { Date.now.timeIntervalSince($0.at) < s } ?? false
    }

    @MainActor
    @discardableResult
    private func wait(_ most: Duration, until done: () -> Bool) async -> Bool {
        let deadline = ContinuousClock.now + most
        while !done(), ContinuousClock.now < deadline { try? await Task.sleep(for: .milliseconds(50)) }
        return done()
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
