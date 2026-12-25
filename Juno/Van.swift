import Foundation
#if canImport(JunoKit)
import JunoKit
#endif
import Observation

/// The van as the hub reports it: each device's latest reading and what it means, and heater commands
/// sent back through the hub. The hub is the only thing that talks to the devices; Juno (phone and
/// watch) fills this from the hub's snapshots, over Bluetooth in the van or the server away from it,
/// and the screens show it.
@Observable
final class Van {
    enum Device: String, CaseIterable { case battery, solar, heater, propane, fridge, air, fan }
    enum HubLevel: String { case good, low, critical }

    // MARK: Readings, each with when it was taken

    private(set) var battery: Redodo.Reading?
    private(set) var batteryUpdated: Date?
    /// The hub's answers (firmware readings.h): time to full or empty, and green / amber / red.
    private(set) var batteryEstimate: Redodo.Reading.Estimate?
    private(set) var batteryLevel: HubLevel?
    /// Each card's warning: a fault the device reports, worded by the hub (nil: none).
    private(set) var batteryWarning: String?

    private(set) var solar: Victron.SolarReading?
    private(set) var solarUpdated: Date?
    private(set) var solarWarning: String?

    /// Last status the heater actually reported.
    private(set) var rawHeaterStatus: Velit.Status?
    private(set) var heaterSensors: Velit.Sensors?
    private(set) var heaterUpdated: Date?
    private(set) var heaterWarning: String?

    /// Mopeka Pro Check under the propane tank.
    private(set) var propane: Mopeka.Reading?
    private(set) var propaneUpdated: Date?
    /// The tank's fill (0–1), pounds left and level, all the hub's (from its full mark).
    private(set) var propaneFraction: Double?
    private(set) var propanePounds: Double?
    private(set) var propaneLevel: HubLevel?

    /// Shelly BLU H&T in the fridge.
    private(set) var fridge: BTHome.Reading?
    private(set) var fridgeUpdated: Date?
    /// The hub's state: "cold", "warm" (above 40 °F) or "freezing" (below 33 °F).
    private(set) var fridgeState: String?
    /// The last 24 hours' low and high, from the hub's history.
    private(set) var fridge24: (low: Extreme, high: Extreme)?
    struct Extreme: Equatable {
        var tempF: Double
        var date: Date
    }

    /// The hub's CO2 sensor: reading, word and level.
    private(set) var air: VanSnapshot.Air?
    private(set) var airUpdated: Date?
    var airLevel: HubLevel? { air?.level.flatMap(HubLevel.init) }

    /// "Too warm", "Freezing" or "Cold", for the hub's state.
    var fridgeWord: String? {
        switch fridgeState {
        case "warm": "Too warm"
        case "freezing": "Freezing"
        case nil: nil
        default: "Cold"
        }
    }

    /// How long a reading stays fresh: the hub's schedule, sent with every snapshot.
    private(set) var hubFreshFor: [Device: TimeInterval] = [:]
    func staleAfter(_ d: Device) -> TimeInterval { hubFreshFor[d] ?? staleAfterSeconds }

    // MARK: From the hub

