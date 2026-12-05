import Foundation

/// Starlink dish, read over the van's Wi-Fi from its local gRPC-Web endpoint (the one Starlink's
/// web dashboard uses). Nothing goes over the internet. The API is unofficial; field numbers were
/// read from a Starlink Mini by reflection (API version 45, firmware 2026.11.16) on 2026-12-03.
/// Only the fields Juno shows are decoded; anything missing simply comes back nil.
public enum Starlink {
    public static let endpoint = URL(string: "http://192.168.100.1:9201/SpaceX.API.Device.Device/Handle")!

    /// gRPC-Web frames for `Request { get_status = 1004 {} }` and `Request { get_history = 1007 {} }`.
    public static let statusRequest: [UInt8] = [0, 0, 0, 0, 3, 0xE2, 0x3E, 0]
    public static let historyRequest: [UInt8] = [0, 0, 0, 0, 3, 0xFA, 0x3E, 0]

    public struct Status: Equatable, Sendable {
        public var uptimeS: Double = 0
        public var latencyMs: Double?
        public var dropRate: Double?
        public var downlinkBps: Double?
        public var fractionObstructed: Double?
        public var timeObstructed: Double?
        public var currentlyObstructed = false
        public var obstructionMapValid = false
        public var snrAboveNoiseFloor = false
        public var disablementCode: Int?
        /// Field numbers of alerts that are on (see `alertNames`).
        public var alerts: [Int] = []
    }

    public struct Outage: Equatable, Sendable {
        public var cause: Int
        public var durationS: Double
    }

    /// The dish's last ~15 minutes, one sample per second, oldest first.
    public struct History: Equatable, Sendable {
        public var latencyMs: [Double] = []
        public var dropRate: [Double] = []
        public var powerW: [Double] = []
        public var outages: [Outage] = []
    }

    public enum DecodeError: Error { case notGRPCWeb, grpcStatus(String), missingResponse }

    public static func decodeStatus(_ body: Data) throws -> Status {
        let msg = try field(2004, of: try grpcWebMessage(body))
        var s = Status()
        var r = Reader(msg)
        while let (f, v) = r.next() {
            switch (f, v) {
            case (2, .bytes(let b)):
                var d = Reader(b)
                while let (g, w) = d.next() { if g == 1, case .varint(let u) = w { s.uptimeS = Double(u) } }
            case (1003, .fixed32(let x)): s.dropRate = Double(x)
            case (1004, .bytes(let b)):
                var d = Reader(b)
                while let (g, w) = d.next() {
                    switch (g, w) {
                    case (1, .fixed32(let x)): s.fractionObstructed = Double(x)
                    case (5, .varint(let u)): s.currentlyObstructed = u != 0
                    case (9, .fixed32(let x)): s.timeObstructed = Double(x)
                    case (11, .varint(let u)): s.obstructionMapValid = u != 0
                    default: break
                    }
                }
            case (1005, .bytes(let b)):
                var d = Reader(b)
                while let (g, w) = d.next() { if case .varint(let u) = w, u != 0 { s.alerts.append(g) } }
            case (1007, .fixed32(let x)): s.downlinkBps = Double(x)
            case (1009, .fixed32(let x)): s.latencyMs = Double(x)
            case (1018, .varint(let u)): s.snrAboveNoiseFloor = u != 0
            case (1024, .varint(let u)): s.disablementCode = Int(u)
            default: break
            }
        }
        return s
    }

    public static func decodeHistory(_ body: Data) throws -> History {
        let msg = try field(2006, of: try grpcWebMessage(body))
        var current: UInt64 = 0
        var latency: [Float] = [], drop: [Float] = [], power: [Float] = []
        var outages: [Outage] = []
        var r = Reader(msg)
        while let (f, v) = r.next() {
            switch (f, v) {
            case (1, .varint(let u)): current = u
            case (1001, _): drop += floats(v)
            case (1002, _): latency += floats(v)
            case (1010, _): power += floats(v)
            case (1009, .bytes(let b)):
                var d = Reader(b)
                var o = Outage(cause: 0, durationS: 0)
                while let (g, w) = d.next() {
                    if g == 1, case .varint(let u) = w { o.cause = Int(u) }
                    if g == 3, case .varint(let u) = w { o.durationS = Double(u) / 1e9 }
                }
                outages.append(o)
            default: break
            }
        }
        return History(latencyMs: ordered(latency, current: current), dropRate: ordered(drop, current: current),
                       powerW: ordered(power, current: current), outages: outages)
    }

