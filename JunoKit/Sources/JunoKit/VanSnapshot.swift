import Foundation

/// What the hub sends through the Juno server (docs/MESSAGES.md): one object per card, each with its
/// age in seconds. Built by the hub's firmware (`firmware/src/uplink.cpp`); the field names are short
/// because they travel over Starlink. `reading` turns each into the device's reading type
/// (JunoKit's Redodo, Velit, Victron, Mopeka, BTHome), which the screens show.
public struct VanSnapshot: Codable, Equatable, Sendable {
    public var battery: Battery?
    public var solar: Solar?
    public var heater: Heater?
    public var propane: Propane?
    public var fridge: Fridge?
    public var starlink: Dish?
    /// Space Beam's data this billing month, by Starlink's own count.
    public var usage: Usage?
    /// The hub's CO2 sensor (the new hub only).
    public var air: Air?
    /// The roof fan, once the hub is told the van has one.
    public var fan: Fan?
    /// How the last presses went.
    public var presses: PressReport?

    /// All of it the hub's, dates included ("Dec 4": Starlink's days, whatever the phone's timezone).
    public struct Usage: Codable, Equatable, Sendable {
        /// Missing until Starlink has answered.
        public var gb: Double?
        /// Missing: a plan with no limit.
        public var limitGB: Double?
        public var pct: Double?
        public var from: String?
        public var to: String?
        /// Starlink no longer takes the hub's sign-in.
        public var ended: Bool?
        public var age: Double?
        public var freshS: Double?
        public init(
            gb: Double? = nil, limitGB: Double? = nil, pct: Double? = nil, from: String? = nil, to: String? = nil,
            ended: Bool? = nil, age: Double? = nil, freshS: Double? = nil
        ) {
            self.gb = gb; self.limitGB = limitGB; self.pct = pct; self.from = from; self.to = to
            self.ended = ended; self.age = age; self.freshS = freshS
        }
    }

    public struct Air: Codable, Equatable, Sendable {
        public var co2: Int
        /// The hub's words and level: "Fresh", "Good", "Stuffy", "Poor", "Bad"; "good", "low", "critical".
        public var word: String?
        public var level: String?
        /// The same sensor's temperature (°C) and relative humidity (%).
        public var tC: Double?
        public var rh: Double?
        public var age: Double?
        public var freshS: Double?
        public init(
            co2: Int, word: String? = nil, level: String? = nil, tC: Double? = nil, rh: Double? = nil,
            age: Double? = nil, freshS: Double? = nil
        ) {
            self.co2 = co2; self.word = word; self.level = level; self.tC = tC; self.rh = rh
            self.age = age; self.freshS = freshS
        }
        /// Fahrenheit, for the screens.
        public var tempF: Double? { tC.map { $0 * 9 / 5 + 32 } }
    }

    /// The roof fan as the hub knows it (docs/MESSAGES.md, "Snapshot"): shown as is, worked out nowhere else.
    public struct Fan: Codable, Equatable, Sendable {
        public enum Mode: String, Codable, Sendable {
            case off, vent, auto, manual
            case unknown  // a newer hub's
            public init(from decoder: Decoder) throws {
                self = Mode(rawValue: try decoder.singleValueContainer().decode(String.self)) ?? .unknown
            }
        }
        public var mode: Mode
        public var running: Bool  // false in Auto: standby
        public var speed: Int  // 0 stopped, 1-10
        public var lidOpen: Bool
        public var airOut: Bool
        public var set: Int  // °F, what Auto aims for
        public var timerS: Int  // time left; 0: none
        public var timerSteps: [Int]?  // minutes, the choices the hub offers
        public var w: Double
        public var busy: Bool  // still getting there
        public var resyncing: Bool
        public var note: String?  // why the last request didn't happen
        public var age: Double?
        public var freshS: Double?
    }

    public struct Battery: Codable, Equatable, Sendable {
        public var soc: Int
        public var v: Double
        public var a: Double
        public var ah: Double
        public var cap: Int
        public var tC: Int
        public var cells: [Int]?
        public var fault: UInt32?
        public var cycles: Int?
        public var health: Int?
        /// Used since midnight by everything in the van, Wh, and the minutes of the day it was measured for.
        public var usedWh: Int?
        public var usedMin: Int?
        /// The hub's answers (firmware readings.h): "good" / "low" / "critical", and time to full or empty at the present current.
        public var level: String?
        public var eta: Eta?

