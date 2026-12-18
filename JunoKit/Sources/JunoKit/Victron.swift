import Foundation

/// The solar charger's reading (Victron SmartSolar MPPT), as the hub reads it and sends it.
public enum Victron {

    public struct SolarReading: Equatable, Sendable {
        public var chargeState: Int?
        public var error: Int?
        public var batteryVolts: Double?
        public var batteryAmps: Double?
        public var yieldTodayWh: Int?
        public var pvWatts: Int?
        public var loadAmps: Double?

        public init() {}

        public var chargeStateName: String {
            guard let s = chargeState else { return "—" }
            return Victron.chargeStates[s] ?? "State \(s)"
        }
    }

    public static let chargeStates: [Int: String] = [
        0: "Off", 2: "Fault", 3: "Bulk", 4: "Absorption", 5: "Float", 6: "Storage",
        7: "Equalize", 245: "Starting", 246: "Repeated absorption", 247: "Recondition",
        248: "BatterySafe", 252: "External control",
    ]

    /// Plain-language description of each charge stage.
    public static let chargeStateDescriptions: [Int: String] = [
        0: "Not charging: not enough sun, or the charger is off.",
        2: "The charger has stopped because of a fault.",
        3: "Charging with all the power the panels can give.",
        4: "Battery is nearly full; holding a high voltage to top it off.",
        5: "Battery is full; holding a lower voltage to keep it there.",
        6: "Battery is full and idle; holding a reduced voltage.",
        245: "The charger is starting up.",
        252: "Charging is controlled by another device.",
    ]

    /// Common charger error codes (Victron MPPT error list).
    public static let errorDescriptions: [Int: String] = [
        2: "Battery voltage too high", 17: "Charger too hot", 18: "Charger over-current",
        20: "Bulk time limit reached", 26: "Terminals overheated", 33: "Solar voltage too high",
        34: "Solar current too high", 38: "Input shutdown (battery over-voltage)", 39: "Input shutdown",
    ]
}
