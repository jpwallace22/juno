import CoreBluetooth
import Foundation
import WatchKit
#if canImport(JunoKit)
import JunoKit
#endif

/// Keeps the complication current while the watch app isn't open, from the hub (docs/MESSAGES.md,
/// "Glance"). It never connects to the battery: the battery takes one connection at a time, and that's
/// the hub's.
///
/// - Background App Refresh (about 4 an hour while the complication is on the active face): read the
///   hub's `glance` (34 bytes, no sign-in) over Bluetooth; if the hub isn't in range, ask the server's
///   `/snapshot`.
/// - Arrival: after a refresh can't reach the hub, a background scan for its Juno service is left
///   running. When the hub is seen again, read it straight away.
/// Logs: `Log` (`note` for the ordinary, `warn` for what shouldn't happen).
final class GlanceBackground: NSObject {
    static let shared = GlanceBackground()
    static let refreshInterval: TimeInterval = 15 * 60
    private static let hubKey = "hubPeripheralID"
    private static let underWayKey = "refreshUnderWay"
    private let service = CBUUID(string: HubService.service)
    private let glanceID = CBUUID(string: HubService.glance)

    private var central: CBCentralManager!
    private var peripheral: CBPeripheral?
    private var completion: (() -> Void)?
    private var time: RefreshTime?
    private var timer: DispatchWorkItem?
    private var asking: URLSessionDataTask?
    private var waitingForPower = false
    private var armed = false
    private var attempt = 0

    private override init() {
        super.init()
        if let was = UserDefaults.standard.string(forKey: Self.underWayKey) {
            Log.warn("background refresh didn't end: \(was)")  // killed, or the watch restarted, or Juno was installed
            underWay(nil)
        }
        central = CBCentralManager(delegate: self, queue: .main)
    }

    private var hubID: UUID? {
        get { UserDefaults.standard.string(forKey: Self.hubKey).flatMap(UUID.init) }
        set { UserDefaults.standard.set(newValue?.uuidString, forKey: Self.hubKey) }
    }

    /// Kept while a refresh is under way, so that one cut off is told of at the next launch.
    private func underWay(_ what: String?) {
        UserDefaults.standard.set(what, forKey: Self.underWayKey)
    }

    static func scheduleRefresh(after interval: TimeInterval = refreshInterval) {
        WKApplication.shared().scheduleBackgroundRefresh(withPreferredDate: .now + interval, userInfo: nil) { _ in }
    }

    // MARK: Foreground hand-off

    /// The app is open: it reads the hub itself.
    func appBecameActive() {
        disarm()
        if completion != nil {
            Log.note("app opened; background read abandoned")
            finish()
        }
    }

    /// The app closed. If the hub wasn't heard just now, listen for its return.
    func appWentToBackground(hubHeard: Date?) {
        Self.scheduleRefresh()
        let recent = hubHeard.map { Date.now.timeIntervalSince($0) < 120 } ?? false
        if !recent { arm() }
    }

    // MARK: Read once

    /// Reads the hub's glance (or the server's snapshot), records it for the complication, and calls
    /// `done` in time (`RefreshTime`), with a reading or without.
    func readOnce(done: @escaping () -> Void) {
        guard !Van.isSimulator, WKApplication.shared().applicationState != .active else { return done() }
        finish()
        completion = done
        attempt += 1
        time = RefreshTime()
        goOn()
        if central.state == .poweredOn { begin() } else { waitingForPower = true }
    }

    /// Does what's next, and comes back when that has had its time.
    private func goOn() {
        guard let step = time?.next() else { return }
        timer?.cancel()
        switch step {
        case .wait(let seconds):
            let started = (Date.now - (time?.spent() ?? 0)).formatted(date: .abbreviated, time: .standard)
            underWay("started \(started), waiting for \(time?.waitingFor ?? "nothing")")
            let work = DispatchWorkItem { [weak self] in self?.goOn() }
            timer = work
            // By the wall clock, as watchOS counts: the other one stands still while the watch sleeps.
            DispatchQueue.main.asyncAfter(wallDeadline: .now() + seconds, execute: work)
        case .askServer(let seconds):
            Log.note("hub not reached over Bluetooth; asking the server")
            fromServer(within: seconds)
            goOn()
        case .giveUp:
            Log.note("neither the hub nor the server answered in time")
            missed()
        }
    }

    private func hubFailed() {
        time?.hubFailed()
        goOn()
    }

    private func missed() {
        SnapshotStore.recordMiss()
        arm()
        finish()
    }

    /// watchOS is about to end the refresh: its own limit, in case ours didn't hold.
    func outOfTime() {
        guard completion != nil, let time else { return }
        Log.warn(
            String(format: "background refresh: watchOS ended it after %.1f s, ", time.spent())
                + "waiting for \(time.waitingFor)")
        missed()
    }