        public struct Eta: Codable, Equatable, Sendable {
            public var k: String  // "full", "steady", "toFull", "toEmpty"
            public var h: Double?  // hours, for toFull / toEmpty
        }
        /// Seconds until it's full, at the present current. Only while it's charging.
        public var fullIn: TimeInterval? { eta?.k == "toFull" ? eta?.h.map { $0 * 3600 } : nil }

        /// When it runs out, by the forecast and the van's usual use. Missing: the hub can't say.
        public var runsOut: RunsOut?

        /// The words and the colour are the hub's too.
        public struct RunsOut: Codable, Equatable, Sendable {
            public var k: String  // "never", "at"
            public var at: Double?  // Unix seconds
            public var text: String?  // "Thu 3 AM", "Jan 8"
            public var to: Int?  // %: what it counts down to
            public var level: String?  // "good", "low", "critical"
            public var forecastAge: Double?  // seconds, only once the forecast is old
            public var never: Bool { k == "never" }
        }
        public var age: Double?
        /// How long this reading stays fresh, on the hub's schedule (s). Older: shown as old.
        public var freshS: Double?
        /// A fault the device reports, worded by the hub (firmware readings.h): every screen shows it as is.
        public var warn: String?

        public var reading: Redodo.Reading {
            Redodo.Reading(
                volts: v, amps: a, socPercent: soc, remainingAh: ah, capacityAh: cap,
                cellMillivolts: cells ?? [], cellTempC: tC, mosfetTempC: tC, cycles: cycles ?? 0,
                healthPercent: health ?? 0, faultFlags: fault ?? 0)
        }
    }

    public struct Solar: Codable, Equatable, Sendable {
        public var w: Int?
        public var state: Int?
        public var yieldWh: Int?
        public var v: Double?
        public var a: Double?
        public var err: Int?
        public var loadA: Double?
        public var age: Double?
        /// How long this reading stays fresh, on the hub's schedule (s). Older: shown as old.
        public var freshS: Double?
        /// A fault the device reports, worded by the hub (firmware readings.h): every screen shows it as is.
        public var warn: String?

        public var reading: Victron.SolarReading {
            var r = Victron.SolarReading()
            r.pvWatts = w
            r.chargeState = state
            r.yieldTodayWh = yieldWh
            r.batteryVolts = v
            r.batteryAmps = a
            r.error = err
            r.loadAmps = loadA
            return r
        }
    }

    public struct Heater: Codable, Equatable, Sendable {
        public var state: Int
        public var on: Bool
        public var thermo: Bool
        public var set: Int
        public var f: Bool
        /// The ends of what the heater takes, in its unit: where holding − or + stops.
        public var setLo: Int?
        public var setHi: Int?
        public var gear: Int
        public var fault: Int
        public var room: Int?
        public var v: Double?
        public var alt: Int?
        public var age: Double?
        /// How long this reading stays fresh, on the hub's schedule (s). Older: shown as old.
        public var freshS: Double?
        /// A fault the device reports, worded by the hub (firmware readings.h): every screen shows it as is.
        public var warn: String?
        /// Asked of it, by anyone, and not there yet.
        public var want: Want?
        public struct Want: Codable, Equatable, Sendable {
            public var on: Bool?, thermo: Bool?, set: Int?, gear: Int?
        }

        public var status: Velit.Status {
            Velit.Status(
                fault: fault, thermostatMode: thermo, gear: gear, setTemp: set,
                unit: f ? .fahrenheit : .celsius, machineState: state, isOn: on,
                takes: setLo.flatMap { lo in setHi.flatMap { lo <= $0 ? lo...$0 : nil } })
        }
        public var sensors: Velit.Sensors {
            Velit.Sensors(fault: fault, supplyVolts: v, roomTemp: room, altitude: alt)
        }
    }

    public struct Propane: Codable, Equatable, Sendable {
        /// Latest trusted (≥ 2 stars) level, and how old it is.
        public var mm: Double?
        public var mmAge: Double?
        /// The tank's fill (%) and pounds left, worked out on the hub from its full mark.
        public var pct: Int?
        public var lb: Double?
        public var level: String?  // the hub's: "good" / "low" / "critical"
        public var q: Int
        public var tC: Int
        public var batV: Double
        public var tx: Double?
        public var ty: Double?
        public var id: String?
        public var age: Double?
        /// How long this reading stays fresh, on the hub's schedule (s). Older: shown as old.
        public var freshS: Double?

