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
                    "cycles":18,"health":100,"level":"good","eta":{"k":"full"},"age":0,"freshS":30},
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
        // Time left as the hub would send it for this current (firmware readings.cpp).
        s.battery?.eta = try? JSONDecoder().decode(
            VanSnapshot.Battery.Eta.self,
            from: Data(
                (amps < -0.3 ? #"{"k":"toEmpty","h":\#(286.7 / -amps)}"# : #"{"k":"full"}"#).utf8))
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

    // Shapes for skeleton screens (shown redacted) when a device has never been heard.
    private static let shapes = try! JSONDecoder().decode(VanSnapshot.self, from: Data(demoJSON.utf8))
    static let placeholderBattery = shapes.battery!.reading
    static let placeholderHeaterStatus = shapes.heater!.status
    static let placeholderHeaterSensors = shapes.heater!.sensors
    static let placeholderPropane = shapes.propane!.reading
    static let placeholderFridge = shapes.fridge!.reading
    static let placeholderFan = shapes.fan!
    static let placeholderSolar = shapes.solar!.reading
}
