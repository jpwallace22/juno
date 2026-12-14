import CoreBluetooth
import Foundation
import Observation
#if canImport(JunoKit)
import JunoKit
#endif

/// Juno's Bluetooth link to the hub in the van (docs/HUB-FIRST.md §3): finds the hub's Juno service,
/// signs in with the app token, and turns what the hub sends into the same messages the server sends
/// (`ServerMessage`), so the rest of Juno handles both alike. Commands go back the same way.
@Observable
final class HubBLE: NSObject {
    enum State: Equatable { case off, searching, connecting, signedIn }
    private(set) var state: State = .off
    /// When the hub last sent anything (a snapshot every 5 s while signed in).
    private(set) var lastHeard: Date?

    @ObservationIgnored var onMessage: ((ServerMessage) -> Void)?

    @ObservationIgnored private var central: CBCentralManager?
    @ObservationIgnored private var hub: CBPeripheral?
    @ObservationIgnored private var rx: CBCharacteristic?
    @ObservationIgnored private var reassembler = HubFraming.Reassembler()
    @ObservationIgnored private var nextNumber: UInt8 = 0
    @ObservationIgnored private var wanted = false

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
        if central == nil { central = CBCentralManager(delegate: self, queue: .main) }
        else { scan() }
    }

    func stop() {
        wanted = false
        central?.stopScan()
        if let hub { central?.cancelPeripheralConnection(hub) }
        hub = nil
        rx = nil
        state = .off
    }

    /// Sends a heater command; false if not signed in.
    @discardableResult
    func send(_ command: Velit.Command) -> Bool {
        guard state == .signedIn, let data = try? command.remote.message(id: UUID().uuidString) else { return false }
        write(data)
        return true
    }

    /// Edits the hub's settings; false if not signed in.
    @discardableResult
    func sendSettings(_ fields: [String: Double]) -> Bool {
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
        state = .off
        scan()  // and try again, if still wanted
    }
}

extension HubBLE: CBCentralManagerDelegate, CBPeripheralDelegate {
    func centralManagerDidUpdateState(_ central: CBCentralManager) {
        if central.state == .poweredOn { scan() } else { state = .off }
    }

    func centralManager(_ central: CBCentralManager, didDiscover p: CBPeripheral,
                        advertisementData: [String: Any], rssi: NSNumber) {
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
        guard let s = p.services?.first(where: { $0.uuid == serviceID }) else { return central?.cancelPeripheralConnection(p) ?? () }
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
        write(HubMessage.hello(token: Secrets.serverAppToken, client: client,
                               app: Bundle.main.infoDictionary?["CFBundleShortVersionString"] as? String ?? "?"))
    }

    func peripheral(_ p: CBPeripheral, didUpdateValueFor c: CBCharacteristic, error: Error?) {
        guard c.uuid == txID, let chunk = c.value, let message = reassembler.add(chunk) else { return }
        lastHeard = .now
        if HubMessage.type(of: message) == "welcome" { state = .signedIn }
        onMessage?(ServerMessage.decode(message))
    }
}
