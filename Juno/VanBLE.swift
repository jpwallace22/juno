import CoreBluetooth
import Foundation
#if canImport(JunoKit)
import JunoKit
#endif
import Observation

/// Owns all Bluetooth traffic with the van: passive Victron listening plus
/// connected polling of the Redodo battery and Velit heater, plus heater control.
@Observable
final class VanBLE: NSObject {
    enum Link: String { case off = "Bluetooth off", searching = "Searching…", connecting = "Connecting…", connected = "Connected" }

    private(set) var bluetoothReady = false

    private(set) var solar: Victron.SolarReading?
    private(set) var solarUpdated: Date?

    /// Shelly BLU H&T in the fridge: read from its advertisements, never connected to.
    private(set) var fridge: BTHome.Reading?
    private(set) var fridgeUpdated: Date?
    /// The hub's CO2 reading, word and level (only through the hub: the phone has no air sensor).
    private(set) var air: VanSnapshot.Air?
    private(set) var airUpdated: Date?
    var airLevel: HubLevel? { air?.level.flatMap(HubLevel.init) }
    /// Its broadcasts are encrypted (a passkey was set), so they can't be read.
    private(set) var fridgeEncrypted = false
    #if os(iOS)
    /// Readings for the fridge chart (phone only).
    @ObservationIgnored let fridgeHistory: FridgeHistory
    #endif

    /// Mopeka Pro Check under the propane tank: read from its advertisements, never connected to.
    private(set) var propane: Mopeka.Reading?
    /// Liquid height from the last good-quality reading (poor readings don't move it).
    private(set) var propaneLevelMM: Double?
    private(set) var propaneUpdated: Date?
    /// When the sensor last gave a confident (2–3 star) reading: the time `propaneLevelMM` is from.
    private(set) var propaneConfidentAt: Date?
    /// Recent good levels; the card shows their median so one stray echo can't move it.
    @ObservationIgnored private var propaneRecentMM: [Double] = []
    /// False until the sensor's SYNC button has been pressed near Juno.
    private(set) var propaneClaimed = UserDefaults.standard.string(forKey: VanBLE.propaneSensorKey) != nil
        || UserDefaults.standard.string(forKey: VanBLE.propaneIDKey) != nil
    /// Mopeka's sensor ID for ours (same on phone and watch), once known.
    var propaneSensorID: String? { UserDefaults.standard.string(forKey: Self.propaneSensorKey) }
    /// The hub's answer (from its full mark), when it sends one: Juno shows it instead of working
    /// the fill out itself. The hub is the source of the tank model.
    private(set) var propaneHubPercent: Int?
    private(set) var propaneHubPounds: Double?
    /// The tank's fill, 0–1: the hub's, else from the local estimate (an older hub, or no hub).
    var propaneFraction: Double? {
        if let p = propaneHubPercent { return Double(p) / 100 }
        return propaneLevelMM.map(propaneTank.fraction)
    }
    var propanePounds: Double? { propaneHubPounds ?? propaneLevelMM.map(propaneTank.pounds) }

    /// 10 lb vertical tank (Flame King YSN10LB, holds 10.51 lb), with the full height estimated: only for
    /// a hub that doesn't send its own fill (the hub's settings hold the real full mark).
    private(set) var propaneTank = Mopeka.Tank(
        emptyMM: 38, fullMM: UserDefaults.standard.object(forKey: VanBLE.propaneFullKey) as? Double ?? VanBLE.propaneEstimatedFullMM,
        capacityLb: 10.5)
    static let propaneEstimatedFullMM: Double = 250
    private static let propaneFullKey = "propane.fullMM"

    private(set) var battery: Redodo.Reading?
    private(set) var batteryUpdated: Date?
    private(set) var batteryLink: Link = .searching

    /// Last status the heater actually reported.
    private(set) var rawHeaterStatus: Velit.Status?
    /// Optimistic overlay: what the user asked for, shown until the heater confirms or times out.
    private(set) var heaterPending = HeaterPending()
    /// Short message when a command wasn't confirmed (cleared automatically).
    private(set) var heaterNotice: String?
    private(set) var heaterSensors: Velit.Sensors?
    private(set) var heaterUpdated: Date?
    private(set) var heaterLink: Link = .searching
    var heaterCommandPending: Bool { !heaterPending.isEmpty }

