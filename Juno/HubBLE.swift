import CoreBluetooth
import Foundation
import Observation
#if canImport(JunoKit)
import JunoKit
#endif

/// Juno's Bluetooth link to the hub in the van (docs/MESSAGES.md, "Over Bluetooth"): finds the hub's Juno service,
/// signs in (`BluetoothSignIn` in JunoKit), and turns what the hub sends into the same messages the server sends
/// (`ServerMessage`), so the rest of Juno handles both alike. Commands go back the same way.
@Observable
final class HubBLE: NSObject {
    enum State: Equatable { case off, searching, connecting, signedIn }
    private(set) var state: State = .off {
        didSet { if state != oldValue { onChange?() } }
    }
    /// When the hub last sent anything (a snapshot every 5 s while signed in).
    private(set) var lastHeard: Date?
    /// Since when it's been asked to: signed in, with Juno on screen.
    @ObservationIgnored private(set) var askedSince: Date?

    /// The way to the hub over Bluetooth.
    var way: HubSession.Way { state == .signedIn ? .init(.up, heard: lastHeard, asked: askedSince) : .init(.none) }

    /// When the hub wrote this list of presses, by `Ticks`.
    func written(_ r: PressReport?) -> Int64? { r.flatMap { clock.ours($0.up) } }

    @ObservationIgnored var onMessage: ((ServerMessage) -> Void)?
    /// Connected, lost, or heard again after a silence (HubLink and WatchHub pick the way).
    @ObservationIgnored var onChange: (() -> Void)?
    /// Leveling (Leveling.swift): the hub's messages about it, and how things stand, said at each sign-in. Only the phone has them.
    @ObservationIgnored var onLeveling: ((HubLeveling) -> Void)?
    @ObservationIgnored var levelingNow: (() -> Data)?
    /// The hub's short summary (docs/MESSAGES.md, "Glance"), after `readGlance`.
    @ObservationIgnored var onGlance: ((HubGlance) -> Void)?
    /// The coming days' weather, for the hub (VanWeather.swift): what it says at each sign-in, and that it had no room for one.
    @ObservationIgnored var onWelcome: ((HubWelcome) -> Void)?
    @ObservationIgnored var onWeatherRefused: (() -> Void)?
    /// This phone's install of Juno (Notifications), sent in hello so the hub can tell the server which
    /// phone showed a problem itself.
    @ObservationIgnored var install: String?

    @ObservationIgnored private var central: CBCentralManager?
    @ObservationIgnored private var hub: CBPeripheral?
    @ObservationIgnored private var rx: CBCharacteristic?
    @ObservationIgnored private var glance: CBCharacteristic?
    @ObservationIgnored private var reassembler = HubFraming.Reassembler()
    @ObservationIgnored private var nextNumber: UInt8 = 0
    @ObservationIgnored private var wanted = false
    @ObservationIgnored private var live = HubLive()
    /// This connection's, from saying hello.
    @ObservationIgnored private var session: BluetoothSignIn?
    @ObservationIgnored private var helloAt: Int64 = 0
    /// The hub's uptime. Off by at most half of `slowestClock`, which is well inside what a press may take.
    @ObservationIgnored private var clock = ClockOffset(slowest: HubBLE.slowestClock)
    private static let slowestClock: Int64 = 5000
    @ObservationIgnored private var lastStartOver: String?
    @ObservationIgnored private var writes = HubWrites()
    /// Goes up with every connection lost, so what was planned for an earlier one isn't done to the next.
    @ObservationIgnored private var connection = 0
    /// The last failure logged since the hub was signed in to: a retry that fails the same way isn't news.
    @ObservationIgnored private var lastFailure: String?

    private let client: String  // "phone" or "watch": how the hub names this connection
    private let serviceID = CBUUID(string: HubService.service)
    private let rxID = CBUUID(string: HubService.rx)
    private let txID = CBUUID(string: HubService.tx)
    private let glanceID = CBUUID(string: HubService.glance)

