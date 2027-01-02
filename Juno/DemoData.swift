import Foundation
#if canImport(JunoKit)
import JunoKit
#endif

/// Demo mode: the Simulator has no hub, so Juno shows a snapshot shaped like the hub's (as the
/// firmware sends it, docs/MESSAGES.md), with small jitter so values move. Readings from the van on
/// 2026-11-29.
extension Van {
    static let isSimulator: Bool = {
        #if targetEnvironment(simulator)
        true
        #else
        false
        #endif
    }()

    /// The Simulator shows demo data, and its buttons work only the demo. With the launch argument `-liveHub` (DEBUG) it's
    /// connected to the real van, and they work the real fan and heater.
    static var useDemo: Bool {
        #if DEBUG
        if ProcessInfo.processInfo.arguments.contains("-liveHub") { return false }
        #endif
        return isSimulator
    }

    /// DEBUG launch arguments `-demoStale` / `-demoEmpty` show the out-of-range and never-seen states;
    /// `-demoWarnings` the warnings.
    enum DemoScenario { case live, stale, empty }
    static let demoScenario: DemoScenario = {
        let args = ProcessInfo.processInfo.arguments
        return args.contains("-demoStale") ? .stale : (args.contains("-demoEmpty") ? .empty : .live)
    }()

    private static let demoJSON = """
        {"battery":{"soc":100,"v":14.08,"a":0,"ah":286.7,"cap":286,"tC":17,"cells":[3525,3524,3511,3522],
                    "cycles":18,"health":100,"usedWh":310,"usedMin":680,"level":"good","eta":{"k":"full"},"runsOut":{"k":"never","to":10,"level":"good"},"age":0,"freshS":30},
         "solar":{"w":36,"state":4,"yieldWh":500,"v":14.2,"a":2.5,"err":0,"age":0,"freshS":30},
         "heater":{"state":0,"on":false,"thermo":true,"set":68,"f":true,"setLo":40,"setHi":99,"gear":3,"fault":0,"room":64,"v":12.9,
                   "alt":120,"age":0,"freshS":30},
         "propane":{"mm":140,"mmAge":0,"pct":60,"lb":6.3,"level":"good","q":3,"tC":12,"batV":2.9,"id":"AABBCC",
                    "age":0,"freshS":150},
         "fridge":{"state":"cold","f":38.1,"rh":41,"bat":96,"lo":{"f":35.2,"agoS":21600},"hi":{"f":39.4,"agoS":3600},
                   "age":0,"freshS":150},
         "air":{"co2":860,"word":"Good","level":"good","tC":18.3,"rh":47,"age":0,"freshS":30},
         "fan":{"mode":"auto","running":true,"speed":3,"lidOpen":true,"airOut":true,"set":72,"timerS":0,
                "timerSteps":[\(stride(from: 5, through: 240, by: 5).map(String.init).joined(separator: ","))],"w":8,"busy":false,"resyncing":false,"age":0,"freshS":30}}
        """

    /// One demo snapshot, with the jitter of live readings.
    static func demoSnapshot(heater: Bool = true) -> VanSnapshot {
        var s = try! JSONDecoder().decode(VanSnapshot.self, from: Data(demoJSON.utf8))
        let args = ProcessInfo.processInfo.arguments
        let amps = Double.random(in: -3.5...2.5)
        s.battery?.a = amps
        demoRunsOut(&s, args)
        s.battery?.v += Double.random(in: -0.01...0.01)
        s.solar?.w = 36 + Int.random(in: -1...1)
        s.heater?.room? += Int.random(in: -1...1)
        s.fridge?.f += Double.random(in: -0.3...0.3)
        // `-demoHeater heating|manual|waiting|cooling|cleaning`: the other states (off is the usual one).
        let states = ["heating": 1, "manual": 1, "waiting": 3, "cooling": 2, "cleaning": 4]
        if let i = args.firstIndex(of: "-demoHeater"), i + 1 < args.count, let state = states[args[i + 1]] {
            s.heater?.state = state; s.heater?.on = state == 1 || state == 3; s.heater?.thermo = args[i + 1] != "manual"
        }
        if !heater { s.heater = nil }
        // `-demoFan manual|vent|off|waiting|none`: the other states (auto is the usual one; none: not heard yet).
        if let i = args.firstIndex(of: "-demoFan"), i + 1 < args.count, var f = s.fan {
            f.running = args[i + 1] == "manual"
            f.speed = f.running ? 6 : 0; f.w = f.running ? 23 : 0; f.timerS = f.running ? 2700 : 0
            f.lidOpen = f.running || args[i + 1] == "vent"
            f.mode = .init(rawValue: args[i + 1]) ?? .auto
            s.fan = args[i + 1] == "none" ? nil : f
        }
        if args.contains("-demoWarnings") {  // each warning, as the hub words them
            s.battery?.warn = "BMS fault 0x00000004"
            s.solar?.warn = "Charger error 2: Battery voltage too high"
            s.heater?.fault = 14
            s.heater?.warn = "Fault 14: CO exceeded"
            s.fan?.note = "no change"
            s.propane?.pct = 12; s.propane?.lb = 1.3; s.propane?.level = "low"
        }
        return s
    }

