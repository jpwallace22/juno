import Foundation

/// Redodo / LiTime-family BMS over GATT (service FFE0, notify FFE1, write FFE2).
/// Verified on R-12280BNN200 (12V 280Ah) on 2026-11-29.
public enum Redodo {
    public static let namePrefix = "R-12"
    public static let pollCommand: [UInt8] = [0x00, 0x00, 0x04, 0x01, 0x13, 0x55, 0xAA, 0x17]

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

        /// Time to full/empty at the present current. Below ~0.3 A the battery is treated as steady.
        public var estimate: Estimate {
            let threshold = 0.3
            if amps > threshold {
                if socPercent >= 100 { return .full }
                return .toFull(hours: max(Double(capacityAh) - remainingAh, 0) / amps)
            }
            if amps < -threshold { return .toEmpty(hours: min(remainingAh, Double(capacityAh)) / -amps) }
            return socPercent >= 100 ? .full : .steady
        }
        public var cellDeltaMillivolts: Int { (cellMillivolts.max() ?? 0) - (cellMillivolts.min() ?? 0) }
    }

    /// Accumulates notification chunks and emits complete, checksum-valid frames.
    public struct FrameAssembler: Sendable {
        private var buf: [UInt8] = []
        public init() {}

        public mutating func append(_ chunk: [UInt8]) -> [UInt8]? {
            buf += chunk
            if buf.count >= 2, buf[0] != 0 || buf[1] != 0 { buf.removeAll(); return nil }
            guard buf.count >= 4 else { return nil }
            let total = Int(buf[2]) + 4
            guard buf.count >= total else { return nil }
            let frame = Array(buf[..<total])
            buf.removeAll()
            let sum = frame.dropLast().reduce(UInt8(0), &+)
            return sum == frame.last ? frame : nil
        }
    }

    public static func parse(_ f: [UInt8]) -> Reading? {
        guard f.count >= 100 else { return nil }
        func u16(_ o: Int) -> Int { Int(f[o]) | Int(f[o + 1]) << 8 }
        func i16(_ o: Int) -> Int { Int(Int16(bitPattern: UInt16(u16(o)))) }
        func u32(_ o: Int) -> UInt32 { UInt32(u16(o)) | UInt32(u16(o + 2)) << 16 }
        let cells = (0..<16).map { u16(16 + 2 * $0) }.filter { $0 != 0 }
        return Reading(
            volts: Double(u16(12)) / 1000,
            amps: Double(Int32(bitPattern: u32(48))) / 1000,
            socPercent: u16(90),
            remainingAh: Double(u16(62)) / 100,
            capacityAh: Int(u32(64) / 100),
            cellMillivolts: cells,
            cellTempC: i16(52),
            mosfetTempC: i16(54),
            cycles: Int(u32(96)),
            healthPercent: Int(u32(92)),
            faultFlags: u32(76)
        )
    }
}