    /// From connecting to being welcomed; then it's connected but useless, so it starts over. A weak signal can take 10 s.
    private static let signInWithin: TimeInterval = 20
    /// Juno closed with a press on its way.
    private static let pressLeavesWithin: TimeInterval = 2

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
        guard writes.hasCommand else { return letGo() }
        // iOS may drop what's still on its way over a connection that's cancelled. The hub's answer to it lets go, or this.
        onThisConnection(after: Self.pressLeavesWithin) { if !$0.wanted { $0.letGo() } }
    }

    private func letGo() {
        if let hub { central?.cancelPeripheralConnection(hub) }
        writes.lost()
        forget()
    }

    /// Sends a command's message, the heater's or the fan's; false if not signed in. If the hub has no
    /// room for it, `onMessage` gets a refusal at once. `made`: by `Ticks`.
    func send(_ command: any HubCommand, id: String, made: Int64) -> Bool {
        guard state == .signedIn, let made = clock.theirs(made), let message = try? command.message(id: id, made: made)
        else { return false }
        write(message, .command(id))
        return true
    }

    /// Snapshots every 5 s while Juno is on screen; off in the background (only problems matter there).
    /// Remembered when not signed in, and for later sign-ins.
    func setLive(_ on: Bool) {
        if let message = live.set(on) {
            write(message, .live)
            askedSince = on ? .now : nil
        }
    }

    /// Starts or stops leveling. Not signed in: the next sign-in says how things stand by then.
    func sendLeveling(_ message: Data) {
        guard state == .signedIn else { return }
        write(message, .leveling)
    }

    /// False if not signed in, or a press is on its way: that goes first.
    func sendWeather(_ message: Data) -> Bool {
        guard state == .signedIn, !writes.hasCommand else { return false }
        write(message, .weather)
        return true
    }

    /// False if not signed in.
    func readGlance() -> Bool {
        guard state == .signedIn, let hub, let glance else { return false }
        hub.readValue(for: glance)
        return true
    }

    /// Tells the hub this phone showed a problem itself.
    func sendTold(id: String, episode: Int) {
        guard state == .signedIn else { return }
        write(HubMessage.told(id: id, episode: episode), .told(id: id, episode: episode))
    }

    /// Edits the hub's settings; false if not signed in.
    @discardableResult
    func sendSettings(_ fields: [String: Any]) -> Bool {
        guard state == .signedIn else { return false }
        var msg: [String: Any] = fields
        msg["t"] = "settings"
        guard let data = try? JSONSerialization.data(withJSONObject: msg) else { return false }
        write(data, .settings)
        return true
    }

    private func scan() {
        guard wanted, central?.state == .poweredOn, hub == nil else { return }
        state = .searching
        central?.scanForPeripherals(withServices: [serviceID])
    }

    private func sayHello() {
        let version = Bundle.main.infoDictionary?["CFBundleShortVersionString"] as? String ?? "?"
        session = BluetoothSignIn(key: Secrets.bluetoothKey, client: client, app: version, install: install)
        guard let session else { return Log.warn("hub over Bluetooth: Juno's Bluetooth key isn't a key") }
        clock = ClockOffset(slowest: Self.slowestClock)
        helloAt = Ticks.now()
        put(session.hello, .hello)
    }

    /// The hub's answer to hello. If it hasn't got our key it's told nothing more.
    private func prove(_ message: Data) {
        guard state == .connecting else { return }
        guard let proof = session?.proof(message) else { return startOver("wrong key") }
        clock.answered(asked: helloAt, theirs: proof.up)
        guard clock.theirs(helloAt) != nil else { return startOver("too slow to sign in") }
        put(proof.message, .hello)  // refused: hello again, and a new proof
    }

    /// Everything after signing in goes sealed.
    private func write(_ message: Data, _ what: HubWrites.Message) {
        if let sealed = session?.seal(message) { put(sealed, what) }
    }

    private func put(_ message: Data, _ what: HubWrites.Message) {
        guard let hub, let rx else { return }
        let maxChunk = hub.maximumWriteValueLength(for: .withResponse)
        let chunks = HubFraming.split(number: nextNumber, message: message, maxChunk: maxChunk)
        writes.wrote(what, chunks: chunks.count)
        for chunk in chunks { hub.writeValue(chunk, for: rx, type: .withResponse) }
        nextNumber &+= 1
    }

    /// The hub had no room for a message, so it never saw it.
    private func refused(_ next: HubWrites.Next) {
        switch next {
        case .nothing: break
        case .failed(let id): onMessage?(.refused(.init(id: id, why: "hub-busy")))
        case .givenUp(.hello): startOver("the hub kept refusing the sign-in")
        case .givenUp(.weather):
            Log.warn("hub over Bluetooth: the hub was too busy for the weather")
            onWeatherRefused?()
        case .givenUp(let what): Log.warn("hub over Bluetooth: the hub was too busy for a message (\(what))")
        case .again(let what):
            Log.info("hub over Bluetooth: the hub was too busy for a message (\(what)), trying again")
            onThisConnection(after: 1) { ble in
                switch what {
                case .hello: if ble.state == .connecting { ble.sayHello() }
                case .live: if let message = ble.live.current { ble.write(message, .live) }
                case .leveling: if let now = ble.levelingNow { ble.sendLeveling(now()) }
                case .told(let id, let episode): ble.sendTold(id: id, episode: episode)
                case .settings, .command, .weather: break
                }
            }
        }
    }

    private func onThisConnection(after seconds: TimeInterval, _ then: @escaping (HubBLE) -> Void) {
        let this = connection
        DispatchQueue.main.asyncAfter(deadline: .now() + seconds) { [weak self] in
            if let self, self.connection == this { then(self) }
        }
    }

    /// Lets go of a connection that's no use; `lost` then looks for the hub again.
    private func startOver(_ why: String) {
        if why != lastStartOver { Log.warn("hub over Bluetooth: \(why), connecting again") }
        lastStartOver = why
        if let hub { central?.cancelPeripheralConnection(hub) }
    }

    private func forget() {
        connection += 1
        hub = nil
        rx = nil
        glance = nil
        reassembler = HubFraming.Reassembler()
        live.lost()
        session = nil
        askedSince = nil
        state = .off
    }

    /// The connection is over or never came about; `why`, as the log says it.
    private func lost(_ why: String, _ error: Error?) {
        let text = "hub over Bluetooth: \(why)" + (error.map { " (\($0.localizedDescription))" } ?? "")
        if wanted, text != lastFailure { Log.info(text) }  // not when Juno closed it itself
        lastFailure = text
        writes.lost()
        forget()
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
        // Nothing can be sent before Bluetooth says it's on, which comes next: iOS drops it.
    }

    /// The hub as iOS kept it while Juno wasn't running: often still connected, and the hub never noticed.
    private func pickUp(_ p: CBPeripheral) {
        if p.state == .connected {
            Log.info("hub over Bluetooth: iOS kept the connection, signing in again")
            signIn(p)
        } else {
            state = .searching
            central?.connect(p)
        }
    }

    private func signIn(_ p: CBPeripheral) {
        state = .connecting
        p.discoverServices([serviceID])
        onThisConnection(after: Self.signInWithin) { ble in
            if ble.state == .connecting { ble.startOver("not signed in after \(Int(Self.signInWithin)) s") }
        }
    }

    func centralManagerDidUpdateState(_ central: CBCentralManager) {
        switch central.state {
        case .poweredOn:
            if let hub { return pickUp(hub) }
            return scan()
        case .unauthorized: Log.warn("Bluetooth: Juno isn't allowed to use it")
        case .unsupported: Log.warn("Bluetooth: not supported here")
        case .poweredOff: Log.info("Bluetooth: switched off")
        default: break
        }
        // iOS says nothing more about the connections it had, and they have to be found again.
        writes.lost()
        forget()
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
        signIn(p)
    }

    func centralManager(_ central: CBCentralManager, didFailToConnect p: CBPeripheral, error: Error?) {
        lost("couldn't connect", error)
    }
    func centralManager(_ central: CBCentralManager, didDisconnectPeripheral p: CBPeripheral, error: Error?) {
        lost(state == .signedIn ? "connection lost" : "dropped before signing in", error)
    }

    func peripheral(_ p: CBPeripheral, didDiscoverServices error: Error?) {
        guard let s = p.services?.first(where: { $0.uuid == serviceID }) else {
            Log.warn(
                "hub over Bluetooth: its service isn't there" + (error.map { " (\($0.localizedDescription))" } ?? ""))
            return central?.cancelPeripheralConnection(p) ?? ()
        }
        p.discoverCharacteristics([rxID, txID, glanceID], for: s)
    }

    func peripheral(_ p: CBPeripheral, didDiscoverCharacteristicsFor s: CBService, error: Error?) {
        rx = s.characteristics?.first { $0.uuid == rxID }
        glance = s.characteristics?.first { $0.uuid == glanceID }
        guard rx != nil, let tx = s.characteristics?.first(where: { $0.uuid == txID }) else {
            Log.warn(
                "hub over Bluetooth: its service is incomplete" + (error.map { " (\($0.localizedDescription))" } ?? ""))
            return central?.cancelPeripheralConnection(p) ?? ()
        }
        // On a connection iOS kept, it still is.
        if tx.isNotifying { sayHello() } else { p.setNotifyValue(true, for: tx) }
    }

    func peripheral(_ p: CBPeripheral, didUpdateNotificationStateFor c: CBCharacteristic, error: Error?) {
        if let error { Log.warn("hub over Bluetooth: can't listen to it (\(error.localizedDescription))") }
        guard c.uuid == txID, c.isNotifying else { return }
        sayHello()
    }

    func peripheral(_ p: CBPeripheral, didWriteValueFor c: CBCharacteristic, error: Error?) {
        guard p === hub else { return }
        let refused = (error as? CBATTError)?.code == .insufficientResources
        if let error, !refused {
            Log.warn("hub over Bluetooth: a message didn't get there (\(error.localizedDescription))")
        }
        self.refused(writes.result(refused: refused))
        if !wanted, !writes.hasCommand { letGo() }
    }

    func peripheral(_ p: CBPeripheral, didUpdateValueFor c: CBCharacteristic, error: Error?) {
        if c.uuid == glanceID {
            if let g = c.value.flatMap(HubGlance.init) { onGlance?(g) }
            return
        }
        guard c.uuid == txID, let chunk = c.value, let message = reassembler.add(chunk) else { return }
        if BluetoothSignIn.isProve(message) { return prove(message) }
        lastHeard = .now
        let type = HubMessage.type(of: message)
        if type == "leveling" {
            if let m = HubLeveling.decode(message) { onLeveling?(m) }
            return
        }
        if type == "welcome" {
            state = .signedIn
            lastFailure = nil
            lastStartOver = nil
            Log.info("hub over Bluetooth: signed in")
            if let off = live.welcomed() { write(off, .live) } else { askedSince = .now }
            if let levelingNow { sendLeveling(levelingNow()) }
            if let welcome = HubWelcome.decode(message) { onWelcome?(welcome) }
        }
        onMessage?(ServerMessage.decode(message))
        onChange?()
    }
}