        public var reading: Mopeka.Reading {
            Mopeka.Reading(
                sensorType: 0x0C, batteryVolts: batV, temperatureC: tC, levelMM: mm ?? 0,
                quality: Mopeka.Quality(rawValue: q) ?? .zero, syncPressed: false,
                sensorID: id ?? "", tiltX: tx ?? 0, tiltY: ty ?? 0)
        }
    }

    public struct Fridge: Codable, Equatable, Sendable {
        /// The hub's: "cold", "warm" (above 40 °F) or "freezing" (below 33 °F).
        public var state: String?
        /// Today's low and high, from the hub's history (°F, and seconds ago).
        public var lo: Extreme?
        public var hi: Extreme?
        public struct Extreme: Codable, Equatable, Sendable {
            public var f: Double
            public var agoS: Double
        }
        public var f: Double
        public var rh: Double?
        public var bat: Int?
        public var age: Double?
        /// How long this reading stays fresh, on the hub's schedule (s). Older: shown as old.
        public var freshS: Double?

        public var reading: BTHome.Reading {
            var r = BTHome.Reading()
            r.temperatureC = (f - 32) * 5 / 9
            r.humidityPercent = rh
            r.batteryPercent = bat
            return r
        }
    }

    /// The dish summary the hub computes (same shape as `Starlink.Summary`), plus its age.
    public struct Dish: Codable, Equatable, Sendable {
        public var summary: Starlink.Summary
        public var age: Double?
        /// How long this reading stays fresh, on the hub's schedule (s). Older: shown as old.
        public var freshS: Double?
        /// A fault the device reports, worded by the hub (firmware readings.h): every screen shows it as is.
        public var warn: String?

        private enum Key: String, CodingKey { case age, freshS, warn }

        public init(from decoder: Decoder) throws {
            summary = try Starlink.Summary(from: decoder)
            let c = try decoder.container(keyedBy: Key.self)
            age = try c.decodeIfPresent(Double.self, forKey: .age)
            freshS = try c.decodeIfPresent(Double.self, forKey: .freshS)
            warn = try c.decodeIfPresent(String.self, forKey: .warn)
        }

        public func encode(to encoder: Encoder) throws {
            try summary.encode(to: encoder)
            var c = encoder.container(keyedBy: Key.self)
            try c.encodeIfPresent(age, forKey: .age)
            try c.encodeIfPresent(freshS, forKey: .freshS)
            try c.encodeIfPresent(warn, forKey: .warn)
        }
    }
}

extension VanSnapshot {
    /// When a reading was taken: the snapshot's time minus the reading's age.
    public static func readingDate(at: Date, age: Double?) -> Date? {
        age.map { at.addingTimeInterval(-$0) }
    }
}

/// The hub's own health, sent with every snapshot (docs/MESSAGES.md, "Health").
public struct HubHealth: Codable, Equatable, Sendable {
    public var fw: String?
    /// Seconds since the hub started.
    public var up: Double?
    /// Why it last restarted ("power on", "software", "task watchdog", "brownout", "crash", …).
    public var reset: String?
    public var heapKB: Int?
    /// The lowest free memory since it started: the number to watch for a slow leak.
    public var heapLowKB: Int?
    public var psramKB: Int?
    public var chipC: Double?
    /// Minutes of history it's holding.
    public var history: Int?
    /// Wi-Fi signal (dBm).
    public var wifi: Int?
    /// False while a new firmware hasn't yet proven itself (it rolls back if it can't).
    public var confirmed: Bool?
    /// Bluetooth signal at the hub per device ("battery", "solar", "heater", "propane", "fridge"), dBm.
    public var rssi: [String: Int]?

    public init() {}

    /// Restart reasons worth flagging.
    public var restartWasAProblem: Bool {
        guard let r = reset else { return false }
        return ["crash", "task watchdog", "interrupt watchdog", "watchdog", "brownout"].contains(r)
    }
}

/// Messages from the Juno server to the app (docs/MESSAGES.md).
public enum ServerMessage: Equatable, Sendable {
    case state(snapshot: VanSnapshot?, at: Date?, lastSeen: Date?, hubOnline: Bool, health: HubHealth?, hub: HubHeard)
    case snap(at: Date, snapshot: VanSnapshot, health: HubHealth?)
    case hub(online: Bool, lastSeen: Date?)
    /// The server couldn't pass a press on, so it never happens.
    case refused(PressRefused)
    /// The hub's settings (it owns them), over Bluetooth or relayed by the server.
    case settings(HubSettings)
    /// The hub's last 24 hours, for the cards' sparklines, over Bluetooth or relayed by the server.
    case day(HubDay)
    /// The hub's notification catalogue (the switches in the Hub sheet).
    case problemKinds([ProblemKind])
    /// Problems the hub sends the phone itself while Starlink is off (the Bluetooth backup), with its boot id.
    case problems(boot: String, [ProblemNotice])
    case other

