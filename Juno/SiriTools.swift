import AppIntents
import Foundation
#if canImport(JunoKit)
import JunoKit
#endif

// What Siri can read and do (docs/ARCHITECTURE.md, "Siri"). She picks a tool by its title and description, and tells the person what
// came of it from the value it returns: so these are written for her, and say what each number is. How it's all used together is in
// Skills.skillsbundle. No dialog is returned: with one she may stop there, in a request that takes two tools.

// MARK: - Tools

@available(iOS 27.3, *)
@AppIntent(.tool)
struct GetVanState: AppIntent {
    static let title: LocalizedStringResource = "Get the van's state"
    static let description = IntentDescription(
        "Reads everything about Juno, the camper van, as it is now: battery, solar, energy used, heater and inside temperature, roof fan, fridge, propane, air, Space Beam internet and remote start, with today's lows, highs and totals."
    )
    static let authenticationPolicy: IntentAuthenticationPolicy = .alwaysAllowed
    static let supportedModes: IntentModes = .background
    static var allowedExecutionTargets: IntentExecutionTargets { .main }

    @Dependency private var van: SiriVan

    func perform() async throws -> some IntentResult & ReturnsValue<JunoVan> {
        .result(value: try await JunoVan.now(van))
    }
}

@available(iOS 27.3, *)
@AppIntent(.tool)
struct GetVanHistory: AppIntent {
    static let title: LocalizedStringResource = "Get the van's history"
    static let description = IntentDescription(
        "Reads how one thing in Juno, the camper van, went over any time in the last 30 days: up to 48 readings spread evenly, and each day's low and high with when they were. For battery, solar and energy used, also the energy collected and used each day. A short peak can fall between two readings, but not between a day's low and high."
    )
    static let authenticationPolicy: IntentAuthenticationPolicy = .alwaysAllowed
    static let supportedModes: IntentModes = .background
    static var allowedExecutionTargets: IntentExecutionTargets { .main }

    @Parameter(title: "Reading", description: "What to look back at")
    var reading: HistoryReading
    @Parameter(title: "From", description: "The start. For a whole day, its midnight")
    var from: Date
    @Parameter(title: "To", description: "The end. Now, if the question is up to now")
    var to: Date

    @Dependency private var van: SiriVan

    func perform() async throws -> some IntentResult & ReturnsValue<VanPast> {
        .result(value: try await VanPast.over(reading, from, to, van))
    }
}

@available(iOS 27.3, *)
@AppIntent(.tool)
struct StartEngine: AppIntent {
    static let title: LocalizedStringResource = "Start the van's engine"
    static let description = IntentDescription(
        "Starts the engine of Juno, the camper van, remotely. It runs for 15 minutes unless stopped.")
    static let authenticationPolicy: IntentAuthenticationPolicy = .alwaysAllowed
    static let supportedModes: IntentModes = .background
    static var allowedExecutionTargets: IntentExecutionTargets { .main }

    @Dependency private var van: SiriVan

    func perform() async throws -> some IntentResult & ReturnsValue<VanAction> {
        .result(value: VanAction("Start the engine", await van.vehicle(.start)))
    }
}

@available(iOS 27.3, *)
@AppIntent(.tool)
struct StopEngine: AppIntent {
    static let title: LocalizedStringResource = "Stop the van's engine"
    static let description = IntentDescription("Stops the engine of Juno, the camper van, after a remote start.")
    static let authenticationPolicy: IntentAuthenticationPolicy = .alwaysAllowed
    static let supportedModes: IntentModes = .background
    static var allowedExecutionTargets: IntentExecutionTargets { .main }

    @Dependency private var van: SiriVan

    func perform() async throws -> some IntentResult & ReturnsValue<VanAction> {
        .result(value: VanAction("Stop the engine", await van.vehicle(.stop)))
    }
}

