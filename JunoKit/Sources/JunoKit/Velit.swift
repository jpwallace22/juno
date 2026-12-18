import Foundation

/// The Velit gasoline heater: its status and sensors as the hub reads them (firmware: the heater over
/// GATT) and sends them, and the commands Juno asks the hub to send it.
public enum Velit {
    /// Heater controls, sent to the hub (which sends them on as chosen; the heater decides).
    public enum Command: Equatable, Sendable {
        case turnOn(thermostat: Bool)
        case turnOff
        case setMode(thermostat: Bool)
        case setTemp(Int, Unit)             // in the heater's unit
        case setGear(Int)                   // manual mode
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

    public static let states: [Int: String] = [
        0: "Standby", 1: "Running", 2: "Cooling down", 3: "Overtemp standby", 4: "Cleaning", 5: "Clean complete",
    ]
    public static let faults: [Int: String] = [
        1: "Ignition failure", 2: "Flame out", 3: "Voltage", 4: "Heat exchanger temp", 5: "Ignition sensor",
        6: "Outlet sensor", 7: "Fuel pump", 8: "Fan", 9: "Inlet sensor", 10: "Glow plug", 11: "Ambient temp",
        12: "Altitude", 13: "Fan blockage", 14: "CO exceeded", 15: "LIN comm",
    ]
}