    /// The history arrays are ring buffers; `current` counts samples ever written.
    static func ordered(_ ring: [Float], current: UInt64) -> [Double] {
        let n = ring.count
        guard n > 0 else { return [] }
        if current < UInt64(n) { return ring.prefix(Int(current)).map(Double.init) }
        let start = Int(current % UInt64(n))
        return (ring[start...] + ring[..<start]).map(Double.init)
    }

    // MARK: Names

    public static let outageNames: [Int: String] = [
        1: "Starting up", 2: "Stowed", 3: "Overheated", 4: "No schedule", 5: "No satellites",
        6: "Obstructed", 7: "No downlink", 8: "Network", 9: "Moving", 10: "Cable test",
        11: "Sleeping", 13: "Searching sky", 14: "RF off",
    ]

    public static let alertNames: [Int: String] = [
        1: "Motors stuck", 2: "Shut down: too hot", 3: "Slowed: too hot", 4: "Unexpected location",
        5: "Not level", 6: "Slow Ethernet", 8: "Update pending", 9: "Melting snow",
        10: "Power supply too hot", 11: "Power-save sleep", 16: "Low motor current",
        17: "Weaker signal than expected", 18: "Slow Ethernet", 19: "Obstruction map reset",
        20: "Water in dish", 21: "Water in router", 23: "No Ethernet link",
    ]

    // MARK: gRPC-Web and protobuf

    /// First data frame of a gRPC-Web response (5-byte header: flag, big-endian length).
    static func grpcWebMessage(_ body: Data) throws -> [UInt8] {
        let b = [UInt8](body)
        var i = 0
        while i + 5 <= b.count {
            let flag = b[i]
            let len = Int(b[i + 1]) << 24 | Int(b[i + 2]) << 16 | Int(b[i + 3]) << 8 | Int(b[i + 4])
            guard i + 5 + len <= b.count else { break }
            let payload = Array(b[(i + 5)..<(i + 5 + len)])
            if flag & 0x80 != 0 {   // trailers
                let text = String(decoding: payload, as: UTF8.self)
                if let line = text.split(separator: "\r\n").first(where: { $0.hasPrefix("grpc-status:") }),
                   line.trimmingCharacters(in: .whitespaces) != "grpc-status: 0" {
                    throw DecodeError.grpcStatus(text)
                }
            } else {
                return payload
            }
            i += 5 + len
        }
        throw DecodeError.notGRPCWeb
    }

    private static func field(_ number: Int, of msg: [UInt8]) throws -> ArraySlice<UInt8> {
        var r = Reader(msg[...])
        while let (f, v) = r.next() { if f == number, case .bytes(let b) = v { return b } }
        throw DecodeError.missingResponse
    }

    private static func floats(_ v: Reader.Value) -> [Float] {
        switch v {
        case .fixed32(let x): return [x]
        case .bytes(let b):   // packed
            let a = Array(b)
            return stride(from: 0, to: a.count - 3, by: 4).map {
                Float(bitPattern: UInt32(a[$0]) | UInt32(a[$0 + 1]) << 8 | UInt32(a[$0 + 2]) << 16 | UInt32(a[$0 + 3]) << 24)
            }
        default: return []
        }
    }

    /// Minimal protobuf wire-format reader.
    struct Reader {
        enum Value { case varint(UInt64), fixed64(UInt64), fixed32(Float), bytes(ArraySlice<UInt8>) }
        private let b: ArraySlice<UInt8>
        private var i: Int

        init(_ bytes: ArraySlice<UInt8>) { b = bytes; i = bytes.startIndex }
        init(_ bytes: [UInt8]) { self.init(bytes[...]) }

        private mutating func varint() -> UInt64? {
            var result: UInt64 = 0, shift: UInt64 = 0
            while i < b.endIndex, shift < 64 {
                let byte = b[i]; i += 1
                result |= UInt64(byte & 0x7F) << shift
                if byte & 0x80 == 0 { return result }
                shift += 7
            }
            return nil
        }