@available(iOS 27.3, *)
@AppIntent(.tool)
struct LockVan: AppIntent {
    static let title: LocalizedStringResource = "Lock the van"
    static let description = IntentDescription("Locks the doors of Juno, the camper van.")
    static let authenticationPolicy: IntentAuthenticationPolicy = .alwaysAllowed
    static let supportedModes: IntentModes = .background
    static var allowedExecutionTargets: IntentExecutionTargets { .main }

    @Dependency private var van: SiriVan

    func perform() async throws -> some IntentResult & ReturnsValue<VanAction> {
        .result(value: VanAction("Lock the van", await van.vehicle(.lock)))
    }
}

@available(iOS 27.3, *)
@AppIntent(.tool)
struct UnlockVan: AppIntent {
    static let title: LocalizedStringResource = "Unlock the van"
    static let description = IntentDescription("Unlocks the doors of Juno, the camper van.")
    static let authenticationPolicy: IntentAuthenticationPolicy = .alwaysAllowed
    static let supportedModes: IntentModes = .background
    static var allowedExecutionTargets: IntentExecutionTargets { .main }

    @Dependency private var van: SiriVan

    func perform() async throws -> some IntentResult & ReturnsValue<VanAction> {
        .result(value: VanAction("Unlock the van", await van.vehicle(.unlock)))
    }
}

@available(iOS 27.3, *)
@AppIntent(.tool)
struct SetRoofFan: AppIntent {
    static let title: LocalizedStringResource = "Set the van's roof fan"
    static let description = IntentDescription(
        "Changes the roof fan of Juno, the camper van. Give only what's to change; the rest stays as it is.")
    static let authenticationPolicy: IntentAuthenticationPolicy = .alwaysAllowed
    static let supportedModes: IntentModes = .background
    static var allowedExecutionTargets: IntentExecutionTargets { .main }

    @Parameter(title: "Mode", description: "Off, vent, auto or manual") var mode: FanMode?
    @Parameter(
        title: "Speed",
        description: "1 to 10, in manual. From off or vent it starts manual; from auto, give the mode manual too")
    var speed: Int?
    @Parameter(
        title: "Blow air out",
        description: "True blows air out of the van, false draws it in. In manual, or auto while it runs") var airOut:
        Bool?
    @Parameter(title: "Lid open", description: "Opens or closes its lid, in manual. Vent opens it with the fan still")
    var lidOpen: Bool?
    @Parameter(title: "Temperature", description: "What auto keeps the van down to, in °F. Only in auto")
    var temperature: Int?
    @Parameter(title: "Timer", description: "Turns the fan off after this many minutes, in manual. 0 cancels the timer")
    var timer: Int?

    @Dependency private var van: SiriVan

    func perform() async throws -> some IntentResult & ReturnsValue<VanAction> {
        let r = await van.fan(
            RemoteFanCommand(
                mode: mode?.theirs, speed: speed, airOut: airOut, lidOpen: lidOpen, set: temperature, timer: timer))
        let action = VanAction("Set the roof fan", r.answer)
        action.fanBefore = r.before?.fan.map { FanNow($0, at: .now) }
        action.fanAfter = r.after?.fan.map { FanNow($0, at: .now) }
        return .result(value: action)
    }
}

@available(iOS 27.3, *)
@AppIntent(.tool)
struct SetHeater: AppIntent {
    static let title: LocalizedStringResource = "Set the van's heater"
    static let description = IntentDescription(
        "Changes the gasoline heater of Juno, the camper van. Give only what's to change; the rest stays as it is.")
    static let authenticationPolicy: IntentAuthenticationPolicy = .alwaysAllowed
    static let supportedModes: IntentModes = .background
    static var allowedExecutionTargets: IntentExecutionTargets { .main }

    @Parameter(title: "On", description: "True turns it on, false turns it off") var on: Bool?
    @Parameter(title: "Thermostat", description: "True keeps the van at a temperature, false runs at a fixed level")
    var thermostat: Bool?
    @Parameter(title: "Temperature", description: "What the thermostat keeps, in the heater's own unit")
    var temperature: Int?
    @Parameter(title: "Level", description: "1 to 5, for running without the thermostat") var level: Int?

