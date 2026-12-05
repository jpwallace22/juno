import CommonCrypto
import Foundation

/// Victron "Instant Readout" BLE advertisement decoder (SmartSolar MPPT).
/// Verified on SmartSolar MPPT 100/30 (model 0xA056) on 2026-11-29.
public enum Victron {
    public static let companyID: UInt16 = 0x02E1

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

    public enum DecodeError: Error, Equatable { case notInstantReadout, keyMismatch, notSolar, crypto }

    /// Parses the payload that follows the 2-byte company ID in manufacturer data.
    /// Layout: [0..1] prefix (0x10 ..), [2..3] model LE, [4] record type, [5..6] IV LE, [7] key[0], [8...] ciphertext.
    public static func decode(payload p: [UInt8], key: [UInt8]) throws -> (model: UInt16, reading: SolarReading) {
        guard p.count >= 9, p[0] == 0x10 else { throw DecodeError.notInstantReadout }
        guard key.count == 16, p[7] == key[0] else { throw DecodeError.keyMismatch }
        let model = UInt16(p[2]) | UInt16(p[3]) << 8
        guard p[4] == 0x01 else { throw DecodeError.notSolar }
        let iv = UInt16(p[5]) | UInt16(p[6]) << 8
        guard let plain = aesCTR(Array(p[8...]), key: key, iv: iv) else { throw DecodeError.crypto }
        return (model, parseSolar(plain))
    }

    /// Convenience for CoreBluetooth's kCBAdvDataManufacturerData (company ID included, little-endian).
    public static func decode(manufacturerData d: Data, key: [UInt8]) throws -> (model: UInt16, reading: SolarReading)? {
        let b = [UInt8](d)
        guard b.count > 2, UInt16(b[0]) | UInt16(b[1]) << 8 == companyID else { return nil }
        return try decode(payload: Array(b[2...]), key: key)
    }

    static func parseSolar(_ p: [UInt8]) -> SolarReading {
        var r = BitReader(bytes: p)
        var s = SolarReading()
        let cs = r.unsigned(8), er = r.unsigned(8)
        s.chargeState = cs == 0xFF ? nil : Int(cs)
        s.error = er == 0xFF ? nil : Int(er)
        let v = r.signed(16); if v != 0x7FFF { s.batteryVolts = Double(v) / 100 }
        let a = r.signed(16); if a != 0x7FFF { s.batteryAmps = Double(a) / 10 }
        let y = r.unsigned(16); if y != 0xFFFF { s.yieldTodayWh = Int(y) * 10 }
        let w = r.unsigned(16); if w != 0xFFFF { s.pvWatts = Int(w) }
        let l = r.unsigned(9); if l != 0x1FF { s.loadAmps = Double(l) / 10 }
        return s
    }

    /// AES-128-CTR with a 128-bit little-endian counter starting at `iv`.
    static func aesCTR(_ input: [UInt8], key: [UInt8], iv: UInt16) -> [UInt8]? {
        var counter = [UInt8](repeating: 0, count: 16)
        counter[0] = UInt8(iv & 0xFF); counter[1] = UInt8(iv >> 8)
        var out = [UInt8](); out.reserveCapacity(input.count)
        var offset = 0
        while offset < input.count {
            var ks = [UInt8](repeating: 0, count: 16)
            var moved = 0
            let status = CCCrypt(CCOperation(kCCEncrypt), CCAlgorithm(kCCAlgorithmAES), CCOptions(kCCOptionECBMode),
                                 key, key.count, nil, counter, 16, &ks, 16, &moved)
            guard status == kCCSuccess else { return nil }
            for i in 0..<min(16, input.count - offset) { out.append(input[offset + i] ^ ks[i]) }
            offset += 16
            for i in 0..<16 { counter[i] &+= 1; if counter[i] != 0 { break } }
        }
        return out
    }
}

/// LSB-first bit reader (Victron bit-packed records).
struct BitReader {
    let bytes: [UInt8]
    var pos = 0

    mutating func unsigned(_ n: Int) -> UInt32 {
        var v: UInt32 = 0
        for i in 0..<n {
            let byte = pos / 8, bit = pos % 8
            if byte < bytes.count, (bytes[byte] >> bit) & 1 == 1 { v |= 1 << i }
            pos += 1
        }
        return v
    }

    mutating func signed(_ n: Int) -> Int32 {
        let v = unsigned(n)
        return v & (1 << (n - 1)) != 0 ? Int32(Int64(v) - (Int64(1) << n)) : Int32(v)
    }
}