    /// Status as shown in the UI: the heater's report with any unconfirmed changes applied.
    var heaterStatus: Velit.Status? {
        guard var s = rawHeaterStatus else { return nil }
        if let t = heaterPending.thermostat { s.thermostatMode = t }
        if let v = heaterPending.setTemp { s.setTemp = v }
        if let g = heaterPending.gear { s.gear = g }
        if let on = heaterPending.power {
            if on, !s.isOn { s.machineState = 1 }
            if !on, s.isOn { s.machineState = 2 }
        }
        return s
    }

    /// "Starting…" / "Stopping…" while a power change is unconfirmed, else the heater's own state.
    var heaterStateLabel: String? {
        switch heaterPending.power {
        case true?: "Starting…"
        case false?: "Stopping…"
        case nil: heaterStatus?.stateName
        }
    }

    struct HeaterPending: Equatable {
        var power: Bool?
        var thermostat: Bool?
        var setTemp: Int?
        var gear: Int?
        var since = Date.distantPast
        var isEmpty: Bool { power == nil && thermostat == nil && setTemp == nil && gear == nil }
    }
    /// Last resort: a pending change is dropped if nothing confirms it in this long. Through the hub, the
    /// command's own answer (`remoteHeaterAck`) decides sooner.
    private static let heaterConfirmTimeout: TimeInterval = 20
    /// Heater commands sent through the hub and not yet answered.
    @ObservationIgnored private var remoteOutstanding = 0

    @ObservationIgnored private var central: CBCentralManager!
    @ObservationIgnored private var batteryPeripheral: CBPeripheral?
    @ObservationIgnored private var heaterPeripheral: CBPeripheral?
    @ObservationIgnored private var writeChars: [UUID: CBCharacteristic] = [:]
    @ObservationIgnored private var redodoAssembler = Redodo.FrameAssembler()
    @ObservationIgnored private var timer: Timer?
    @ObservationIgnored private var tick = 0
    @ObservationIgnored private var active = false
    private static let batteryIDKey = "batteryPeripheralID"
    private static let fridgeIDKey = "fridgePeripheralID"
    /// Earlier builds remembered the sensor by this device's Bluetooth ID; kept to carry the claim over.
    private static let propaneIDKey = "propanePeripheralID"
    private static let propaneSensorKey = "propaneSensorID"
    private static let bthomeUUID = CBUUID(string: BTHome.serviceUUID)
    @ObservationIgnored private let victronKey: [UInt8]
    @ObservationIgnored let demo: Bool
    /// Heater writes are spaced out (the heater drops commands sent too close together).
    @ObservationIgnored private var heaterQueue: [[UInt8]] = []
    @ObservationIgnored private var heaterDraining = false
    private static let heaterWriteSpacing: TimeInterval = 0.5

    private static let service = CBUUID(string: "FFE0")
    private static let notifyUUID = CBUUID(string: "FFE1")
    private static let writeUUID = CBUUID(string: "FFE2")

    /// `demo: true` skips Bluetooth and replays captured van data (used in the Simulator and Previews).
    init(demo: Bool = VanBLE.isSimulator) {
        victronKey = Secrets.victronKey.hexBytes
        self.demo = demo
        #if os(iOS)
        fridgeHistory = FridgeHistory(demo: demo)
        #endif
        super.init()
        if demo {
            bluetoothReady = true
            switch Self.demoScenario {
            case .live: applyDemo()
            case .stale:   // last readings from 2 h ago, devices out of range
                applyDemo()
                batteryUpdated = .now - 7200; heaterUpdated = .now - 7200; solarUpdated = .now - 7200
                fridgeUpdated = .now - 7200; propaneUpdated = .now - 7200; airUpdated = .now - 7200
                batteryLink = .searching; heaterLink = .searching
            case .empty:   // never connected
                batteryLink = .searching; heaterLink = .searching
            }
        } else {
            loadCache()
            central = CBCentralManager(delegate: self, queue: .main)
        }
    }

    /// DEBUG launch arguments `-demoStale` / `-demoEmpty` show the out-of-range and never-seen states.
    enum DemoScenario { case live, stale, empty }
    static let demoScenario: DemoScenario = {
        let args = ProcessInfo.processInfo.arguments
        return args.contains("-demoStale") ? .stale : (args.contains("-demoEmpty") ? .empty : .live)
    }()

