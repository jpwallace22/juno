import Foundation

/// BTHome v2 advertisement decoder (bthome.io), as broadcast by the Shelly BLU H&T ZB in the fridge.
/// The sensor isn't connected to: every advertisement carries the reading as service data
/// under UUID 0xFCD2. Shelly sends temperature, humidity and battery every 60 s,
/// and straight away when its button is pressed.
public enum BTHome {
    public static let serviceUUID = "FCD2"
    /// Advertised name of the Shelly BLU H&T family ("SBHT-…").
    public static let shellyHTNamePrefix = "SBHT"

    public struct Reading: Equatable, Sendable {
        public var temperatureC: Double?
        public var humidityPercent: Double?
        public var batteryPercent: Int?
        public var packetID: Int?
        public var buttonPressed = false

        public init() {}
        public var temperatureF: Double? { temperatureC.map { $0 * 9 / 5 + 32 } }
    }

    public enum DecodeError: Error, Equatable { case tooShort, unsupportedVersion, encrypted }

    /// Parses the service data for UUID 0xFCD2: one device-info byte, then (object ID, value) pairs.
    /// Unknown object IDs end the parse; everything read before them is kept.
    public static func decode(_ data: [UInt8]) throws -> Reading {
        guard let info = data.first else { throw DecodeError.tooShort }
        guard info >> 5 == 2 else { throw DecodeError.unsupportedVersion }
        // Bit 0: payload encrypted (a passkey was set in the Shelly app).
        guard info & 0x01 == 0 else { throw DecodeError.encrypted }

        var r = Reading()
        var i = 1
        while i < data.count {
            let id = data[i]
            i += 1
            let size: Int
            if id == 0x53 || id == 0x54 {   // text / raw: length-prefixed
                guard i < data.count else { break }
                size = 1 + Int(data[i])
            } else if let s = objectSizes[id] {
                size = s
            } else {
                break
            }
            guard i + size <= data.count else { break }
            let v = Array(data[i..<i + size])
            i += size
            switch id {
            case 0x00: r.packetID = Int(v[0])
            case 0x01: r.batteryPercent = Int(v[0])
            case 0x02: r.temperatureC = Double(int16(v)) * 0.01
            case 0x03: r.humidityPercent = Double(uint16(v)) * 0.01
            case 0x2E: r.humidityPercent = Double(v[0])
            case 0x3A: r.buttonPressed = v[0] != 0
            case 0x45: r.temperatureC = Double(int16(v)) * 0.1
            case 0x57: r.temperatureC = Double(Int8(bitPattern: v[0]))
            default: break
            }
        }
        return r
    }

    private static func int16(_ v: [UInt8]) -> Int16 { Int16(bitPattern: uint16(v)) }
    private static func uint16(_ v: [UInt8]) -> UInt16 { UInt16(v[0]) | UInt16(v[1]) << 8 }

    /// Value sizes in bytes for BTHome v2 object IDs (needed to step over objects Juno doesn't use).
    static let objectSizes: [UInt8: Int] = {
        var s: [UInt8: Int] = [
            0x00: 1, 0x01: 1, 0x02: 2, 0x03: 2, 0x04: 3, 0x05: 3, 0x06: 2, 0x07: 2, 0x08: 2, 0x09: 1,
            0x0A: 3, 0x0B: 3, 0x0C: 2, 0x0D: 2, 0x0E: 2, 0x12: 2, 0x13: 2, 0x14: 2,
            0x2E: 1, 0x2F: 1, 0x3A: 1, 0x3C: 2, 0x3D: 2, 0x3E: 4, 0x3F: 2,
            0x40: 2, 0x41: 2, 0x42: 3, 0x43: 2, 0x44: 2, 0x45: 2, 0x46: 1, 0x47: 2, 0x48: 2, 0x49: 2,
            0x4A: 2, 0x4B: 3, 0x4C: 4, 0x4D: 4, 0x4E: 4, 0x4F: 4, 0x50: 4, 0x51: 2, 0x52: 2,
            0x55: 4, 0x56: 2, 0x57: 1, 0x58: 1, 0x59: 1, 0x5A: 2, 0x5B: 4, 0x5C: 4, 0x5D: 2,
            0x5E: 2, 0x5F: 2, 0x60: 1, 0x61: 2,
            0xF0: 2, 0xF1: 4, 0xF2: 3,
        ]
        for id in UInt8(0x0F)...UInt8(0x2D) where s[id] == nil { s[id] = 1 }   // binary sensors
        return s
    }()
}