    /// Takes the hub's reading for each card, unless the one on screen is newer (a snapshot by the
    /// other way can arrive late).
    func apply(_ s: VanSnapshot, at: Date) {
        func newer(_ d: Date?, than shown: Date?) -> Date? {
            guard let d else { return nil }
            guard let shown else { return d }
            return d > shown.addingTimeInterval(1) ? d : nil
        }
        if let b = s.battery, let d = newer(VanSnapshot.readingDate(at: at, age: b.age), than: batteryUpdated) {
            battery = b.reading; batteryUpdated = d
            batteryLevel = b.level.flatMap(HubLevel.init)
            batteryEstimate = b.eta?.estimate
            batteryWarning = b.warn
        }
        if let o = s.solar, let d = newer(VanSnapshot.readingDate(at: at, age: o.age), than: solarUpdated) {
            solar = o.reading; solarUpdated = d; solarWarning = o.warn
        }
        if let h = s.heater, let d = newer(VanSnapshot.readingDate(at: at, age: h.age), than: heaterUpdated) {
            rawHeaterStatus = h.status; heaterSensors = h.sensors; heaterUpdated = d; heaterWarning = h.warn
            reconcileHeater()
        }
        if let p = s.propane, let d = newer(VanSnapshot.readingDate(at: at, age: p.age), than: propaneUpdated) {
            propane = p.reading; propaneUpdated = d
            propaneFraction = p.pct.map { Double($0) / 100 }
            propanePounds = p.lb
            propaneLevel = p.level.flatMap(HubLevel.init)
        }
        if let f = s.fridge, let d = newer(VanSnapshot.readingDate(at: at, age: f.age), than: fridgeUpdated) {
            fridge = f.reading; fridgeUpdated = d
            fridgeState = f.state
            let date = { (x: VanSnapshot.Fridge.Extreme) in Extreme(tempF: x.f, date: at - x.agoS) }
            fridge24 = f.lo.flatMap { lo in f.hi.map { hi in (date(lo), date(hi)) } }
        }
        if let a = s.air, let d = newer(VanSnapshot.readingDate(at: at, age: a.age), than: airUpdated) {
            air = a; airUpdated = d
        }
        // The fan is the hub's state, not only a reading: the latest snapshot's, whenever its board was last heard.
        if fanControl.apply(s.fan, at: at) {
            fanUpdated = s.fan.flatMap { VanSnapshot.readingDate(at: at, age: $0.age) }
        }
        let schedule: [(Device, Double?)] = [
            (.battery, s.battery?.freshS), (.solar, s.solar?.freshS),
            (.heater, s.heater?.freshS), (.propane, s.propane?.freshS),
            (.fridge, s.fridge?.freshS), (.air, s.air?.freshS), (.fan, s.fan?.freshS),
        ]
        for (device, f) in schedule { if let f { hubFreshFor[device] = f } }
    }

    // MARK: The roof fan (JunoKit FanControl: what's shown, and taps waiting for the hub)

    private(set) var fanControl = FanControl()
    private(set) var fanUpdated: Date?
    /// The fan as shown; nil while the hub has none, and then neither do the screens.
    var fan: VanSnapshot.Fan? { fanControl.shown }
    /// Sends a fan command through the hub, with its id; nil until a way is up.
    var remoteFan: ((RemoteFanCommand, String) -> Void)?
    var fanControllable: Bool { fan != nil && (remoteFan != nil || demo) }
    @ObservationIgnored private var fanSend: Task<Void, Never>?

    func fan(_ command: RemoteFanCommand) {
        guard fanControllable else { return }
        let id = UUID().uuidString
        fanControl.ask(command, id: id)
        follow(id)
        if let remoteFan { remoteFan(command, id) } else { demoFanResponds(to: command, id: id) }
        DispatchQueue.main.asyncAfter(deadline: .now() + Self.heaterConfirmTimeout) { [weak self] in
            self?.fanControl.giveUp(id)
        }
    }
    func fanMode(_ m: VanSnapshot.Fan.Mode) { if fanControl.wants(m) { fan(.init(mode: m)) } }

    func dragFan(_ speed: Int) { fanSend?.cancel(); fanControl.drag(speed) }
    func releaseFan() { fanSend?.cancel(); if let c = fanControl.takeDraft() { fan(c) } }
    /// −/+ and the timer: sent once left alone for a moment, as the heater's temperature is.
    func stepFan(up: Bool) { fanControl.step(up: up); sendFanSoon() }
    func stepFanTimer(up: Bool, big: Bool) { fanControl.stepTimer(up: up, big: big); sendFanSoon() }
    func cycleFanTimer() { fanControl.cycleTimer(); sendFanSoon() }
    private func sendFanSoon() {
        fanSend?.cancel()
        fanSend = Task { @MainActor [weak self] in
            try? await Task.sleep(for: .milliseconds(900))
            guard !Task.isCancelled else { return }
            self?.releaseFan()
        }
    }

    /// The hub's answer to a command: the fan's or the heater's.
    func ack(_ a: ServerMessage.HeaterAck) {
        if let line = commandLog.answered(a) { Log.add(line.level, line.text) }
        guard fanControl.answer(a) else { return heaterAck(a) }
        if a.ok, a.fan != nil { fanUpdated = .now }
    }