    @Dependency private var van: SiriVan

    func perform() async throws -> some IntentResult & ReturnsValue<VanAction> {
        let r = await van.heater(
            RemoteHeaterCommand(on: on, thermostat: thermostat, temp: temperature, gear: level))
        let action = VanAction("Set the heater", r.answer)
        action.heaterBefore = r.before?.heater.map { HeaterNow($0, at: .now) }
        action.heaterAfter = r.after?.heater.map { HeaterNow($0, at: .now) }
        return .result(value: action)
    }
}

// MARK: - What they give back

/// Nothing to give back.
enum SiriProblem: Error, CustomLocalizedStringResourceConvertible {
    case nothingHeard, noHistory
    var localizedStringResource: LocalizedStringResource {
        switch self {
        case .nothingHeard: "Nothing is known of the van: it isn't in Bluetooth range and the server can't be reached"
        case .noHistory: "The van's history needs the internet, and the server can't be reached"
        }
    }
}

@available(iOS 27.3, *)
struct VanAction: TransientAppEntity {
    static let typeDisplayRepresentation: TypeDisplayRepresentation = "Van action"
    var displayRepresentation: DisplayRepresentation { .init(title: "\(action): \(outcome)") }

    @Property(title: "Action", description: "What was asked of the van")
    var action: String
    @Property(
        title: "Outcome",
        description:
            "done: it happened. sent: on its way to the van, which hasn't answered yet; the person gets a notification if it fails. failed: it didn't happen. no answer: nobody can tell whether it happened."
    )
    var outcome: String
    @Property(title: "Reason", description: "Why it failed, or something to know about it")
    var reason: String?
    @Property(title: "Fan before", description: "How the roof fan was just before, to put it back")
    var fanBefore: FanNow?
    @Property(title: "Fan after", description: "How the roof fan is now: what to tell the person")
    var fanAfter: FanNow?
    @Property(title: "Heater after", description: "How the heater is now: what to tell the person")
    var heaterAfter: HeaterNow?
    @Property(title: "Heater before", description: "How the heater was just before, to put it back")
    var heaterBefore: HeaterNow?

    init() {}
    init(_ action: String, _ a: PressAnswer) {
        self.action = action
        outcome = a.outcome == .noAnswer ? "no answer" : a.outcome.rawValue
        reason = a.why
    }
}

/// The van itself: there's one.
@available(iOS 27.3, *)
struct JunoVan: UniqueAppEntity {
    static let typeDisplayRepresentation: TypeDisplayRepresentation = "Camper van"
    static let defaultQuery = JunoVanQuery()
    var displayRepresentation: DisplayRepresentation { .init(title: "Juno") }

    @Property(title: "Read at", description: "When the van last reported. Each part has its own time too")
    var readAt: Date
    @Property(title: "Battery", description: "The battery that runs everything inside") var battery: BatteryNow?
    @Property(title: "Solar", description: "The solar panels, the only thing that charges the battery")
    var solar: SolarNow?
    @Property(title: "Heater", description: "The gasoline heater, and the temperature inside the van")
    var heater: HeaterNow?
    @Property(title: "Roof fan") var fan: FanNow?
    @Property(title: "Fridge") var fridge: FridgeNow?
    @Property(title: "Propane", description: "The propane tank, for cooking") var propane: PropaneNow?
    @Property(title: "Air", description: "The air inside the van") var air: AirNow?
    @Property(title: "Space Beam", description: "The van's internet") var spaceBeam: SpaceBeamNow?
    @Property(
        title: "Remote start ends",
        description: "When the engine stops by itself after a remote start. Missing if no remote start is running")
    var remoteStartEnds: Date?