    /// `-demoRunsOut days|soon|today|far|full|old|low|none`: when the battery runs out, in the hub's words. Without it, it doesn't.
    /// `full`: charging too; `old`: from an old forecast; `none`: the hub can't say.
    private static func demoRunsOut(_ s: inout VanSnapshot, _ args: [String]) {
        guard let i = args.firstIndex(of: "-demoRunsOut"), i + 1 < args.count, args[i + 1] != "never" else { return }
        let state = args[i + 1]
        s.battery?.runsOut = nil
        guard state != "none" else { return }
        let (text, hours, level) =
            switch state {
            case "days": ("Fri 3 PM", 97.0, "good")
            case "far": ("Jan 8", 180.0, "good")
            case "today", "low": ("Tue 3 AM", 13.0, "critical")
            default: ("Thu 3 AM", 61.0, "low")
            }
        let at = Date().timeIntervalSince1970 + hours * 3600, age = state == "old" ? #","forecastAge":172800"# : ""
        s.battery?.runsOut = try? JSONDecoder().decode(
            VanSnapshot.Battery.RunsOut.self,
            from: Data(
                #"{"k":"at","at":\#(at),"text":"\#(text)","to":\#(state == "low" ? 0 : 10),"level":"\#(level)"\#(age)}"#
                    .utf8))
        s.battery?.soc = state == "low" ? 8 : 86
        s.battery?.ah = state == "low" ? 23 : 246
        s.battery?.level = state == "low" ? "critical" : "good"
        s.battery?.a = state == "full" ? 3.9 : -3.9
        s.battery?.eta = try? JSONDecoder().decode(
            VanSnapshot.Battery.Eta.self,
            from: Data((state == "full" ? #"{"k":"toFull","h":7.34}"# : #"{"k":"toEmpty","h":60}"#).utf8))
    }

    // What the watch's fan and heater pages are laid out from until those are heard; they show dashes.
    private static let shapes = try! JSONDecoder().decode(VanSnapshot.self, from: Data(demoJSON.utf8))
    static let placeholderHeaterStatus = shapes.heater!.status
    static let placeholderFan = shapes.fan!
}

extension HubDay {
    /// A day like a sunny one in the van: charged by mid-morning, warm in the afternoon.
    static let demo: HubDay = {
        func wave(_ f: (Double) -> Double) -> [Double?] { (0..<48).map { $0 < 6 ? nil : f(Double($0) / 47) } }
        var fanSpeeds = [Double?](repeating: 0, count: 48)
        for (part, speed) in [(13...16, 4.0), (24...26, 5), (27...33, 8), (34...37, 5), (43...47, 3)] {
            for i in part { fanSpeeds[i] = speed }
        }
        // 5 AM to 9 PM: sun from 8 to 5, a cloud at 2.
        let sun = (0..<32).map { i -> Double? in
            let up = Double(i - 6) / 18
            return up <= 0 || up >= 1 ? 0 : 200 * sin(.pi * up) * (i == 18 ? 0.6 : 1)
        }
        return HubDay(
            battery: .init(p: wave { 70 + 29 * min(1, max(0, ($0 - 0.35) * 3)) }, lo: 70, hi: 99),
            inside: .init(p: wave { 60 + 14 * sin(.pi * $0) }, lo: 60, hi: 74),
            solar: .init(
                p: wave { max(0, 200 * sin(.pi * ($0 - 0.25) * 2)) }, lo: 0, hi: 200, today: .init(p: sun, top: 210)),
            fridge: .init(p: wave { 37 + 1.5 * sin(9 * $0) }, lo: 35, hi: 39),
            air: .init(p: wave { $0 < 0.4 ? 700 + 1600 * $0 : max(650, 1340 - 2200 * ($0 - 0.4)) }, lo: 650, hi: 1340),
            fan: .init(p: fanSpeeds, lo: 0, hi: 8))
    }()
}