    public static func decode(_ data: Data) -> ServerMessage {
        struct Envelope: Decodable {
            var t: String
            var snapshot: VanSnapshot?
            var s: VanSnapshot?
            var at: Double?
            var lastSeen: Double?
            var hubOnline: Bool?
            var online: Bool?
            var health: HubHealth?
            var h: HubHealth?
            var id: String?
            var why: String?
            var heardMs: Double?
            var askedMs: Double?
        }
        let date = { (s: Double?) in s.map { Date(timeIntervalSince1970: $0) } }
        guard let e = try? JSONDecoder().decode(Envelope.self, from: data) else { return .other }
        switch e.t {
        case "state":
            return .state(
                snapshot: e.snapshot, at: date(e.at), lastSeen: date(e.lastSeen),
                hubOnline: e.hubOnline ?? false, health: e.health,
                hub: HubHeard(heardMs: e.heardMs, askedMs: e.askedMs))
        case "snap":
            guard let s = e.s, let at = date(e.at) else { return .other }
            return .snap(at: at, snapshot: s, health: e.h)
        case "hub":
            return .hub(online: e.online ?? false, lastSeen: date(e.lastSeen))
        case "settings":
            return (try? JSONDecoder().decode(HubSettings.self, from: data)).map { .settings($0) } ?? .other
        case "refused":
            return .refused(PressRefused(id: e.id ?? "", why: e.why ?? "", lastSeen: date(e.lastSeen)))
        case "day":
            return (try? JSONDecoder().decode(HubDay.self, from: data)).map { .day($0) } ?? .other
        case "problems":
            struct Problems: Decodable { var boot: String; var changes: [ProblemNotice] }
            return (try? JSONDecoder().decode(Problems.self, from: data)).map { .problems(boot: $0.boot, $0.changes) }
                ?? .other
        case "problemKinds":
            struct Kinds: Decodable { var kinds: [ProblemKind] }
            return (try? JSONDecoder().decode(Kinds.self, from: data)).map { .problemKinds($0.kinds) } ?? .other
        default:
            return .other
        }
    }
}

/// `GET /snapshot`: the latest snapshot the server holds, for the hub card and quick checks.
public struct ServerSnapshot: Codable, Equatable, Sendable {
    public var snapshot: VanSnapshot?
    public var at: Double?
    public var lastSeen: Double?
    public var hubOnline: Bool
    public var health: HubHealth?
    /// The server's clock, Unix ms.
    public var now: Int64?
    public var heardMs: Double?
    public var askedMs: Double?

    public var heard: HubHeard { .init(heardMs: heardMs, askedMs: askedMs) }
}

/// How long ago the server heard the hub, and since when it's been asking it to speak: nil if never, or not.
public struct HubHeard: Equatable, Sendable {
    public var heardMs: Double?, askedMs: Double?

    public init(heardMs: Double? = nil, askedMs: Double? = nil) { self.heardMs = heardMs; self.askedMs = askedMs }

    /// As a way to the hub, by this device's clock.
    public func way(online: Bool, at now: Date = .now) -> HubSession.Way {
        let ago = { (ms: Double?) in ms.map { now - $0 / 1000 } }
        return .init(online ? .up : .none, heard: ago(heardMs), asked: ago(askedMs))
    }
}

/// Something to ask of the heater or the fan, through the hub. `made`: when, by the clock of whoever checks it (docs/MESSAGES.md,
/// "A press's time").
public protocol HubCommand {
    func message(id: String, made: Int64) throws -> Data
    var logged: String { get }
}

extension Velit.Command {
    /// The heater command as the hub expects it from Juno: sent on exactly as given.
    public var remote: RemoteHeaterCommand {
        switch self {
        case .turnOn(let t): RemoteHeaterCommand(on: true, thermostat: t)
        case .turnOff: RemoteHeaterCommand(on: false)
        case .setMode(let t): RemoteHeaterCommand(thermostat: t)
        case .setTemp(let v, _): RemoteHeaterCommand(temp: v)  // as chosen: no limits (the heater decides)
        case .setGear(let g): RemoteHeaterCommand(gear: g)
        }
    }
}

