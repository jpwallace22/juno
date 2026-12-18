import Foundation

/// The fridge sensor's reading (Shelly BLU H&T, BTHome v2), as the hub reads it and sends it.
public enum BTHome {

    public struct Reading: Equatable, Sendable {
        public var temperatureC: Double?
        public var humidityPercent: Double?
        public var batteryPercent: Int?
        public var packetID: Int?
        public var buttonPressed = false

        public init() {}
        public var temperatureF: Double? { temperatureC.map { $0 * 9 / 5 + 32 } }
    }
}