    init(_ n: SiriVan.Now) {
        let s = n.snapshot, d = n.day, at = n.at
        readAt = at
        battery = s.battery.map { BatteryNow($0, d?.battery, at: at) }
        solar = s.solar.map { SolarNow($0, d?.solar, at: at) }
        heater = s.heater.map { HeaterNow($0, d?.inside, at: at) }
        fan = s.fan.map { FanNow($0, at: at) }
        fridge = s.fridge.map { FridgeNow($0, at: at) }
        propane = s.propane.map { PropaneNow($0, at: at) }
        air = s.air.map { AirNow($0, d?.air, at: at) }
        if s.starlink != nil || s.usage != nil { spaceBeam = SpaceBeamNow(s.starlink, s.usage, at: at) }
        remoteStartEnds = n.remoteStartEnds
    }

    static func now(_ van: SiriVan) async throws -> JunoVan {
        guard let n = await van.now() else { throw SiriProblem.nothingHeard }
        return JunoVan(n)
    }
}

@available(iOS 27.3, *)
struct JunoVanQuery: UniqueAppEntityQuery {
    static var allowedExecutionTargets: IntentExecutionTargets { .main }
    @Dependency private var van: SiriVan
    func uniqueEntity() async throws -> JunoVan { try await JunoVan.now(van) }
}

/// When it was read, and whether that's old by the hub's own schedule.
private func reading(_ age: Double?, _ fresh: Double?, at: Date) -> (at: Date?, old: Bool) {
    let read = VanSnapshot.readingDate(at: at, age: age)
    return (read, read.map { Date.now.timeIntervalSince($0) > fresh ?? 0 } ?? true)
}
/// Totals since midnight are only today's if the hub has been heard today.
private func today<T>(_ v: T?, _ at: Date) -> T? { Calendar.current.isDateInToday(at) ? v : nil }

@available(iOS 27.3, *)
struct BatteryNow: TransientAppEntity {
    static let typeDisplayRepresentation: TypeDisplayRepresentation = "Battery"
    var displayRepresentation: DisplayRepresentation { .init(title: "\(percent) %") }

    @Property(title: "Charge", description: "Percent full") var percent: Int
    @Property(title: "Capacity", description: "What it holds when full, in Wh") var capacityWh: Int
    @Property(title: "Left", description: "What's left in it, in Wh") var leftWh: Int
    @Property(title: "Power", description: "Watts going into the battery; below 0, out of it") var watts: Int
    @Property(title: "Voltage", description: "Volts") var volts: Double
    @Property(title: "Hours to full", description: "At this rate. Missing unless it's charging") var hoursToFull:
        Double?
    @Property(
        title: "Runs out",
        description:
            "When it will, by the weather to come and the van's usual use. Missing if it won't in 10 days, or that isn't known"
    )
    var runsOutAt: Date?
    @Property(title: "Runs out at", description: "The percent that counts as run out: 10, or 0 once it's under that")
    var runsOutPercent: Int?
    @Property(title: "Doesn't run out", description: "True if it lasts the next 10 days. Missing if that isn't known")
    var lasts: Bool?
    @Property(title: "Level", description: "The van's own judgement: good, low or critical") var level: String?
    @Property(title: "Low today", description: "Percent") var lowToday: Int?
    @Property(title: "High today", description: "Percent") var highToday: Int?
    @Property(title: "Used today", description: "Wh used by everything in the van since midnight") var usedTodayWh: Int?
    @Property(title: "Minutes measured", description: "How many minutes of today the energy used was measured for")
    var usedTodayMinutes: Int?
    @Property(title: "Problem", description: "A fault it reports") var problem: String?
    @Property(title: "Read at") var readAt: Date?
    @Property(title: "Old", description: "True if this isn't the current reading") var isOld: Bool

