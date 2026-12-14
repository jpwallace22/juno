import Foundation

/// Velit gasoline heater over GATT (service FFE0, notify FFE1, write FFE2, write-with-response).
/// Verified on VELIT-VB52_FHJ/4/1 on 2026-11-29.
public enum Velit {
    public static let namePrefix = "VELIT"

    public enum Function: UInt8 {
        case setMode = 0x00, startup = 0x01, shutdown = 0x02, setGear = 0x07, setTemp = 0x08
        case status = 0x0A, sensors = 0x0B, firmware = 0x6A
    }

    /// 55 | LEN | 00000001 | 0000002D | FUNC | DATA | CHK16 (BE sum of all preceding bytes).
    public static func frame(_ fn: Function, _ data: [UInt8] = [0x00]) -> [UInt8] {
        var f: [UInt8] = [0x55, UInt8(11 + data.count), 0, 0, 0, 1, 0, 0, 0, 0x2D, fn.rawValue] + data
        let sum = f.reduce(UInt16(0)) { $0 &+ UInt16($1) }
        f += [UInt8(sum >> 8), UInt8(sum & 0xFF)]
        return f
    }

    public static let statusQuery = frame(.status)

    /// Heater controls (from dwestcott/velit-ble; not yet verified on this unit).
    public enum Command: Equatable, Sendable {
        case turnOn(thermostat: Bool)       // startup, data = mode (1 manual, 2 thermostat)
        case turnOff                        // shutdown
        case setMode(thermostat: Bool)
        case setTemp(Int, Unit)             // clamped to 40–99 °F / 4–37 °C
        case setGear(Int)                   // clamped to 1–5 (manual mode)


        public var frame: [UInt8] {
            switch self {
            case .turnOn(let t): Velit.frame(.startup, [t ? 0x02 : 0x01])
            case .turnOff: Velit.frame(.shutdown, [0x00])
            case .setMode(let t): Velit.frame(.setMode, [t ? 0x02 : 0x01])
            case .setTemp(let v, let u):
                Velit.frame(.setTemp, [UInt8(clamping: v)])  // sent as chosen (one byte); the heater decides
            case .setGear(let g): Velit.frame(.setGear, [UInt8(clamping: g)])
            }
        }
    }
    public static let sensorQuery = frame(.sensors)

    /// Validates AA LEN addr(8) 53 46 FUNC DATA CHK16; returns function byte and payload.
    public static func unwrap(_ b: [UInt8]) -> (function: UInt8, payload: [UInt8])? {
        guard b.count >= 16, b[0] == 0xAA, b[10] == 0x53, b[11] == 0x46 else { return nil }
        let sum = b.dropLast(2).reduce(UInt16(0)) { $0 &+ UInt16($1) }
        guard sum == UInt16(b[b.count - 2]) << 8 | UInt16(b[b.count - 1]) else { return nil }
        return (b[12], Array(b[13..<(b.count - 2)]))
    }

    public enum Unit: Sendable { case celsius, fahrenheit }

    public struct Status: Equatable, Sendable {
        public var fault: Int
        public var thermostatMode: Bool
        public var gear: Int
        public var setTemp: Int          // in `unit`
        public var unit: Unit
        public var machineState: Int

        public var stateName: String { Velit.states[machineState] ?? "State \(machineState)" }
        /// Running, or idling in thermostat overtemp standby (still "on").
        public var isOn: Bool { machineState == 1 || machineState == 3 }
        public var faultName: String? { fault == 0 ? nil : (Velit.faults[fault] ?? "Fault \(fault)") }
    }

    public struct Sensors: Equatable, Sendable {
        public var fault: Int
        public var supplyVolts: Double?
        public var roomTemp: Int?        // inlet sensor, in the heater's unit (verified vs real room temp)
        public var altitude: Int?
    }

    public static func parseStatus(_ p: [UInt8]) -> Status? {
        guard p.count >= 7 else { return nil }
        let unit: Unit = p[3] >= 61 ? .fahrenheit : .celsius
        return Status(fault: Int(p[0]), thermostatMode: p[1] == 2, gear: Int(p[2]),
                      setTemp: Int(p[3]), unit: unit, machineState: Int(p[4]))
    }

    public static func parseSensors(_ p: [UInt8], unit: Unit) -> Sensors? {
        guard p.count >= 13 else { return nil }
        func be(_ o: Int) -> Int? {
            let v = Int(p[o]) << 8 | Int(p[o + 1])
            return v == 0xFFFF ? nil : v
        }
        return Sensors(
            fault: Int(p[0]),
            supplyVolts: be(1).map { Double($0) / 10 },
            roomTemp: be(5).map { unit == .fahrenheit ? $0 - 60 : $0 - 50 },
            // Signed (below sea level: e.g. 0xFFCF = -49); 0xFFFF stays "no reading".
            altitude: be(11).map { Int(Int16(truncatingIfNeeded: $0)) }
        )
    }

    public static let states: [Int: String] = [
        0: "Standby", 1: "Running", 2: "Cooling down", 3: "Overtemp standby", 4: "Cleaning", 5: "Clean complete",
    ]
    public static let faults: [Int: String] = [
        1: "Ignition failure", 2: "Flame out", 3: "Voltage", 4: "Heat exchanger temp", 5: "Ignition sensor",
        6: "Outlet sensor", 7: "Fuel pump", 8: "Fan", 9: "Inlet sensor", 10: "Glow plug", 11: "Ambient temp",
        12: "Altitude", 13: "Fan blockage", 14: "CO exceeded", 15: "LIN comm",
    ]
}
