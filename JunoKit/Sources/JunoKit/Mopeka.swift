import Foundation

/// The propane sensor's reading (Mopeka Pro Check), as the hub reads it and sends it.
public enum Mopeka {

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
}