        mutating func next() -> (Int, Value)? {
            guard i < b.endIndex, let key = varint() else { return nil }
            let field = Int(key >> 3)
            switch key & 7 {
            case 0: return varint().map { (field, .varint($0)) }
            case 1:
                guard i + 8 <= b.endIndex else { return nil }
                var u: UInt64 = 0
                for k in 0..<8 { u |= UInt64(b[i + k]) << (8 * UInt64(k)) }
                i += 8
                return (field, .fixed64(u))
            case 2:
                guard let len = varint(), i + Int(len) <= b.endIndex else { return nil }
                let slice = b[i..<(i + Int(len))]
                i += Int(len)
                return (field, .bytes(slice))
            case 5:
                guard i + 4 <= b.endIndex else { return nil }
                let u = UInt32(b[i]) | UInt32(b[i + 1]) << 8 | UInt32(b[i + 2]) << 16 | UInt32(b[i + 3]) << 24
                i += 4
                return (field, .fixed32(Float(bitPattern: u)))
            default: return nil
            }
        }
    }
}

// MARK: - What the card and sheet show

extension Starlink {
    public struct Summary: Codable, Equatable, Sendable {
        public enum State: String, Codable, Sendable { case online, obstructed, noSignal, offline, accountIssue }

        public var state: State
        /// Average over the last 15 seconds of successful pings.
        public var latencyMs: Double?
        /// Share of time connected since the dish started (start-up itself not counted).
        public var upFraction: Double?
        public var dishUptimeS: Double
        /// Share of time obstructed since the dish started; nil until the dish's map is ready.
        public var obstructedFraction: Double?
        /// Average ping loss over the last 15 minutes.
        public var packetLoss: Double?
        public var downlinkBps: Double?
        public var powerNowW: Double?
        public var powerAvgW: Double?
        public var powerMinW: Double?
        public var powerMaxW: Double?
        public var dropouts: [Dropout]
        public var alert: String?

        public struct Dropout: Codable, Equatable, Sendable {
            public var cause: String
            public var count: Int
            public var seconds: Double
        }

        public var stateName: String {
            switch state {
            case .online: "Online"
            case .obstructed: "Obstructed"
            case .noSignal: "No signal"
            case .offline: "Offline"
            case .accountIssue: "Account issue"
            }
        }
    }

    public static func summary(status s: Status, history h: History?) -> Summary {
        func mean(_ a: some Collection<Double>) -> Double? { a.isEmpty ? nil : a.reduce(0, +) / Double(a.count) }

        let state: Summary.State
        if let code = s.disablementCode, code != 1 { state = .accountIssue }
        else if s.currentlyObstructed { state = .obstructed }
        else if (s.dropRate ?? 0) >= 1 { state = s.snrAboveNoiseFloor ? .offline : .noSignal }
        else { state = .online }

        var latency = s.latencyMs.flatMap { $0 > 0 ? $0 : nil }
        if let h {
            let n = min(h.latencyMs.count, h.dropRate.count)
            let recent = zip(h.latencyMs.prefix(n).suffix(15), h.dropRate.prefix(n).suffix(15)).filter { $0.1 < 1 && $0.0 > 0 }.map(\.0)
            latency = mean(recent) ?? latency
        }

        let dropouts = Dictionary(grouping: (h?.outages ?? []).filter { $0.cause != 1 }, by: \.cause)
            .map { Summary.Dropout(cause: outageNames[$0.key] ?? "Other", count: $0.value.count,
                                   seconds: $0.value.reduce(0) { $0 + $1.durationS }) }
            .sorted { $0.seconds > $1.seconds }
        let down = dropouts.reduce(0) { $0 + $1.seconds }
        let up = h != nil && s.uptimeS > 0 ? max(0, min(1, 1 - down / s.uptimeS)) : nil

        let power = h?.powerW.filter { $0 > 0 } ?? []
        return Summary(
            state: state, latencyMs: latency, upFraction: up, dishUptimeS: s.uptimeS,
            obstructedFraction: s.obstructionMapValid ? s.timeObstructed : nil,
            packetLoss: h.flatMap { mean($0.dropRate) }, downlinkBps: s.downlinkBps,
            powerNowW: mean(power.suffix(15)), powerAvgW: mean(power), powerMinW: power.min(), powerMaxW: power.max(),
            dropouts: dropouts, alert: s.alerts.compactMap { alertNames[$0] }.first)
    }
}
