import CoreBluetooth
import Foundation
import os
#if canImport(JunoKit)
import JunoKit
#endif
import WatchKit

/// Keeps the complication current while the watch app isn't open.
///
/// - Background App Refresh (about 4 an hour while the complication is on the active face):
///   reconnect to the known battery, read it once, disconnect. Supported since watchOS 8.
/// - Arrival: after a refresh can't reach the battery, a background scan for its FFE0 service
///   is left running (watchOS 9+, Series 6+). When the battery is seen again, read it straight away.
/// Unified logging: view live in Console.app (filter subsystem `com.justinwallace.juno`) or pull
/// history with `log collect`. `.notice` level so entries are kept on the device for later.
let backgroundLog = Logger(subsystem: "com.justinwallace.juno", category: "background")

final class BatteryBackground: NSObject {
    static let shared = BatteryBackground()
    static let refreshInterval: TimeInterval = 15 * 60
    private static let readTimeout: TimeInterval = 8
    private static let service = CBUUID(string: "FFE0")

    private var central: CBCentralManager!
    private var peripheral: CBPeripheral?
    private var writeChar: CBCharacteristic?
    private var assembler = Redodo.FrameAssembler()
    private var completion: (() -> Void)?
    private var timeout: DispatchWorkItem?
    private var waitingForPower = false
    private var armed = false
    /// Increments per read so a timer left over from an earlier read can't end a later one.
    private var attempt = 0

    private override init() {
        super.init()
        central = CBCentralManager(delegate: self, queue: .main)
    }

    /// Set by VanBLE the first time the watch finds the battery in the foreground.
    private var batteryID: UUID? {
        UserDefaults.standard.string(forKey: "batteryPeripheralID").flatMap(UUID.init)
    }

    static func scheduleRefresh(after interval: TimeInterval = refreshInterval) {
        WKApplication.shared().scheduleBackgroundRefresh(withPreferredDate: .now + interval, userInfo: nil) { _ in }
    }

    // MARK: Foreground hand-off

    /// The app is open: VanBLE owns the battery connection.
    func appBecameActive() {
        disarm()
        if completion != nil {
            backgroundLog.notice("app opened; background read abandoned")
            finish(found: nil)
        }
    }

    /// The app closed. If the battery wasn't reachable just now, start listening for its return.
    func appWentToBackground(batterySeen: Date?) {
        Self.scheduleRefresh()
        let recentlySeen = batterySeen.map { Date.now.timeIntervalSince($0) < 120 } ?? false
        backgroundLog.notice("app closed; battery seen recently: \(recentlySeen, privacy: .public)")
        if !recentlySeen { arm() }
    }

    // MARK: Read once

    /// Connects to the known battery, reads it, records a snapshot and disconnects.
    /// Always calls `done`, after at most `readTimeout` seconds.
    func readOnce(done: @escaping () -> Void) {
        guard !VanBLE.isSimulator, WKApplication.shared().applicationState != .active else { return done() }
        finish(found: nil)   // clear any earlier attempt
        completion = done
        attempt += 1
        let mine = attempt
        let work = DispatchWorkItem { [weak self] in
            guard let self, attempt == mine, completion != nil else { return }
            backgroundLog.notice("read timed out")
            finish(found: false)
        }
        timeout = work
        DispatchQueue.main.asyncAfter(deadline: .now() + Self.readTimeout, execute: work)
        if central.state == .poweredOn { begin() } else { waitingForPower = true }
    }

    private func begin() {
        guard let id = batteryID, let p = central.retrievePeripherals(withIdentifiers: [id]).first else {
            backgroundLog.notice("no known battery yet (open Juno at the van once)")
            return finish(found: false)
        }
        disarm()
        peripheral = p
        p.delegate = self
        assembler = .init()
        central.connect(p)   // completes only if the battery is advertising nearby
    }

    /// `found`: true = got a reading, false = battery unreachable (listen for its return), nil = just reset.
    private func finish(found: Bool?) {
        timeout?.cancel(); timeout = nil
        waitingForPower = false
        if let p = peripheral { central.cancelPeripheralConnection(p) }
        peripheral = nil
        writeChar = nil
        if found == false {
            let misses = SnapshotStore.recordMiss()
            backgroundLog.notice("battery not reached (\(misses, privacy: .public) in a row)")
            arm()
        }
        let done = completion
        completion = nil
        done?()
    }

    // MARK: Arrival detection

    private func arm() {
        guard !armed, central.state == .poweredOn, batteryID != nil else { return }
        armed = true
        backgroundLog.notice("listening for the battery's return")
        central.scanForPeripherals(withServices: [Self.service], options: nil)
    }

    private func disarm() {
        guard armed else { return }
        armed = false
        if central.state == .poweredOn { central.stopScan() }
    }
}

extension BatteryBackground: CBCentralManagerDelegate {
    func centralManagerDidUpdateState(_ central: CBCentralManager) {
        guard central.state == .poweredOn else { armed = false; return }
        if waitingForPower { waitingForPower = false; begin() }
    }

    func centralManager(_ central: CBCentralManager, didDiscover p: CBPeripheral,
                        advertisementData: [String: Any], rssi: NSNumber) {
        // The heater advertises the same service; only the battery matters here.
        guard armed, p.identifier == batteryID, completion == nil else { return }
        disarm()
        backgroundLog.notice("arrival: battery seen again")
        // Back at the van. Read now; also ask for a prompt refresh in case this wake is too short.
        Self.scheduleRefresh(after: 60)
        readOnce { }
    }

    func centralManager(_ central: CBCentralManager, didConnect p: CBPeripheral) {
        p.discoverServices([Self.service])
    }

    func centralManager(_ central: CBCentralManager, didFailToConnect p: CBPeripheral, error: Error?) {
        if p == peripheral { finish(found: false) }
    }
}

extension BatteryBackground: CBPeripheralDelegate {
    func peripheral(_ p: CBPeripheral, didDiscoverServices error: Error?) {
        guard let s = p.services?.first(where: { $0.uuid == Self.service }) else { return finish(found: false) }
        p.discoverCharacteristics([CBUUID(string: "FFE1"), CBUUID(string: "FFE2")], for: s)
    }

    func peripheral(_ p: CBPeripheral, didDiscoverCharacteristicsFor s: CBService, error: Error?) {
        for c in s.characteristics ?? [] {
            if c.uuid == CBUUID(string: "FFE2") { writeChar = c }
            if c.uuid == CBUUID(string: "FFE1") { p.setNotifyValue(true, for: c) }
        }
    }

    func peripheral(_ p: CBPeripheral, didUpdateNotificationStateFor c: CBCharacteristic, error: Error?) {
        guard c.isNotifying, let w = writeChar else { return }
        p.writeValue(Data(Redodo.pollCommand), for: w,
                     type: w.properties.contains(.writeWithoutResponse) ? .withoutResponse : .withResponse)
    }

    func peripheral(_ p: CBPeripheral, didUpdateValueFor c: CBCharacteristic, error: Error?) {
        guard let data = c.value, let frame = assembler.append([UInt8](data)),
              let r = Redodo.parse(frame) else { return }
        SnapshotStore.record(percent: r.socPercent, amps: r.amps)
        backgroundLog.notice("battery read: \(r.socPercent, privacy: .public)% \(r.amps, format: .fixed(precision: 1), privacy: .public) A")
        finish(found: true)
    }
}