    @ObservationIgnored private var commandLog = CommandLog()
    /// Notes that a command is on its way, and says so in the log if nothing answers it.
    private func follow(_ id: String) {
        commandLog.sent(id)
        DispatchQueue.main.asyncAfter(deadline: .now() + Self.heaterConfirmTimeout) { [weak self] in
            if let line = self?.commandLog.gaveUp(id) { Log.warn(line) }
        }
    }

    // MARK: Heater commands, through the hub

    /// Sends a heater command through the hub (Bluetooth or the server), with its id; nil until a way is up.
    var remoteHeater: ((Velit.Command, String) -> Void)?

    /// Whether the heater can take commands right now.
    var heaterControllable: Bool { rawHeaterStatus != nil && (remoteHeater != nil || demo) }

    /// Optimistic overlay: what was asked for, shown until the heater confirms or it times out.
    private(set) var heaterPending = HeaterPending()
    /// Short message when a command wasn't confirmed (cleared after a few seconds).
    private(set) var heaterNotice: String?
    var heaterCommandPending: Bool { !heaterPending.isEmpty }

    struct HeaterPending: Equatable {
        var power: Bool?
        var thermostat: Bool?
        var setTemp: Int?
        var gear: Int?
        var since = Date.distantPast
        var isEmpty: Bool { power == nil && thermostat == nil && setTemp == nil && gear == nil }
    }
    /// Last resort: a pending change is dropped if nothing confirms it in this long. The command's own
    /// answer (`heaterAck`) decides sooner.
    private static let heaterConfirmTimeout: TimeInterval = 20
    /// Commands sent and not yet answered.
    @ObservationIgnored private var outstanding = 0