    private func applyDemo() {
        let (b, st, se, so) = demoTick()
        fridge = demoFridge(); fridgeUpdated = .now
        air = VanSnapshot.Air(co2: 860, word: "Good", level: "good"); airUpdated = .now
        propane = demoPropane(); propaneLevelMM = propane?.levelMM; propaneUpdated = .now; propaneClaimed = true
        propaneConfidentAt = .now
        battery = b; batteryUpdated = .now; batteryLink = .connected
        if rawHeaterStatus == nil { rawHeaterStatus = st }   // keep demo heater state so controls can change it
        reconcileHeater()
        heaterSensors = se; heaterUpdated = .now; heaterLink = .connected
        solar = so; solarUpdated = .now
        lastLocalAt = .now
    }

    /// Call when the app becomes active.
    func start() {
        active = true
        if demo {
            guard Self.demoScenario == .live else { return }
            timer?.invalidate()
            timer = Timer.scheduledTimer(withTimeInterval: 2, repeats: true) { [weak self] _ in self?.applyDemo() }
            return
        }
        guard central.state == .poweredOn else { return }
        central.scanForPeripherals(withServices: nil, options: [CBCentralManagerScanOptionAllowDuplicatesKey: true])
        for p in [batteryPeripheral, heaterPeripheral].compactMap({ $0 }) where p.state == .disconnected {
            connect(p)
        }
        timer?.invalidate()
        timer = Timer.scheduledTimer(withTimeInterval: 1, repeats: true) { [weak self] _ in self?.poll() }
    }

    /// Call when the app leaves the foreground: frees the devices for their own apps.
    func stop() {
        active = false
        timer?.invalidate(); timer = nil
        guard !demo, central.state == .poweredOn else { return }
        central.stopScan()
        for p in [batteryPeripheral, heaterPeripheral].compactMap({ $0 }) {
            central.cancelPeripheralConnection(p)
        }
    }

    private func connect(_ p: CBPeripheral) {
        if p === batteryPeripheral { batteryLink = .connecting } else { heaterLink = .connecting }
        central.connect(p)
    }

    /// Battery every 5 s; heater status then sensors (1 s apart) every 5 s.
    private func poll() {
        defer { tick += 1 }
        reconcileHeater()
        switch tick % 5 {
        case 0:
            send(Redodo.pollCommand, to: batteryPeripheral)
            if heaterQueue.isEmpty { enqueueHeater(Velit.statusQuery) }
        case 1:
            if heaterQueue.isEmpty { enqueueHeater(Velit.sensorQuery) }
        default: break
        }
    }

    // MARK: Readings from the hub (via the Juno server)

    enum Device: String, CaseIterable { case battery, solar, heater, propane, fridge, air }

    /// Cards currently showing a reading that came through the hub rather than the phone's own Bluetooth.
    private(set) var viaHub: Set<Device> = []
    /// When the phone last heard any van device itself. Juno goes remote when this is ~10 s old.
    private(set) var lastLocalAt: Date?
    /// Sends a heater command through the hub (set while the remote connection is up).
    var remoteHeater: ((Velit.Command) -> Void)?

    /// The heater is being controlled through the hub: the phone doesn't have it, the remote
    /// connection is up, and the heater reading on screen came from the hub.
    var heaterRemote: Bool { heaterLink != .connected && remoteHeater != nil && viaHub.contains(.heater) }

    /// Whether the heater can take commands right now (directly or through the hub).
    var heaterControllable: Bool { rawHeaterStatus != nil && (heaterLink == .connected || heaterRemote || demo) }

    /// Called whenever the phone hears a device itself (the app keeps a record for alerts).
    @ObservationIgnored var onHeard: ((Device) -> Void)?

    private func heard(_ d: Device) {
        lastLocalAt = .now
        if viaHub.contains(d) { viaHub.remove(d) }
        onHeard?(d)
    }