    init() {}
    init(_ b: VanSnapshot.Battery, _ day: HubDay.Series?, at: Date) {
        percent = b.soc
        capacityWh = Int((Double(b.cap) * b.v).rounded())
        leftWh = Int((b.ah * b.v).rounded())
        watts = Int((b.v * b.a).rounded())
        volts = b.v
        if b.eta?.k == "toFull" { hoursToFull = b.eta?.h }
        runsOutAt = b.runsOut?.at.map { Date(timeIntervalSince1970: $0) }
        runsOutPercent = b.runsOut?.to
        lasts = b.runsOut?.never
        level = b.level
        lowToday = day?.lo.map { Int($0) }
        highToday = day?.hi.map { Int($0) }
        usedTodayWh = today(b.usedWh, at)
        usedTodayMinutes = today(b.usedMin, at)
        problem = b.warn
        (readAt, isOld) = reading(b.age, b.freshS, at: at)
    }
}

@available(iOS 27.3, *)
struct SolarNow: TransientAppEntity {
    static let typeDisplayRepresentation: TypeDisplayRepresentation = "Solar"
    var displayRepresentation: DisplayRepresentation { .init(title: "\(watts ?? 0) W") }

    @Property(title: "Power", description: "Watts coming from the panels now") var watts: Int?
    @Property(title: "Collected today", description: "Wh collected since midnight") var collectedTodayWh: Int?
    @Property(title: "Highest today", description: "The most watts at once today") var highestTodayWatts: Int?
    @Property(title: "Charging stage", description: "The charger's: Bulk, Absorption, Float or Off") var stage: String?
    @Property(title: "Problem", description: "A fault it reports") var problem: String?
    @Property(title: "Read at") var readAt: Date?
    @Property(title: "Old", description: "True if this isn't the current reading") var isOld: Bool

    init() {}
    init(_ s: VanSnapshot.Solar, _ day: HubDay.Series?, at: Date) {
        watts = s.w
        collectedTodayWh = today(s.yieldWh, at)
        highestTodayWatts = day?.hi.map { Int($0) }
        if s.state != nil { stage = s.reading.chargeStateName }
        problem = s.warn
        (readAt, isOld) = reading(s.age, s.freshS, at: at)
    }
}

@available(iOS 27.3, *)
struct HeaterNow: TransientAppEntity {
    static let typeDisplayRepresentation: TypeDisplayRepresentation = "Heater"
    var displayRepresentation: DisplayRepresentation { .init(title: "\(state)") }

    @Property(
        title: "State", description: "What it's doing: Off, Heating, Waiting, Cooling (shutting down) or Cleaning")
    var state: String
    @Property(title: "On") var isOn: Bool
    @Property(title: "Thermostat", description: "True if it keeps a temperature, false if it runs at a fixed level")
    var thermostat: Bool
    @Property(title: "Set temperature", description: "What the thermostat keeps") var setTemperature: Int
    @Property(title: "Level", description: "1 to 5, used without the thermostat") var level: Int
    @Property(title: "Inside temperature", description: "The temperature inside the van now") var inside: Int?
    @Property(title: "Low inside today") var insideLowToday: Int?
    @Property(title: "High inside today") var insideHighToday: Int?
    @Property(title: "Unit", description: "Of every temperature here: °F or °C") var unit: String
    @Property(title: "Problem", description: "A fault it reports") var problem: String?
    @Property(title: "Read at") var readAt: Date?
    @Property(title: "Old", description: "True if this isn't the current reading") var isOld: Bool

    init() {}
    init(_ h: VanSnapshot.Heater, _ day: HubDay.Series? = nil, at: Date) {
        state = DeviceState.heater(h.status).word
        isOn = h.on
        thermostat = h.thermo
        setTemperature = h.set
        level = h.gear
        inside = h.room
        insideLowToday = day?.lo.map { Int($0) }
        insideHighToday = day?.hi.map { Int($0) }
        unit = h.f ? "°F" : "°C"
        problem = h.warn
        (readAt, isOld) = reading(h.age, h.freshS, at: at)
    }
}

@available(iOS 27.3, *)
struct FanNow: TransientAppEntity {
    static let typeDisplayRepresentation: TypeDisplayRepresentation = "Roof fan"
    var displayRepresentation: DisplayRepresentation { .init(title: "\(mode)") }

