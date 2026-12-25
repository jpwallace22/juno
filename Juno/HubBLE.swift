import CoreBluetooth
import Foundation
import Observation
#if canImport(JunoKit)
import JunoKit
#endif

/// Juno's Bluetooth link to the hub in the van (docs/MESSAGES.md, "Over Bluetooth"): finds the hub's Juno service,
/// signs in with the app token, and turns what the hub sends into the same messages the server sends
/// (`ServerMessage`), so the rest of Juno handles both alike. Commands go back the same way.
@Observable
final class HubBLE: NSObject {
    enum State: Equatable { case off, searching, connecting, signedIn }
    private(set) var state: State = .off
    /// When the hub last sent anything (a snapshot every 5 s while signed in).
    private(set) var lastHeard: Date?

    @ObservationIgnored var onMessage: ((ServerMessage) -> Void)?
    /// This phone's install of Juno (Notifications), sent in hello so the hub can tell the server which
    /// phone showed a problem itself.
    @ObservationIgnored var install: String?

    @ObservationIgnored private var central: CBCentralManager?
    @ObservationIgnored private var hub: CBPeripheral?
    @ObservationIgnored private var rx: CBCharacteristic?
    @ObservationIgnored private var reassembler = HubFraming.Reassembler()
    @ObservationIgnored private var nextNumber: UInt8 = 0
    @ObservationIgnored private var wanted = false
    @ObservationIgnored private var live = HubLive()

    private let client: String  // "phone" or "watch": how the hub names this connection
    private let serviceID = CBUUID(string: HubService.service)
    private let rxID = CBUUID(string: HubService.rx)
    private let txID = CBUUID(string: HubService.tx)

    init(client: String = "phone") {
        self.client = client
        super.init()
    }

    func start() {
        wanted = true
        // State restoration: iOS keeps the link to the hub for Juno in the background and relaunches it for
        // the hub's messages (the Bluetooth backup for notifications, docs/NOTIFICATIONS.md).
        if central == nil {
            central = CBCentralManager(
                delegate: self, queue: .main,
                options: [CBCentralManagerOptionRestoreIdentifierKey: "juno.hub"])
        } else {
            scan()
        }
    }

    func stop() {
        wanted = false
        central?.stopScan()
        if let hub { central?.cancelPeripheralConnection(hub) }
        hub = nil
        rx = nil
        live.lost()
        state = .off
    }

    /// Sends a heater command; false if not signed in.
    @discardableResult
    func send(_ command: Velit.Command) -> Bool {
        guard state == .signedIn, let data = try? command.remote.message(id: UUID().uuidString) else { return false }
        write(data)
        return true
    }

    /// Sends a fan command; false if not signed in.
    func send(_ command: RemoteFanCommand, id: String) -> Bool {
        guard state == .signedIn, let data = try? command.message(id: id) else { return false }
        write(data)
        return true
    }

    /// Snapshots every 5 s while Juno is on screen; off in the background (only problems matter there).
    /// Remembered when not signed in, and for later sign-ins.
    func setLive(_ on: Bool) {
        if let message = live.set(on) { write(message) }
    }

    /// Tells the hub this phone showed a problem episode itself.
    func sendTold(episode: Int) {
        guard state == .signedIn else { return }
        write(HubMessage.told(episode: episode))
    }

    /// Edits the hub's settings; false if not signed in.
    @discardableResult
    func sendSettings(_ fields: [String: Any]) -> Bool {
        guard state == .signedIn else { return false }
        var msg: [String: Any] = fields
        msg["t"] = "settings"
        guard let data = try? JSONSerialization.data(withJSONObject: msg) else { return false }
        write(data)
        return true
    }

    private func scan() {
        guard wanted, central?.state == .poweredOn, hub == nil else { return }
        state = .searching
        central?.scanForPeripherals(withServices: [serviceID])
    }

    private func write(_ message: Data) {
        guard let hub, let rx else { return }
        let maxChunk = hub.maximumWriteValueLength(for: .withResponse)
        for chunk in HubFraming.split(number: nextNumber, message: message, maxChunk: maxChunk) {
            hub.writeValue(chunk, for: rx, type: .withResponse)
        }
        nextNumber &+= 1
    }

    private func lost() {
        hub = nil
        rx = nil
        reassembler = HubFraming.Reassembler()
        live.lost()
        state = .off
        scan()  // and try again, if still wanted
    }
}

extension HubBLE: CBCentralManagerDelegate, CBPeripheralDelegate {
    /// Relaunched by iOS for the hub (state restoration): pick the link back up.
    func centralManager(_ central: CBCentralManager, willRestoreState dict: [String: Any]) {
        guard let p = (dict[CBCentralManagerRestoredStatePeripheralsKey] as? [CBPeripheral])?.first else { return }
        wanted = true
        hub = p
        p.delegate = self
        if p.state == .connected {
            state = .connecting
            p.discoverServices([serviceID])
        } else {
            central.connect(p)
        }
    }

    func centralManagerDidUpdateState(_ central: CBCentralManager) {
        if central.state == .poweredOn { return scan() }
        live.lost()
        state = .off
    }

    func centralManager(
        _ central: CBCentralManager, didDiscover p: CBPeripheral,
        advertisementData: [String: Any], rssi: NSNumber
    ) {
        guard hub == nil else { return }
        central.stopScan()
        hub = p
        p.delegate = self
        state = .connecting
        central.connect(p)
    }

    func centralManager(_ central: CBCentralManager, didConnect p: CBPeripheral) {
        p.discoverServices([serviceID])
    }

    func centralManager(_ central: CBCentralManager, didFailToConnect p: CBPeripheral, error: Error?) { lost() }
    func centralManager(_ central: CBCentralManager, didDisconnectPeripheral p: CBPeripheral, error: Error?) { lost() }

    func peripheral(_ p: CBPeripheral, didDiscoverServices error: Error?) {
        guard let s = p.services?.first(where: { $0.uuid == serviceID }) else {
            return central?.cancelPeripheralConnection(p) ?? ()
        }
        p.discoverCharacteristics([rxID, txID], for: s)
    }

    func peripheral(_ p: CBPeripheral, didDiscoverCharacteristicsFor s: CBService, error: Error?) {
        rx = s.characteristics?.first { $0.uuid == rxID }
        guard rx != nil, let tx = s.characteristics?.first(where: { $0.uuid == txID }) else {
            return central?.cancelPeripheralConnection(p) ?? ()
        }
        p.setNotifyValue(true, for: tx)
    }

    func peripheral(_ p: CBPeripheral, didUpdateNotificationStateFor c: CBCharacteristic, error: Error?) {
        guard c.uuid == txID, c.isNotifying else { return }
        write(
            HubMessage.hello(
                token: Secrets.serverAppToken, client: client,
                app: Bundle.main.infoDictionary?["CFBundleShortVersionString"] as? String ?? "?",
                install: install))
    }

    func peripheral(_ p: CBPeripheral, didUpdateValueFor c: CBCharacteristic, error: Error?) {
        guard c.uuid == txID, let chunk = c.value, let message = reassembler.add(chunk) else { return }
        lastHeard = .now
        if HubMessage.type(of: message) == "welcome" {
            state = .signedIn
            if let off = live.welcomed() { write(off) }
        }
        onMessage?(ServerMessage.decode(message))
    }
}