    /// Takes the hub's reading for each card, but only where it's newer than the phone's own.
    func applyRemote(_ s: VanSnapshot, at: Date) {
        func newer(_ d: Date?, than local: Date?) -> Date? {
            guard let d else { return nil }
            guard let local else { return d }
            return d > local.addingTimeInterval(1) ? d : nil
        }
        if let b = s.battery, let d = newer(VanSnapshot.readingDate(at: at, age: b.age), than: batteryUpdated) {
            battery = b.reading; batteryUpdated = d; viaHub.insert(.battery)
            batteryHubLevel = b.level.flatMap(HubLevel.init)
            batteryHubEstimate = b.eta?.estimate
        }
        if let o = s.solar, let d = newer(VanSnapshot.readingDate(at: at, age: o.age), than: solarUpdated) {
            solar = o.reading; solarUpdated = d; viaHub.insert(.solar)
        }
        if let h = s.heater, let d = newer(VanSnapshot.readingDate(at: at, age: h.age), than: heaterUpdated) {
            rawHeaterStatus = h.status; heaterSensors = h.sensors; heaterUpdated = d; viaHub.insert(.heater)
            reconcileHeater()
        }
        if let p = s.propane, let d = newer(VanSnapshot.readingDate(at: at, age: p.age), than: propaneUpdated) {
            // The hub knows the sensor by its address; if this phone never claimed it, take the hub's word.
            if !propaneClaimed, let id = p.id, !id.isEmpty { claimPropane(id) }
            propane = p.reading; propaneUpdated = d; viaHub.insert(.propane)
            if let mm = p.mm, let c = VanSnapshot.readingDate(at: at, age: p.mmAge) {
                propaneLevelMM = mm; propaneConfidentAt = c
            }
            propaneHubPercent = p.pct
            propaneHubPounds = p.lb
            propaneHubLevel = p.level.flatMap(HubLevel.init)
        }
        if let f = s.fridge, let d = newer(VanSnapshot.readingDate(at: at, age: f.age), than: fridgeUpdated) {
            fridge = f.reading; fridgeUpdated = d; fridgeEncrypted = false; viaHub.insert(.fridge)
            fridgeHubState = f.state
            #if os(iOS)  // the phone shows the 24-hour range; the watch doesn't
            // The hub's 24-hour low and high (its history), dated from the snapshot's time.
            let date = { (x: VanSnapshot.Fridge.Extreme) in FridgeHistory.Extreme(tempF: x.f, date: at - x.agoS) }
            fridgeHub24 = f.lo.flatMap { lo in f.hi.map { hi in (date(lo), date(hi)) } }
            #endif
        }
        if let a = s.air, let d = newer(VanSnapshot.readingDate(at: at, age: a.age), than: airUpdated) {
            air = a; airUpdated = d; viaHub.insert(.air)
        }
        // Each reading's schedule: how long it stays fresh (the hub's, sent with every snapshot).
        let schedule: [(Device, Double?)] = [(.battery, s.battery?.freshS), (.solar, s.solar?.freshS),
                                             (.heater, s.heater?.freshS), (.propane, s.propane?.freshS),
                                             (.fridge, s.fridge?.freshS), (.air, s.air?.freshS)]
        for (device, f) in schedule { if let f { hubFreshFor[device] = f } }
    }

    // MARK: What a reading means: the hub's answer (firmware readings.h), else the app's own for a hub
    // that doesn't send one (the old hub, or no hub). Screens ask these, never decide themselves.

    enum HubLevel: String { case good, low, critical }
    private(set) var batteryHubLevel: HubLevel?
    private(set) var batteryHubEstimate: Redodo.Reading.Estimate?
    private(set) var propaneHubLevel: HubLevel?
    private(set) var fridgeHubState: String?
    #if os(iOS)
    private(set) var fridgeHub24: (low: FridgeHistory.Extreme, high: FridgeHistory.Extreme)?

    /// The fridge's 24-hour low and high: the hub's (from its history), else what this phone recorded
    /// (only for a hub that sends none; goes with the old path).
    func fridgeExtremes(now: Date) -> (low: FridgeHistory.Extreme, high: FridgeHistory.Extreme)? {
        fridgeHub24 ?? fridgeHistory.extremes(now: now)
    }
    #endif
    private(set) var hubFreshFor: [Device: TimeInterval] = [:]

    /// How long a reading stays fresh: the hub's schedule, else the app's old fixed windows.
    func staleAfter(_ d: Device) -> TimeInterval {
        hubFreshFor[d] ?? (d == .fridge ? fridgeStaleAfterSeconds : d == .propane ? propaneStaleAfterSeconds : staleAfterSeconds)
    }