    @Property(
        title: "Mode",
        description:
            "off; vent: lid open, fan still; auto: runs by itself to cool to a temperature; manual: a set speed")
    var mode: String
    @Property(title: "Running", description: "Whether it's turning now. In auto it can be waiting") var running: Bool
    @Property(title: "Speed", description: "0 to 10") var speed: Int
    @Property(title: "Lid open") var lidOpen: Bool
    @Property(title: "Blowing out", description: "True if it blows air out of the van, false if it draws it in")
    var airOut: Bool
    @Property(title: "Auto temperature", description: "What auto keeps the van down to, in °F") var temperature: Int
    @Property(title: "Timer", description: "Minutes until it turns off. Missing if no timer is set") var minutesLeft:
        Int?
    @Property(title: "Power", description: "Watts it uses now") var watts: Int
    @Property(title: "Problem", description: "Why the last thing asked of it didn't happen") var problem: String?
    @Property(title: "Read at") var readAt: Date?
    @Property(title: "Old", description: "True if this isn't the current reading") var isOld: Bool

    init() {}
    init(_ f: VanSnapshot.Fan, at: Date) {
        mode = f.mode.rawValue
        running = f.running
        speed = f.speed
        lidOpen = f.lidOpen
        airOut = f.airOut
        temperature = f.set
        minutesLeft = f.timerS > 0 ? (f.timerS + 59) / 60 : nil
        watts = Int(f.w.rounded())
        problem = f.note.flatMap { $0.isEmpty ? nil : $0 }
        (readAt, isOld) = reading(f.age, f.freshS, at: at)
    }
}

@available(iOS 27.3, *)
struct FridgeNow: TransientAppEntity {
    static let typeDisplayRepresentation: TypeDisplayRepresentation = "Fridge"
    var displayRepresentation: DisplayRepresentation { .init(title: "\(Int(temperature)) °F") }

    @Property(title: "Temperature", description: "Inside the fridge, in °F") var temperature: Double
    @Property(title: "State", description: "The van's own judgement: cold, warm or freezing") var state: String?
    @Property(title: "Low today", description: "°F") var lowToday: Double?
    @Property(title: "Low at") var lowAt: Date?
    @Property(title: "High today", description: "°F") var highToday: Double?
    @Property(title: "High at") var highAt: Date?
    @Property(title: "Read at") var readAt: Date?
    @Property(title: "Old", description: "True if this isn't the current reading") var isOld: Bool

    init() {}
    init(_ f: VanSnapshot.Fridge, at: Date) {
        temperature = f.f
        state = f.state
        if let lo = today(f.lo, at) { (lowToday, lowAt) = (lo.f, at - lo.agoS) }
        if let hi = today(f.hi, at) { (highToday, highAt) = (hi.f, at - hi.agoS) }
        (readAt, isOld) = reading(f.age, f.freshS, at: at)
    }
}

@available(iOS 27.3, *)
struct PropaneNow: TransientAppEntity {
    static let typeDisplayRepresentation: TypeDisplayRepresentation = "Propane"
    var displayRepresentation: DisplayRepresentation { .init(title: "\(percent ?? 0) %") }

    @Property(title: "Left", description: "Percent of the tank") var percent: Int?
    @Property(title: "Pounds left") var pounds: Double?
    @Property(title: "Level", description: "The van's own judgement: good, low or critical") var level: String?
    @Property(title: "Read at") var readAt: Date?
    @Property(title: "Old", description: "True if this isn't the current reading") var isOld: Bool

    init() {}
    init(_ p: VanSnapshot.Propane, at: Date) {
        percent = p.pct
        pounds = p.lb
        level = p.level
        (readAt, isOld) = reading(p.age, p.freshS, at: at)
    }
}