public struct RemoteHeaterCommand: HubCommand, Codable, Equatable, Sendable {
    public var on: Bool?
    public var thermostat: Bool?
    public var temp: Int?
    public var gear: Int?

    public init(on: Bool? = nil, thermostat: Bool? = nil, temp: Int? = nil, gear: Int? = nil) {
        self.on = on
        self.thermostat = thermostat
        self.temp = temp
        self.gear = gear
    }

    /// `{"t":"cmd","id":…,"made":…,"heater":{…}}`
    public func message(id: String, made: Int64) throws -> Data {
        struct Cmd: Encodable {
            var t = "cmd"; var id: String; var made: Int64; var heater: RemoteHeaterCommand
        }
        return try JSONEncoder().encode(Cmd(id: id, made: made, heater: self))
    }
}

/// What to ask of the roof fan: a state to be in, any combination (docs/MESSAGES.md, "Commands").
public struct RemoteFanCommand: HubCommand, Codable, Equatable, Sendable {
    public var mode: VanSnapshot.Fan.Mode?
    public var speed: Int?
    public var airOut: Bool?
    public var lidOpen: Bool?
    public var set: Int?
    public var timer: Int?  // minutes; 0 cancels it
    public var resync: Bool?

    public init(
        mode: VanSnapshot.Fan.Mode? = nil, speed: Int? = nil, airOut: Bool? = nil, lidOpen: Bool? = nil,
        set: Int? = nil, timer: Int? = nil, resync: Bool? = nil
    ) {
        self.mode = mode; self.speed = speed; self.airOut = airOut; self.lidOpen = lidOpen
        self.set = set; self.timer = timer; self.resync = resync
    }

    /// `{"t":"cmd","id":…,"made":…,"fan":{…}}`
    public func message(id: String, made: Int64) throws -> Data {
        struct Cmd: Encodable {
            var t = "cmd"; var id: String; var made: Int64; var fan: RemoteFanCommand
        }
        return try JSONEncoder().encode(Cmd(id: id, made: made, fan: self))
    }
}

/// The last 24 hours, as the hub works it out (its screen draws the same): one series per card,
/// `bucketMin`-minute points oldest first (nil where unknown), and the lowest and highest single
/// reading since midnight. Battery %, inside in the heater's unit, solar W, fridge °F, air CO2 ppm, fan speed. Juno draws it; it
/// computes nothing.
public struct HubDay: Codable, Equatable, Sendable {
    public struct Series: Codable, Equatable, Sendable {
        public var p: [Double?]
        public var lo: Double?
        public var hi: Double?
        /// Solar's alone: today from 5 AM to 9 PM, in half hours (nil: no reading, or still to come), and the watts at full
        /// height. Nil from an older hub, and until the hub knows the time.
        public struct Today: Codable, Equatable, Sendable {
            public var p: [Double?]
            public var top: Double
            public init(p: [Double?], top: Double) { self.p = p; self.top = top }
        }
        public var today: Today?
        public init(p: [Double?], lo: Double? = nil, hi: Double? = nil, today: Today? = nil) {
            self.p = p; self.lo = lo; self.hi = hi; self.today = today
        }
        /// Anything to draw: at least two known points.
        public var drawable: Bool { p.compactMap { $0 }.count >= 2 }
    }
    public var bucketMin: Int
    /// When the day the lows, highs and solar's total are for starts and ends, Unix seconds.
    public var from: Double?
    public var to: Double?
    public var battery: Series?
    public var inside: Series?
    public var solar: Series?
    public var fridge: Series?
    public var air: Series?
    public var fan: Series?
    /// Space Beam's data by day, for the billing month.
    public struct Usage: Codable, Equatable, Sendable {
        public var days: [Double]  // GB, so far
        public var length: Int  // days in the month
        public var hi: Double
        /// When the first day began, Unix seconds: midnight UTC, as Starlink counts days. Nil from an older hub.
        public var start: Double?
        public init(days: [Double], length: Int, hi: Double, start: Double? = nil) {
            self.days = days; self.length = length; self.hi = hi; self.start = start
        }
    }
    public var usage: Usage?
    public init(
        bucketMin: Int = 30, from: Double? = nil, to: Double? = nil, battery: Series? = nil, inside: Series? = nil,
        solar: Series? = nil, fridge: Series? = nil,
        air: Series? = nil, fan: Series? = nil, usage: Usage? = nil
    ) {
        self.bucketMin = bucketMin; self.from = from; self.to = to; self.battery = battery; self.inside = inside;
        self.solar = solar;
        self.fridge = fridge
        self.air = air; self.fan = fan; self.usage = usage
    }
}