    var batteryEstimate: Redodo.Reading.Estimate? { batteryHubEstimate ?? battery?.estimate }

    /// Green / amber / red. Fallback bands are the hub's (readings.h): 50 / 20 %.
    var batteryLevel: HubLevel? {
        if let l = batteryHubLevel { return l }
        guard let soc = battery?.socPercent else { return nil }
        return soc >= 50 ? .good : soc >= 20 ? .low : .critical
    }

    /// Fallback bands are the hub's (readings.h): above 25 % / above 10 %.
    var propaneLevel: HubLevel? {
        if let l = propaneHubLevel { return l }
        guard let f = propaneFraction else { return nil }
        let pct = Int((f * 100).rounded())
        return pct > 25 ? .good : pct > 10 ? .low : .critical
    }

    /// "cold", "warm" or "freezing": the hub's state, else the same lines (above 40 °F, below 33 °F).
    func fridgeState(_ f: Double) -> String {
        if let s = fridgeHubState { return s }
        return f > 40 ? "warm" : f < 33 ? "freezing" : "cold"
    }

    /// "Too warm", "Freezing" or "Cold".
    func fridgeWord(_ f: Double) -> String {
        switch fridgeState(f) {
        case "warm": "Too warm"
        case "freezing": "Freezing"
        default: "Cold"
        }
    }

    /// The hub's answer to a heater command: the heater's state read back, or why it failed.
    func remoteHeaterAck(_ a: ServerMessage.HeaterAck) {
        remoteOutstanding = max(0, remoteOutstanding - 1)
        if a.ok, let h = a.heater, var s = rawHeaterStatus {
            s.machineState = h.state; s.thermostatMode = h.thermo; s.setTemp = h.set; s.gear = h.gear; s.fault = h.fault
            rawHeaterStatus = s
            heaterUpdated = .now
            reconcileHeater()
            // Every command has its answer and the heater still doesn't show something: it didn't
            // take. Roll that back now rather than waiting out the timer.
            if remoteOutstanding == 0, !heaterPending.isEmpty {
                heaterPending = HeaterPending()
                heaterNotice = "Heater didn't change"
                DispatchQueue.main.asyncAfter(deadline: .now() + 5) { [weak self] in self?.heaterNotice = nil }
            }
        } else if !a.ok {
            heaterPending = HeaterPending()
            heaterNotice = a.why == "van-offline" ? "Van offline" : "Heater didn't respond"
            DispatchQueue.main.asyncAfter(deadline: .now() + 5) { [weak self] in self?.heaterNotice = nil }
        }
    }

    // MARK: Heater control

    func heater(_ command: Velit.Command) {
        guard let raw = rawHeaterStatus else { return }
        // Direct over Bluetooth when the phone has the heater; otherwise through the hub.
        let viaRemote = heaterLink != .connected && remoteHeater != nil
        guard viaRemote || demo || heaterLink == .connected else { return }
        // Optimistic: show the requested state immediately.
        switch command {
        case .turnOn(let t): heaterPending.power = true; heaterPending.thermostat = t
        case .turnOff: heaterPending.power = false
        case .setMode(let t): heaterPending.thermostat = t
        case .setTemp(let v, _): heaterPending.setTemp = v
        case .setGear(let g): heaterPending.gear = g
        }
        heaterPending.since = .now
        heaterNotice = nil
        reconcileHeater()

        if viaRemote {
            remoteOutstanding += 1
            remoteHeater?(command)
            return
        }
        if demo { return demoHeaterResponds(to: command, from: raw) }
        // Commands jump ahead of routine polls, then ask for confirmation.
        heaterQueue.removeAll { $0 == Velit.statusQuery || $0 == Velit.sensorQuery }
        heaterQueue.append(command.frame)
        heaterQueue.append(Velit.statusQuery)
        drainHeaterQueue()
    }

