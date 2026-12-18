import Foundation

/// The Redodo battery's reading, as the hub reads it (firmware: the BMS over GATT) and sends it.
public enum Redodo {

    public struct Reading: Equatable, Sendable {
        public var volts: Double
        public var amps: Double            // + charging, − discharging (offset unverified under load)
        public var socPercent: Int
        public var remainingAh: Double
        public var capacityAh: Int
        public var cellMillivolts: [Int]
        public var cellTempC: Int
        public var mosfetTempC: Int
        public var cycles: Int
        public var healthPercent: Int
        public var faultFlags: UInt32

        public var watts: Double { volts * amps }

        public enum Estimate: Equatable, Sendable {
            case full, steady
            case toFull(hours: Double)
            case toEmpty(hours: Double)
        }

            public var cellDeltaMillivolts: Int { (cellMillivolts.max() ?? 0) - (cellMillivolts.min() ?? 0) }
    }
}