    /// Status as shown: the heater's report with any unconfirmed changes applied.
    var heaterStatus: Velit.Status? {
        guard var s = rawHeaterStatus else { return nil }
        if let t = heaterPending.thermostat { s.thermostatMode = t }
        if let v = heaterPending.setTemp { s.setTemp = v }
        if let g = heaterPending.gear { s.gear = g }
        if let on = heaterPending.power {
            if on, !s.isOn { s.machineState = 1; s.isOn = true }
            if !on, s.isOn { s.machineState = 2; s.isOn = false }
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

    /// The heater and the fan as the phone's tiles and sheets show them.
    var heaterState: DeviceState {
        .heater(heaterStatus, starting: heaterPending.power, problem: heaterWarning ?? heaterNotice)
    }
    var fanState: DeviceState { .fan(fan, problem: fanControl.notice) }

    func heater(_ command: Velit.Command) {
        guard let raw = rawHeaterStatus, remoteHeater != nil || demo else { return }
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
        if let remoteHeater {
            outstanding += 1
            let id = UUID().uuidString
            follow(id)
            remoteHeater(command, id)
        } else {
            demoHeaterResponds(to: command, from: raw)
        }
    }

    /// The hub's answer to a heater command: the heater's state read back, or why it failed.
    private func heaterAck(_ a: ServerMessage.HeaterAck) {
        outstanding = max(0, outstanding - 1)
        if a.ok, let h = a.heater, var s = rawHeaterStatus {
            s.machineState = h.state; s.isOn = h.on; s.thermostatMode = h.thermo; s.setTemp = h.set; s.gear = h.gear;
            s.fault = h.fault
            rawHeaterStatus = s
            heaterUpdated = .now
            reconcileHeater()
            // Every command has its answer and the heater still doesn't show something: it didn't take.
            if outstanding == 0, !heaterPending.isEmpty {
                heaterPending = HeaterPending()
                notice("Heater didn't change")
            }
        } else if !a.ok {
            heaterPending = HeaterPending()
            notice(a.why == "van-offline" ? "Van offline" : "Heater didn't respond")
        }
    }

    /// Drops pending fields the heater has confirmed; reverts everything if it never confirms.
    private func reconcileHeater() {
        guard let s = rawHeaterStatus, !heaterPending.isEmpty else { return }
        // Hold the last tap until every command has its answer, so the heater passing through earlier
        // ones never shows (heaterAck then confirms or rolls back).
        if outstanding > 0, Date.now.timeIntervalSince(heaterPending.since) <= Self.heaterConfirmTimeout { return }
        var p = heaterPending
        if p.thermostat == s.thermostatMode { p.thermostat = nil }
        if p.setTemp == s.setTemp { p.setTemp = nil }
        if p.gear == s.gear { p.gear = nil }
        if let on = p.power, on == s.isOn || (!on && s.machineState == 2) { p.power = nil }
        if !p.isEmpty, Date.now.timeIntervalSince(p.since) > Self.heaterConfirmTimeout {
            p = HeaterPending()
            notice("Heater didn't respond")
        }
        if p != heaterPending { heaterPending = p }
    }

    private func notice(_ text: String) {
        heaterNotice = text
        DispatchQueue.main.asyncAfter(deadline: .now() + 5) { [weak self] in self?.heaterNotice = nil }
    }

    // MARK: Demo (the Simulator and Previews: no hub, so a snapshot shaped like the hub's)

    @ObservationIgnored let demo: Bool
    @ObservationIgnored private var demoTimer: Timer?

    /// `demo: true` feeds the hub's path with a made-up snapshot instead of waiting for the hub.
    init(demo: Bool = Van.isSimulator) {
        self.demo = demo
        guard demo else { return }
        switch Self.demoScenario {
        case .live: apply(Self.demoSnapshot(), at: .now)
        case .stale: apply(Self.demoSnapshot(), at: .now - 7200)  // last readings from 2 h ago
        case .empty: break  // never heard
        }
    }

    /// While on screen, the demo's readings move a little, as live ones do.
    func start() {
        guard demo, Self.demoScenario == .live else { return }
        demoTimer?.invalidate()
        demoTimer = Timer.scheduledTimer(withTimeInterval: 2, repeats: true) { [weak self] _ in
            // The heater keeps its own state, so the demo's controls can change it.
            guard let self else { return }
            var s = Self.demoSnapshot(heater: false)
            if s.fan != nil { s.fan = demoFan }
            apply(s, at: .now)
            heaterUpdated = .now
        }
    }

    func stop() {
        demoTimer?.invalidate()
        demoTimer = nil
    }

    @ObservationIgnored private lazy var demoFan = Self.demoSnapshot().fan ?? Self.placeholderFan

    /// Simulator stand-in for the hub: takes the command and answers, as the hub's own logic would.
    private func demoFanResponds(to c: RemoteFanCommand, id: String) {
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.6) { [weak self] in
            guard let self else { return }
            var f = demoFan
            if let m = c.mode, m != f.mode {
                f.mode = m; f.airOut = true; f.timerS = 0
                f.running = m == .auto || m == .manual; f.lidOpen = m != .off
                f.speed = m == .auto ? 3 : m == .manual ? 6 : 0
            }
            if let v = c.speed { f.speed = v }
            if let v = c.airOut { f.airOut = v }
            if let v = c.lidOpen { f.lidOpen = v }
            if let v = c.set { f.set = v }
            if let v = c.timer { f.timerS = v * 60 }
            f.w = [0, 3, 5, 8, 12, 17, 23, 30, 38, 47, 57][f.speed]
            f.resyncing = c.resync ?? false
            demoFan = f
            if f.resyncing {
                DispatchQueue.main.asyncAfter(deadline: .now() + 6) { [weak self] in self?.demoFan.resyncing = false }
            }
            ack(.init(id: id, ok: true, why: nil, heater: nil, fan: f, lastSeen: nil))
        }
    }

    /// Simulator stand-in for the hub: the "heater" confirms after a realistic delay.
    private func demoHeaterResponds(to command: Velit.Command, from raw: Velit.Status) {
        DispatchQueue.main.asyncAfter(deadline: .now() + 2.5) { [weak self] in
            guard let self, var s = rawHeaterStatus else { return }
            switch command {
            case .turnOn(let t): s.machineState = 1; s.isOn = true; s.thermostatMode = t
            case .turnOff:
                s.machineState = 2; s.isOn = false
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
}