    /// Drops pending fields the heater has confirmed; reverts everything if it never confirms.
    private func reconcileHeater() {
        guard let s = rawHeaterStatus, !heaterPending.isEmpty else { return }
        // Through the hub: hold the last tap until every command has its answer, so the heater passing
        // through earlier ones never shows (remoteHeaterAck then confirms or rolls back).
        if remoteOutstanding > 0, Date.now.timeIntervalSince(heaterPending.since) <= Self.heaterConfirmTimeout { return }
        var p = heaterPending
        if p.thermostat == s.thermostatMode { p.thermostat = nil }
        if p.setTemp == s.setTemp { p.setTemp = nil }
        if p.gear == s.gear { p.gear = nil }
        if let on = p.power, on == s.isOn || (!on && s.machineState == 2) { p.power = nil }
        if !p.isEmpty, Date.now.timeIntervalSince(p.since) > Self.heaterConfirmTimeout {
            p = HeaterPending()
            heaterNotice = "Heater didn't respond"
            DispatchQueue.main.asyncAfter(deadline: .now() + 5) { [weak self] in self?.heaterNotice = nil }
        }
        if p != heaterPending { heaterPending = p }
    }

    private func enqueueHeater(_ frame: [UInt8]) {
        heaterQueue.append(frame)
        drainHeaterQueue()
    }

    private func drainHeaterQueue() {
        guard !heaterDraining, !heaterQueue.isEmpty else { return }
        heaterDraining = true
        send(heaterQueue.removeFirst(), to: heaterPeripheral)
        DispatchQueue.main.asyncAfter(deadline: .now() + Self.heaterWriteSpacing) { [weak self] in
            self?.heaterDraining = false
            self?.drainHeaterQueue()
        }
    }

    /// Simulator stand-in: the "heater" confirms after a realistic delay.
    private func demoHeaterResponds(to command: Velit.Command, from raw: Velit.Status) {
        DispatchQueue.main.asyncAfter(deadline: .now() + 2.5) { [weak self] in
            guard let self, var s = rawHeaterStatus else { return }
            switch command {
            case .turnOn(let t): s.machineState = 1; s.thermostatMode = t
            case .turnOff:
                s.machineState = 2
                DispatchQueue.main.asyncAfter(deadline: .now() + 6) { [weak self] in
                    self?.rawHeaterStatus?.machineState = 0
                }
            case .setMode(let t): s.thermostatMode = t
            case .setTemp(let v, _): s.setTemp = v
            case .setGear(let g): s.gear = g
            }
            rawHeaterStatus = s
            heaterUpdated = .now
            reconcileHeater()
        }
    }

    // MARK: Last-known readings
    //
    // The raw bytes of each device's latest reading are kept so the app opens showing the last
    // values (marked with their age) instead of an empty "Searching…" state.

    private enum CacheKey {
        static let battery = "cache.battery", solar = "cache.solar"
        static let heaterStatus = "cache.heaterStatus", heaterSensors = "cache.heaterSensors"
        static let fridge = "cache.fridge", propane = "cache.propane"
    }
    @ObservationIgnored private var lastCached: [String: Date] = [:]

    /// Saves at most every 15 s per device.
    private func cache(_ bytes: [UInt8], _ key: String) {
        guard !demo, Date.now.timeIntervalSince(lastCached[key] ?? .distantPast) > 15 else { return }
        lastCached[key] = .now
        UserDefaults.standard.set(["bytes": Data(bytes), "date": Date.now], forKey: key)
    }

    private func cached(_ key: String) -> (bytes: [UInt8], date: Date)? {
        guard let d = UserDefaults.standard.dictionary(forKey: key),
              let bytes = d["bytes"] as? Data, let date = d["date"] as? Date else { return nil }
        return ([UInt8](bytes), date)
    }

    private func loadCache() {
        if let c = cached(CacheKey.propane), let r = Mopeka.decode(manufacturerData: Data(c.bytes)) {
            propane = r; propaneLevelMM = r.levelMM; propaneUpdated = c.date; propaneConfidentAt = c.date
        }
        if let c = cached(CacheKey.fridge), let r = try? BTHome.decode(c.bytes) {
            fridge = r; fridgeUpdated = c.date
        }
        if let c = cached(CacheKey.battery), let r = Redodo.parse(c.bytes) {
            battery = r; batteryUpdated = c.date
        }
        if let c = cached(CacheKey.solar), let r = try? Victron.decode(manufacturerData: Data(c.bytes), key: victronKey) {
            solar = r.reading; solarUpdated = c.date
        }
        if let c = cached(CacheKey.heaterStatus), let u = Velit.unwrap(c.bytes), let s = Velit.parseStatus(u.payload) {
            rawHeaterStatus = s; heaterUpdated = c.date
        }
        if let c = cached(CacheKey.heaterSensors), let u = Velit.unwrap(c.bytes),
           let s = Velit.parseSensors(u.payload, unit: rawHeaterStatus?.unit ?? .fahrenheit) {
            heaterSensors = s; heaterUpdated = max(heaterUpdated ?? c.date, c.date)
        }
    }

