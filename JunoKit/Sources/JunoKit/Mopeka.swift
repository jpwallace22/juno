import Foundation

/// Mopeka Pro Check propane level sensor. It never connects: each BLE advertisement carries the
/// reading as manufacturer data under Nordic's company ID (0x0059).
/// Format and LPG coefficients follow ESPHome's `mopeka_pro_check` component.
public enum Mopeka {
    public static let companyID: UInt16 = 0x0059

    public enum Quality: Int, Sendable, Comparable {
        case zero, low, medium, high
        public static func < (a: Quality, b: Quality) -> Bool { a.rawValue < b.rawValue }
        public var name: String { ["None", "Poor", "Fair", "Good"][rawValue] }
    }

    public struct Reading: Equatable, Sendable {
        public var sensorType: UInt8
        public var batteryVolts: Double
        public var temperatureC: Int
        /// Height of liquid propane above the sensor.
        public var levelMM: Double
        public var quality: Quality
        /// True while the SYNC button is held: how a sensor is claimed as yours.
        public var syncPressed: Bool
        /// Last 3 bytes of the sensor's address, repeated in the payload because iOS hides addresses.
        /// Mopeka's guide recommends it as the sensor ID; it's the same on every phone and watch.
        public var sensorID: String = ""
        /// Gravity along the sensor's X and Y axes, in G. Near 0 when it sits flat; the
        /// accelerometer saturates at about ±0.125 G (≈7°). For a bubble level while seating it.
        public var tiltX: Double = 0
        public var tiltY: Double = 0

        /// Tilt from flat, in degrees.
        public var tiltDegrees: Double {
            let g = min(1, (tiltX * tiltX + tiltY * tiltY).squareRoot())
            return asin(g) * 180 / .pi
        }

        /// CR2032 scale, as in ESPHome.
        public var batteryPercent: Int { Int(max(0, min(100, (batteryVolts - 2.2) / 0.65 * 100))) }
        public var temperatureF: Int { Int((Double(temperatureC) * 9 / 5 + 32).rounded()) }
        /// Below medium quality the level isn't trustworthy (sensor not seated, or tank nearly empty).
        public var levelTrusted: Bool { quality >= .medium }
    }

    /// Pro Check (0x03), Lippert (0x06), Pro Plus (0x08), Pro Check Universal (0x0C, the van's): all bottom-up LPG.
    static let lpgTypes: Set<UInt8> = [0x03, 0x06, 0x08, 0x0C]
    static let lpgCoefficients = (0.573045, -0.002822, -0.00000535)

    /// `manufacturerData` as CoreBluetooth gives it: 2-byte company ID (little-endian), then 10 bytes.
    public static func decode(manufacturerData m: Data) -> Reading? {
        let b = [UInt8](m)
        guard b.count == 12, UInt16(b[0]) | UInt16(b[1]) << 8 == companyID else { return nil }
        return decode(payload: Array(b[2...]))
    }

    public static func decode(payload p: [UInt8]) -> Reading? {
        guard p.count == 10, lpgTypes.contains(p[0]) else { return nil }
        let rawTemp = Double(p[2] & 0x7F)
        let rawLevel = Double((Int(p[4]) << 8 | Int(p[3])) & 0x3FFF)
        let c = lpgCoefficients
        return Reading(
            sensorType: p[0],
            batteryVolts: Double(p[1] & 0x7F) / 32,
            temperatureC: Int(p[2] & 0x7F) - 40,
            levelMM: rawLevel * (c.0 + c.1 * rawTemp + c.2 * rawTemp * rawTemp),
            quality: Quality(rawValue: Int(p[4] >> 6)) ?? .zero,
            syncPressed: p[2] & 0x80 != 0,
            sensorID: p[5...7].map { String(format: "%02X", $0) }.joined(),
            tiltX: Double(Int8(bitPattern: p[8])) / 1024,
            tiltY: Double(Int8(bitPattern: p[9])) / 1024)
    }

    /// Turns liquid height into a fill level for one tank (treated as straight-sided).
    public struct Tank: Sendable {
        public var emptyMM: Double
        public var fullMM: Double
        public var capacityLb: Double
        public init(emptyMM: Double, fullMM: Double, capacityLb: Double) {
            self.emptyMM = emptyMM; self.fullMM = fullMM; self.capacityLb = capacityLb
        }
        public func fraction(_ mm: Double) -> Double { max(0, min(1, (mm - emptyMM) / (fullMM - emptyMM))) }
        public func pounds(_ mm: Double) -> Double { fraction(mm) * capacityLb }
    }
}