    private func begin() {
        disarm()
        if let id = hubID, let p = central.retrievePeripherals(withIdentifiers: [id]).first {
            connect(p)  // completes only if the hub is in range
        } else {
            central.scanForPeripherals(withServices: [service])  // first time: find it
        }
    }

    private func connect(_ p: CBPeripheral) {
        peripheral = p
        p.delegate = self
        central.connect(p)
    }

    private func record(_ g: HubGlance) {
        guard let b = g.battery else { return }
        SnapshotStore.record(percent: b.percent, amps: b.amps, level: b.level, at: .now - b.age)
        Log.note("glance: battery \(b.percent)%")
    }

    /// The hub was reached, but not read. With an `error`, the connection went: normal at the edge of its range.
    private func noGlance(_ why: String, _ error: Error?) {
        if let error {
            Log.note("hub: \(why) (\(error.localizedDescription))")
        } else {
            Log.warn("complication: read the hub, but \(why)")
        }
        hubFailed()
    }

    /// Away from the hub: the server's copy of the latest snapshot.
    private func fromServer(within seconds: TimeInterval) {
        if let p = peripheral { central.cancelPeripheralConnection(p) }
        central.stopScan()
        var r = ServerRoute.request("/snapshot?once")
        r.timeoutInterval = seconds
        let mine = attempt
        asking = URLSession.shared.dataTask(with: r) { [weak self] data, response, _ in
            DispatchQueue.main.async {
                guard let self, self.attempt == mine, self.completion != nil else { return }
                if let data, let s = try? JSONDecoder().decode(ServerSnapshot.self, from: data),
                    let b = s.snapshot?.battery, let at = s.at
                {
                    let readAt = VanSnapshot.readingDate(at: Date(timeIntervalSince1970: at), age: b.age) ?? .now
                    SnapshotStore.record(percent: b.soc, amps: b.a, level: b.level, at: readAt)
                    Log.note("server: battery \(b.soc)%")
                    self.arm()
                    self.finish()
                } else {
                    if let status = (response as? HTTPURLResponse)?.statusCode {
                        Log.warn("complication: the server's answer is no use (status \(status))")
                    } else {
                        Log.note("neither the hub nor the server answered")
                    }
                    self.missed()
                }
            }
        }
        asking?.resume()
    }

    private func finish() {
        timer?.cancel(); timer = nil
        asking?.cancel(); asking = nil
        time = nil
        underWay(nil)
        waitingForPower = false
        if let p = peripheral { central.cancelPeripheralConnection(p) }
        peripheral = nil
        let done = completion
        completion = nil
        done?()
    }

    // MARK: Arrival detection

    private func arm() {
        guard !armed, central.state == .poweredOn else { return }
        armed = true
        Log.note("listening for the hub's return")
        central.scanForPeripherals(withServices: [service])
    }

    private func disarm() {
        guard armed else { return }
        armed = false
        if central.state == .poweredOn { central.stopScan() }
    }
}

extension GlanceBackground: CBCentralManagerDelegate {
    func centralManagerDidUpdateState(_ central: CBCentralManager) {
        guard central.state == .poweredOn else { armed = false; return }
        if waitingForPower { waitingForPower = false; begin() }
    }

    func centralManager(
        _ central: CBCentralManager, didDiscover p: CBPeripheral,
        advertisementData: [String: Any], rssi: NSNumber
    ) {
        central.stopScan()
        hubID = p.identifier
        if completion != nil {
            connect(p)  // the first-time search during a read
        } else if armed {
            armed = false
            Log.note("arrival: hub seen again")
            Self.scheduleRefresh(after: 60)
            readOnce {}
        }
    }

    func centralManager(_ central: CBCentralManager, didConnect p: CBPeripheral) {
        p.discoverServices([service])
    }

    func centralManager(_ central: CBCentralManager, didFailToConnect p: CBPeripheral, error: Error?) {
        if p == peripheral, completion != nil { hubFailed() }
    }
}

extension GlanceBackground: CBPeripheralDelegate {
    func peripheral(_ p: CBPeripheral, didDiscoverServices error: Error?) {
        guard let s = p.services?.first(where: { $0.uuid == service }) else {
            return noGlance("its service isn't there", error)
        }
        p.discoverCharacteristics([glanceID], for: s)
    }

    func peripheral(_ p: CBPeripheral, didDiscoverCharacteristicsFor s: CBService, error: Error?) {
        guard let c = s.characteristics?.first(where: { $0.uuid == glanceID }) else {
            return noGlance("it has no glance", error)
        }
        p.readValue(for: c)
    }

    func peripheral(_ p: CBPeripheral, didUpdateValueFor c: CBCharacteristic, error: Error?) {
        guard c.uuid == glanceID, let data = c.value, let g = HubGlance(data) else {
            return noGlance("its glance can't be read", error)
        }
        record(g)
        finish()
    }
}