    private func send(_ bytes: [UInt8], to p: CBPeripheral?) {
        guard let p, p.state == .connected, let c = writeChars[p.identifier] else { return }
        let type: CBCharacteristicWriteType = c.properties.contains(.write) && p === heaterPeripheral
            ? .withResponse
            : (c.properties.contains(.writeWithoutResponse) ? .withoutResponse : .withResponse)
        p.writeValue(Data(bytes), for: c, type: type)
    }
}

extension VanBLE: CBCentralManagerDelegate {
    func centralManagerDidUpdateState(_ central: CBCentralManager) {
        bluetoothReady = central.state == .poweredOn
        if bluetoothReady {
            // Connect straight to the battery seen last time instead of waiting for a scan.
            if batteryPeripheral == nil, let id = UserDefaults.standard.string(forKey: Self.batteryIDKey).flatMap(UUID.init),
               let p = central.retrievePeripherals(withIdentifiers: [id]).first {
                batteryPeripheral = p
            }
            if let b = batteryPeripheral, b.state == .disconnected, active { connect(b) }
            if active { start() }
        } else {
            batteryLink = .off; heaterLink = .off
        }
    }

    func centralManager(_ central: CBCentralManager, didDiscover p: CBPeripheral,
                        advertisementData ad: [String: Any], rssi: NSNumber) {
        if let mfg = ad[CBAdvertisementDataManufacturerDataKey] as? Data,
           let result = try? Victron.decode(manufacturerData: mfg, key: victronKey) {
            solar = result.reading
            solarUpdated = .now
            heard(.solar)
            cache([UInt8](mfg), CacheKey.solar)
            return
        }
        if let mfg = ad[CBAdvertisementDataManufacturerDataKey] as? Data, let r = Mopeka.decode(manufacturerData: mfg) {
            propaneAdvertised(p, r, raw: mfg)
            return
        }
        let name = (ad[CBAdvertisementDataLocalNameKey] as? String) ?? p.name ?? ""
        if let service = ad[CBAdvertisementDataServiceDataKey] as? [CBUUID: Data],
           let bthome = service[Self.bthomeUUID] {
            fridgeAdvertised(p, name: name, data: [UInt8](bthome), rssi: rssi.intValue)
            return
        }
        if batteryPeripheral == nil, name.hasPrefix(Redodo.namePrefix) {
            batteryPeripheral = p
            UserDefaults.standard.set(p.identifier.uuidString, forKey: Self.batteryIDKey)
            connect(p)
        } else if heaterPeripheral == nil, name.hasPrefix(Velit.namePrefix) {
            heaterPeripheral = p
            connect(p)
        }
    }

    /// The first Shelly H&T seen close by (strong signal) is remembered as the fridge sensor,
    /// so a neighbour's at a campground is ignored.
    private func fridgeAdvertised(_ p: CBPeripheral, name: String, data: [UInt8], rssi: Int) {
        let known = UserDefaults.standard.string(forKey: Self.fridgeIDKey)
        if known == nil {
            guard name.hasPrefix(BTHome.shellyHTNamePrefix), rssi > -75 else { return }
            UserDefaults.standard.set(p.identifier.uuidString, forKey: Self.fridgeIDKey)
        } else if known != p.identifier.uuidString {
            return
        }
        do {
            let r = try BTHome.decode(data)
            guard r.temperatureC != nil else { return }   // skip packets without a reading
            fridge = r; fridgeUpdated = .now; fridgeEncrypted = false
            heard(.fridge)
            #if os(iOS)
            fridgeHistory.record(r)
            #endif
            cache(data, CacheKey.fridge)
        } catch BTHome.DecodeError.encrypted {
            fridgeEncrypted = true
        } catch {}
    }

    /// Mopeka sensors are common in RV parks, so one only counts as ours once its SYNC button
    /// has been pressed near Juno (the button sets a flag in its broadcast while held).
    private func claimPropane(_ sensorID: String) {
        UserDefaults.standard.set(sensorID, forKey: Self.propaneSensorKey)
        propaneClaimed = true
    }

