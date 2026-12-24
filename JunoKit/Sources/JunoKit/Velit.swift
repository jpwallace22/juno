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
        /// The set temperatures it takes, from the hub.
        public var takes: ClosedRange<Int>?

        public var stateName: String { Velit.states[machineState] ?? "State \(machineState)" }
        /// Holding − or + goes on from `temp`: it stops at the ends of what the heater takes. A tap always goes on.
        public func goesOn(from temp: Int, up: Bool) -> Bool {
            guard let takes else { return false }
            return up ? temp < takes.upperBound : temp > takes.lowerBound
        }
        /// Running, or idling in thermostat overtemp standby (still "on").
        public var isOn: Bool { machineState == 1 || machineState == 3 }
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
}