@available(iOS 27.3, *)
struct AirNow: TransientAppEntity {
    static let typeDisplayRepresentation: TypeDisplayRepresentation = "Air"
    var displayRepresentation: DisplayRepresentation { .init(title: "\(word ?? "\(co2) ppm")") }

    @Property(title: "CO₂", description: "Parts per million inside the van") var co2: Int
    @Property(title: "Quality", description: "The van's own judgement: Fresh, Good, Stuffy, Poor or Bad")
    var word: String?
    @Property(title: "Humidity", description: "Percent inside the van") var humidity: Int?
    @Property(title: "Low today", description: "CO₂, ppm") var lowToday: Int?
    @Property(title: "High today", description: "CO₂, ppm") var highToday: Int?
    @Property(title: "Read at") var readAt: Date?
    @Property(title: "Old", description: "True if this isn't the current reading") var isOld: Bool

    init() {}
    init(_ a: VanSnapshot.Air, _ day: HubDay.Series?, at: Date) {
        co2 = a.co2
        word = a.word
        humidity = a.rh.map { Int($0.rounded()) }
        lowToday = day?.lo.map { Int($0) }
        highToday = day?.hi.map { Int($0) }
        (readAt, isOld) = reading(a.age, a.freshS, at: at)
    }
}

@available(iOS 27.3, *)
struct SpaceBeamNow: TransientAppEntity {
    static let typeDisplayRepresentation: TypeDisplayRepresentation = "Space Beam"
    var displayRepresentation: DisplayRepresentation { .init(title: "\(state)") }

    @Property(title: "State", description: "Online, Offline (switched off, or not reachable), Obstructed or No signal")
    var state: String
    @Property(title: "Latency", description: "Milliseconds") var latency: Int?
    @Property(title: "Power", description: "Watts it uses now") var watts: Int?
    @Property(title: "Problem", description: "A fault it reports") var problem: String?
    @Property(title: "Data used", description: "GB this billing month") var dataGB: Double?
    @Property(title: "Data limit", description: "GB a month. Missing if the plan has none") var limitGB: Double?
    @Property(title: "Billing month", description: "Its first and last day") var month: String?
    @Property(title: "Read at") var readAt: Date?
    @Property(title: "Old", description: "True if this isn't the current reading") var isOld: Bool

    init() {}
    init(_ d: VanSnapshot.Dish?, _ u: VanSnapshot.Usage?, at: Date) {
        (readAt, isOld) = reading(d?.age, d?.freshS, at: at)
        state = DeviceState.spaceBeam(d?.summary, connected: !isOld).word
        if !isOld {
            latency = d?.summary.latencyMs.map { Int($0.rounded()) }
            watts = d?.summary.powerNowW.map { Int($0.rounded()) }
            problem = d?.warn
        }
        dataGB = u?.gb
        limitGB = u?.limitGB
        if let from = u?.from, let to = u?.to { month = "\(from) to \(to)" }
    }
}

// MARK: - History

@available(iOS 27.3, *)
struct VanPast: TransientAppEntity {
    static let typeDisplayRepresentation: TypeDisplayRepresentation = "Van history"
    var displayRepresentation: DisplayRepresentation { .init(title: "\(reading)") }

    @Property(title: "Reading", description: "What this is the history of") var reading: String
    @Property(title: "Unit", description: "Of every value here, unless it says Wh") var unit: String
    @Property(title: "Readings", description: "Spread evenly over the time asked for") var points: [PastPoint]
    @Property(title: "Days", description: "Each whole day in that time, from midnight to midnight") var days: [PastDay]

    init() {}
    static func over(_ r: HistoryReading, _ from: Date, _ to: Date, _ van: SiriVan) async throws -> VanPast {
        guard let past = try? await van.history(r.theirs, from: from, to: to) else { throw SiriProblem.noHistory }
        let v = VanPast()
        v.reading = String(localized: r.name)
        v.unit = r.unit
        v.points = past.points.map(PastPoint.init)
        v.days = past.days.map(PastDay.init)
        return v
    }
}