    private func propaneAdvertised(_ p: CBPeripheral, _ r: Mopeka.Reading, raw: Data) {
        let d = UserDefaults.standard
        if let sensor = d.string(forKey: Self.propaneSensorKey) {
            guard r.sensorID == sensor else { return }
        } else if let legacy = d.string(forKey: Self.propaneIDKey) {
            guard legacy == p.identifier.uuidString else { return }
            claimPropane(r.sensorID)
        } else {
            guard r.syncPressed else { return }
            claimPropane(r.sensorID)
        }
        propane = r; propaneUpdated = .now
        heard(.propane)
        // Below 2 stars the sensor isn't confident (Mopeka's rating); keep the last confident level.
        guard r.levelTrusted else { return }
        propaneRecentMM = Array((propaneRecentMM + [r.levelMM]).suffix(5))
        propaneLevelMM = propaneRecentMM.sorted()[propaneRecentMM.count / 2]
        propaneConfidentAt = .now
        cache([UInt8](raw), CacheKey.propane)
    }

    func centralManager(_ central: CBCentralManager, didConnect p: CBPeripheral) {
        p.delegate = self
        p.discoverServices([Self.service])
    }

    func centralManager(_ central: CBCentralManager, didFailToConnect p: CBPeripheral, error: Error?) {
        lostConnection(p)
    }

    func centralManager(_ central: CBCentralManager, didDisconnectPeripheral p: CBPeripheral, error: Error?) {
        lostConnection(p)
    }

    private func lostConnection(_ p: CBPeripheral) {
        writeChars[p.identifier] = nil
        if p === heaterPeripheral {
            heaterQueue.removeAll()
            heaterPending = HeaterPending()
            heaterLink = .searching
        } else if p === batteryPeripheral {
            batteryLink = .searching
            redodoAssembler = .init()
        }
        guard active, central.state == .poweredOn else { return }
        connect(p) // iOS keeps this pending until the device is back in range
    }
}

extension VanBLE: CBPeripheralDelegate {
    func peripheral(_ p: CBPeripheral, didDiscoverServices error: Error?) {
        guard let s = p.services?.first(where: { $0.uuid == Self.service }) else { return }
        p.discoverCharacteristics([Self.notifyUUID, Self.writeUUID], for: s)
    }

    func peripheral(_ p: CBPeripheral, didDiscoverCharacteristicsFor s: CBService, error: Error?) {
        for c in s.characteristics ?? [] {
            if c.uuid == Self.writeUUID { writeChars[p.identifier] = c }
            if c.uuid == Self.notifyUUID { p.setNotifyValue(true, for: c) }
        }
    }

    func peripheral(_ p: CBPeripheral, didUpdateNotificationStateFor c: CBCharacteristic, error: Error?) {
        guard c.isNotifying else { return }
        if p === batteryPeripheral {
            batteryLink = .connected
            send(Redodo.pollCommand, to: p)
        } else if p === heaterPeripheral {
            heaterLink = .connected
            enqueueHeater(Velit.statusQuery)
        }
    }

    func peripheral(_ p: CBPeripheral, didUpdateValueFor c: CBCharacteristic, error: Error?) {
        guard let data = c.value else { return }
        let bytes = [UInt8](data)
        if p === batteryPeripheral {
            if let frame = redodoAssembler.append(bytes), let r = Redodo.parse(frame) {
                battery = r
                batteryUpdated = .now
                heard(.battery)
                cache(frame, CacheKey.battery)
            }
        } else if p === heaterPeripheral, let (fn, payload) = Velit.unwrap(bytes) {
            switch fn {
            case Velit.Function.status.rawValue:
                if let s = Velit.parseStatus(payload) {
                    rawHeaterStatus = s
                    heaterUpdated = .now
                    heard(.heater)
                    cache(bytes, CacheKey.heaterStatus)
                    reconcileHeater()
                }
            case Velit.Function.sensors.rawValue:
                let unit = rawHeaterStatus?.unit ?? .fahrenheit
                if let s = Velit.parseSensors(payload, unit: unit) {
                    heaterSensors = s; heaterUpdated = .now
                    heard(.heater)
                    cache(bytes, CacheKey.heaterSensors)
                }
            default: break
            }
        }
    }
}
