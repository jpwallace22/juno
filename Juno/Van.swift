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
    // MARK: Readings, each with when it was taken

    private(set) var battery: Redodo.Reading?
    private(set) var batteryUpdated: Date?
    /// The hub's answers (firmware readings.h): time to full or empty, and green / amber / red.
    private(set) var batteryRunsOut: VanSnapshot.Battery.RunsOut?
    private(set) var batteryFullIn: TimeInterval?
    private(set) var batteryLevel: HubLevel?
    /// Each card's warning: a fault the device reports, worded by the hub (nil: none).
    private(set) var batteryWarning: String?

    private(set) var solar: Victron.SolarReading?
    private(set) var solarUpdated: Date?
    private(set) var solarWarning: String?

    private(set) var heaterControl = HeaterControl()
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
    /// Today's low and high, from the hub's history.
    private(set) var fridgeToday: (low: Extreme, high: Extreme)?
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
    /// `written`: when the hub wrote it, by `Ticks`, if that can be told: for its list of presses.
    func apply(_ s: VanSnapshot, at: Date, written: Int64? = nil) {
        func newer(_ d: Date?, than shown: Date?) -> Date? {
            guard let d else { return nil }
            guard let shown else { return d }
            return d > shown.addingTimeInterval(1) ? d : nil
        }
        if let b = s.battery, let d = newer(VanSnapshot.readingDate(at: at, age: b.age), than: batteryUpdated) {
            battery = b.reading; batteryUpdated = d
            batteryLevel = b.level.flatMap(HubLevel.init)
            batteryRunsOut = b.runsOut; batteryFullIn = b.fullIn
            batteryWarning = b.warn
        }
        if let o = s.solar, let d = newer(VanSnapshot.readingDate(at: at, age: o.age), than: solarUpdated) {
            solar = o.reading; solarUpdated = d; solarWarning = o.warn
        }
        // The heater and the fan are the hub's state, not only a reading: the latest snapshot's.
        if let h = s.heater {
            let r = heaterControl.apply(h, s.presses, at: at, written: written)
            if r.taken {
                heaterSensors = h.sensors; heaterWarning = h.warn
                heaterUpdated = VanSnapshot.readingDate(at: at, age: h.age) ?? heaterUpdated
            }
            if let why = r.failed { notice(why) }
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
            fridgeToday = f.lo.flatMap { lo in f.hi.map { hi in (date(lo), date(hi)) } }
        }
        if let a = s.air, let d = newer(VanSnapshot.readingDate(at: at, age: a.age), than: airUpdated) {
            air = a; airUpdated = d
        }
        if fanControl.apply(s.fan, s.presses, at: at, written: written) {
            fanUpdated = s.fan.flatMap { VanSnapshot.readingDate(at: at, age: $0.age) }
        }
        for line in s.presses.map({ commandLog.ended($0) }) ?? [] { Log.add(line.level, line.text) }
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
    /// The fan as shown; nil until the hub has heard its board, and then the screens show a dash.
    var fan: VanSnapshot.Fan? { fanControl.shown }
    /// Sends a fan command through the hub, with its id and when it was made, by `Ticks`; nil until a way is up.
    var remoteFan: ((RemoteFanCommand, String, _ made: Int64) -> Void)?
    var fanControllable: Bool { fan != nil && (remoteFan != nil || demo) }
    @ObservationIgnored private var fanSend: Task<Void, Never>?

    func fan(_ command: RemoteFanCommand, made: Int64 = Ticks.now()) {
        guard fanControllable else { return }
        let id = UUID().uuidString
        fanControl.ask(command, id: id, made: made)
        follow(id)
        guard inTime(command, id, made) else { return }
        if let remoteFan { remoteFan(command, id, made) } else { demoFanResponds(to: command, id: id) }
        DispatchQueue.main.asyncAfter(deadline: .now() + Self.answerWithin) { [weak self] in
            self?.fanControl.giveUp(id)
        }
    }
    func fanMode(_ m: VanSnapshot.Fan.Mode) { if fanControl.wants(m) { fan(.init(mode: m)) } }

    func dragFan(_ speed: Int) { fanSend?.cancel(); fanControl.drag(speed) }
    func releaseFan() { fanSend?.cancel(); if let d = fanControl.takeDraft() { fan(d.command, made: d.made) } }
    /// −/+ and the timer: sent once left alone for a moment, as the heater's temperature is.
    func stepFan(up: Bool) { fanControl.step(up: up); sendFanSoon() }
    func stepFanTimer(up: Bool, big: Bool) { fanControl.stepTimer(up: up, big: big); sendFanSoon() }
    func cycleFanTimer() { fanControl.cycleTimer(); sendFanSoon() }
    private func sendFanSoon() {
        fanSend?.cancel()
        fanSend = soon { $0.releaseFan() }
    }

    /// Once −/+ has been left alone for a moment.
    private func soon(_ send: @escaping @MainActor (Van) -> Void) -> Task<Void, Never> {
        Task { @MainActor [weak self] in
            try? await Task.sleep(for: .milliseconds(900))
            guard !Task.isCancelled, let self else { return }
            send(self)
        }
    }

    /// Juno is leaving the screen: what −/+ came to goes out now, while there's a way, and never when it's next opened.
    func sendWaiting() {
        releaseFan()
        releaseHeater()
    }

    /// False if Juno was suspended between the tap and sending it: then it's refused, here as on the hub.
    private func inTime(_ command: any HubCommand, _ id: String, _ made: Int64) -> Bool {
        guard Waits.isLate(made) else { return true }
        let ago = Double(Ticks.now() - made) / 1000
        Log.warn(CommandLog.line(id, "\(command.logged) not sent: " + String(format: "tapped %.1f s ago", ago)))
        refused(.init(id: id, why: "late"))
        return false
    }

    /// A press that never happens, as far as this app or the server could take it.
    func refused(_ r: PressRefused) {
        if let line = commandLog.refused(r) { Log.warn(line) }
        fanControl.refused(r)
        if let why = heaterControl.refused(r) { notice(why) }
    }

    @ObservationIgnored private var commandLog = CommandLog()
    /// A press from here hasn't ended, as far as anyone knows.
    var waitsForPress: Bool { commandLog.isWaiting }
    /// Notes that a command is on its way, and says so in the log if nothing answers it.
    private func follow(_ id: String) {
        commandLog.sent(id)
        DispatchQueue.main.asyncAfter(deadline: .now() + Self.answerWithin) { [weak self] in
            if let line = self?.commandLog.gaveUp(id) { Log.warn(line) }
        }
    }

    // MARK: Heater commands, through the hub

    /// Sends a heater command through the hub (Bluetooth or the server), as `remoteFan`; nil until a way is up.
    var remoteHeater: ((RemoteHeaterCommand, String, _ made: Int64) -> Void)?
    @ObservationIgnored private var heaterSend: Task<Void, Never>?

    /// Whether the heater can take commands right now.
    var heaterControllable: Bool { heaterStatus != nil && (remoteHeater != nil || demo) }

    /// Short message when a command wasn't confirmed (cleared after a few seconds).
    private(set) var heaterNotice: String?
    var heaterCommandPending: Bool { heaterControl.waiting }
    /// Nothing said a press arrived by then.
    private static let answerWithin: TimeInterval = 20

    /// The heater as shown: its report, with what's asked for on top.
    var heaterStatus: Velit.Status? { heaterControl.shown }

    /// The heater and the fan as the tiles, the sheets and the watch's pages show them.
    var heaterState: DeviceState {
        .heater(heaterStatus, starting: heaterControl.power, problem: heaterWarning ?? heaterNotice)
    }
    var fanState: DeviceState { .fan(fan, problem: fanControl.notice) }

    func heater(_ command: Velit.Command) {
        releaseHeater()  // first, as it was tapped first
        heater(command.remote, made: Ticks.now())
    }

    /// −/+ and the crown: sent once left alone for a moment.
    func setHeater(temp: Int) { heaterControl.set(temp: temp); sendHeaterSoon() }
    func setHeater(gear: Int) { heaterControl.set(gear: gear); sendHeaterSoon() }
    private func sendHeaterSoon() {
        heaterSend?.cancel()
        heaterSend = soon { $0.releaseHeater() }
    }
    private func releaseHeater() {
        heaterSend?.cancel()
        if let d = heaterControl.takeDraft() { heater(d.command, made: d.made) }
    }

    private func heater(_ command: RemoteHeaterCommand, made: Int64) {
        guard heaterControllable else { return }
        let id = UUID().uuidString
        heaterNotice = nil
        heaterControl.ask(command, id: id, made: made)
        follow(id)
        guard inTime(command, id, made) else { return }
        if let remoteHeater { remoteHeater(command, id, made) } else { demoHeaterResponds(id) }
        DispatchQueue.main.asyncAfter(deadline: .now() + Self.answerWithin) { [weak self] in
            if let why = self?.heaterControl.giveUp(id) { self?.notice(why) }
        }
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
            demoDid(id)
        }
    }

    /// Simulator stand-in for the hub: the "heater" does as asked after a realistic delay.
    private func demoHeaterResponds(_ id: String) {
        DispatchQueue.main.asyncAfter(deadline: .now() + 2.5) { [weak self] in
            guard let self, let s = heaterStatus else { return }
            demoDid(id, heater: s)
            guard s.machineState == 2 else { return }
            DispatchQueue.main.asyncAfter(deadline: .now() + 6) { [weak self] in  // it has cooled down
                guard let self, var s = heaterStatus, s.machineState == 2 else { return }
                s.machineState = 0
                demoDid(id, heater: s)
            }
        }
    }

    /// The hub's snapshot once a press is done.
    private func demoDid(_ id: String, heater: Velit.Status? = nil) {
        var s = Self.demoSnapshot(heater: heater != nil)
        s.fan = demoFan
        if let h = heater {
            s.heater?.state = h.machineState; s.heater?.on = h.isOn; s.heater?.thermo = h.thermostatMode
            s.heater?.set = h.setTemp; s.heater?.gear = h.gear
        }
        let up = Ticks.now()
        s.presses = .init(
            up: up, at: nil, from: 0, list: [.init(id: PressReport.short(id), dev: "", st: "done", why: nil)])
        apply(s, at: .now, written: up)
    }
}