@available(iOS 27.3, *)
struct PastPoint: TransientAppEntity {
    static let typeDisplayRepresentation: TypeDisplayRepresentation = "Reading"
    var displayRepresentation: DisplayRepresentation { .init(title: "\(value)") }
    @Property(title: "At") var at: Date
    @Property(title: "Value") var value: Double

    init() {}
    init(_ p: VanHistory.Point) {
        at = p.at
        value = p.value
    }
}

@available(iOS 27.3, *)
struct PastDay: TransientAppEntity {
    static let typeDisplayRepresentation: TypeDisplayRepresentation = "Day"
    var displayRepresentation: DisplayRepresentation {
        .init(title: "\(day.formatted(date: .abbreviated, time: .omitted))")
    }

    @Property(title: "Day", description: "Its midnight") var day: Date
    @Property(title: "Low", description: "Missing if nothing was measured") var low: Double?
    @Property(title: "Low at") var lowAt: Date?
    @Property(title: "High") var high: Double?
    @Property(title: "High at") var highAt: Date?
    @Property(title: "Collected", description: "Wh the solar panels collected") var collectedWh: Int?
    @Property(title: "Used", description: "Wh used by everything in the van. Missing if it wasn't measured") var usedWh:
        Int?
    @Property(
        title: "Minutes measured", description: "How many of the day's 1440 minutes the energy used was measured for")
    var usedMinutes: Int?

    init() {}
    init(_ d: VanHistory.Day) {
        day = d.start
        low = d.low?.value
        lowAt = d.low?.at
        high = d.high?.value
        highAt = d.high?.at
        collectedWh = d.collectedWh
        usedWh = d.usedWh
        usedMinutes = d.usedMinutes
    }
}

// MARK: - Choices

@available(iOS 27.3, *)
enum HistoryReading: String, AppEnum {
    case battery, batteryVoltage, batteryCurrent, solar, energyUsed, insideTemperature, fridge, co2, fanSpeed

    static let typeDisplayRepresentation: TypeDisplayRepresentation = "Van reading"
    static let caseDisplayRepresentations: [HistoryReading: DisplayRepresentation] = [
        .battery: "Battery charge", .batteryVoltage: "Battery voltage", .batteryCurrent: "Battery current",
        .solar: "Solar power", .energyUsed: "Power used", .insideTemperature: "Inside temperature",
        .fridge: "Fridge temperature", .co2: "CO₂", .fanSpeed: "Roof fan speed",
    ]
    var name: LocalizedStringResource { Self.caseDisplayRepresentations[self]!.title }

    var theirs: VanHistory.Reading {
        switch self {
        case .battery: .battery
        case .batteryVoltage: .batteryVolts
        case .batteryCurrent: .batteryAmps
        case .solar: .solar
        case .energyUsed: .used
        case .insideTemperature: .inside
        case .fridge: .fridge
        case .co2: .co2
        case .fanSpeed: .fanSpeed
        }
    }
    var unit: String {
        switch self {
        case .battery: "%"
        case .batteryVoltage: "V"
        case .batteryCurrent: "A, above 0 when charging"
        case .solar, .energyUsed: "W"
        case .insideTemperature: "degrees, in the heater's unit"
        case .fridge: "°F"
        case .co2: "ppm"
        case .fanSpeed: "0 (still) to 10"
        }
    }
}

@available(iOS 27.3, *)
enum FanMode: String, AppEnum {
    case off, vent, auto, manual

    static let typeDisplayRepresentation: TypeDisplayRepresentation = "Fan mode"
    static let caseDisplayRepresentations: [FanMode: DisplayRepresentation] = [
        .off: "Off", .vent: "Vent (lid open, fan still)", .auto: "Auto (cools to a temperature)",
        .manual: "Manual (a set speed)",
    ]
    var theirs: VanSnapshot.Fan.Mode {
        switch self {
        case .off: .off
        case .vent: .vent
        case .auto: .auto
        case .manual: .manual
        }
    }
}