extension HubDay {
    /// The day its lows, highs and total are for: "today"; or "Sunday", then "Dec 20", when the hub hasn't been heard since.
    public func name(now: Date = .now) -> String {
        guard let from, let to, now.timeIntervalSince1970 >= to else { return "today" }
        let day = Date(timeIntervalSince1970: (from + to) / 2)
        let recent = now.timeIntervalSince1970 - to < 6 * 86400
        return day.formatted(recent ? .dateTime.weekday(.wide) : .dateTime.month(.abbreviated).day())
    }
}

// A finger on a graph: which of the hub's points is under it, and when that was.
extension HubDay {
    /// The point nearest `across` (0 the graph's left edge, 1 its right).
    public static func point(at across: Double, of count: Int) -> Int {
        max(0, min(count - 1, Int((across * Double(count - 1)).rounded())))
    }
    /// When a point was: the graph is 24 hours wide and ends at `end`.
    public static func time(of point: Int, of count: Int, endingAt end: Date) -> Date {
        end - 86400 * (1 - Double(point) / Double(max(1, count - 1)))
    }
}

extension HubDay.Usage {
    /// The day under `across` (0 to 1), or the latest one past it; nil with none yet.
    public func day(at across: Double) -> Int? {
        days.isEmpty ? nil : max(0, min(days.count - 1, Int(across * Double(length))))
    }
    /// "Dec 16"; nil from a hub that doesn't send when the month began.
    public func name(of day: Int) -> String? {
        guard let start else { return nil }
        var style = Date.FormatStyle.dateTime.month(.abbreviated).day()
        style.timeZone = .gmt
        return Date(timeIntervalSince1970: start + Double(day) * 86400).formatted(style)
    }
}

/// The hub's settings as Juno uses them (the hub keeps more; unknown fields are ignored here).
public struct HubSettings: Codable, Equatable, Sendable {
    public var v: Int
    /// Notifications switched off, by key (absent or true: on). The hub keeps them; every phone agrees.
    public var notify: [String: Bool]?
    /// The version its times belong to. The same as `v`: the hub keeps when each setting was changed.
    public var timesV: Int?

    /// The edit that turns one notification on or off: that switch alone, so another phone's change to another one stands.
    /// An older hub takes only the whole map. `off`: every one switched off, this one included if it is.
    public static func switching(_ key: String, on: Bool, off: Set<String>, last: HubSettings?) -> [String: Any] {
        if let last, last.timesV == last.v { return ["notifySet": [key: on]] }
        return ["notify": Dictionary(uniqueKeysWithValues: off.map { ($0, false) })]
    }
}

/// One problem change, as the hub words it (docs/NOTIFICATIONS.md): Juno shows it as is.
public struct ProblemNotice: Codable, Equatable, Sendable {
    public var episode: Int
    public var type: String  // "started", "cleared", "reminder"
    public var key: String
    public var title: String
    public var tap: String
    public var level: String  // "silent", "normal", "timeSensitive"
    public var text: String
    public var late: String?
    /// The notification's name: the same as the push's, so either replaces the other.
    public func identifier(boot: String) -> String { "\(key).\(id(boot: boot))" }
    /// The problem's own id, for as long as it lasts. `boot`: the start of the hub it began in.
    public func id(boot: String) -> String { "\(boot).\(episode)" }
}

/// One notification in the hub's catalogue, and where its switch sits (docs/NOTIFICATIONS.md):
/// Juno lists them as the hub sends them, grouped, knowing none by name.
public struct ProblemKind: Codable, Equatable, Sendable, Identifiable {
    public var key: String
    public var title: String
    public var level: String
    public var tap: String
    public var group: String?
    public var groupTitle: String?
    public var name: String?
    public var id: String { key }
    public init(
        key: String, title: String, level: String, tap: String, group: String? = nil, groupTitle: String? = nil,
        name: String? = nil
    ) {
        self.key = key; self.title = title; self.level = level; self.tap = tap
        self.group = group; self.groupTitle = groupTitle; self.name = name
    }
}
