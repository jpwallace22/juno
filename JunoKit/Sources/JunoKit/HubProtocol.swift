import Foundation

/// The hub's Bluetooth service for Juno (docs/MESSAGES.md, "Over Bluetooth"): UUIDs and message framing. The same
/// rules as the hub's C++ (`firmware/lib/core/framing`), tested the same way.
public enum HubService {
    public static let service = "7B2D0001-0E1D-4586-9787-30944A426A07"
    public static let rx = "7B2D0002-0E1D-4586-9787-30944A426A07"  // app → hub, write
    public static let tx = "7B2D0003-0E1D-4586-9787-30944A426A07"  // hub → app, notify
    public static let glance = "7B2D0004-0E1D-4586-9787-30944A426A07"  // read, no session
}

/// A JSON message split into chunks that each fit one BLE write or notification. Each chunk starts
/// with 3 bytes: message number (wraps), chunk index (0-based), chunk count (1–255).
public enum HubFraming {
    public static let header = 3
    public static let maxMessage = 16 * 1024

    /// Chunks of at most `maxChunk` bytes, header included. Empty if it can't fit in 255 chunks, is
    /// over `maxMessage`, or `maxChunk` leaves no room for payload.
    public static func split(number: UInt8, message: Data, maxChunk: Int) -> [Data] {
        guard maxChunk > header, message.count <= maxMessage else { return [] }
        let per = maxChunk - header
        let count = message.isEmpty ? 1 : (message.count + per - 1) / per
        guard count <= 255 else { return [] }
        let bytes = [UInt8](message)
        return (0..<count).map { i in
            let start = min(i * per, bytes.count), end = min(start + per, bytes.count)
            return Data([number, UInt8(i), UInt8(count)] + bytes[start..<end])
        }
    }

    /// Joins chunks back into messages. A new message number while one is incomplete drops the
    /// incomplete one; malformed or out-of-order chunks drop the message in progress.
    public struct Reassembler {
        private var active = false
        private var number: UInt8 = 0, next: UInt8 = 0, count: UInt8 = 0
        private var buffer = Data()

        public init() {}

        /// Adds one chunk; returns the whole message once its last chunk arrives.
        public mutating func add(_ chunk: Data) -> Data? {
            let c = [UInt8](chunk)
            guard c.count >= HubFraming.header, c[2] != 0, c[1] < c[2] else { return drop() }
            if c[1] == 0 {
                active = true; number = c[0]; count = c[2]; next = 0; buffer = Data()
            } else if !active || c[0] != number || c[1] != next || c[2] != count {
                return drop()
            }
            guard buffer.count + c.count - HubFraming.header <= HubFraming.maxMessage else { return drop() }
            buffer.append(contentsOf: c[HubFraming.header...])
            next += 1
            guard next == count else { return nil }
            active = false
            defer { buffer = Data() }
            return buffer
        }

        private mutating func drop() -> Data? {
            active = false
            buffer = Data()
            return nil
        }
    }
}

/// The messages Juno sends the hub over Bluetooth (the rest are the server's: `ServerMessage`).
public enum HubMessage {
    /// Signs in (the same app token the server checks) and starts the snapshot stream.
    /// `install`: the phone's install of Juno (its push registration), so the hub can tell the server
    /// which phone showed a problem itself over Bluetooth.
    public static func hello(token: String, client: String, app: String, install: String? = nil) -> Data {
        var m: [String: Any] = ["t": "hello", "token": token, "client": client, "app": app]
        if let install { m["install"] = install }
        return (try? JSONSerialization.data(withJSONObject: m)) ?? Data()
    }

    /// The phone showed this problem itself (the Bluetooth backup). `episode` is for an older hub.
    public static func told(id: String, episode: Int) -> Data {
        (try? JSONSerialization.data(withJSONObject: ["t": "told", "id": id, "episode": episode])) ?? Data()
    }

    /// Snapshots every 5 s (foreground) or not (background, where only problems matter).
    public static func live(_ on: Bool) -> Data {
        (try? JSONSerialization.data(withJSONObject: ["t": "live", "on": on])) ?? Data()
    }

    /// The message type of a decoded JSON message, e.g. "welcome" or "settings".
    public static func type(of message: Data) -> String? {
        (try? JSONSerialization.jsonObject(with: message) as? [String: Any])?["t"] as? String
    }
}

/// Whether Juno wants live updates (it's on screen), kept across connections. Signing in turns them on
/// at the hub, so a sign-in in the background has to be followed by `live` off. Each call returns the
/// message to send, if any.
public struct HubLive {
    private var wanted = true
    private var signedIn = false

    public init() {}

    /// Juno came on screen or left it.
    public mutating func set(_ on: Bool) -> Data? {
        wanted = on
        return signedIn ? HubMessage.live(on) : nil
    }

    /// The hub accepted the sign-in.
    public mutating func welcomed() -> Data? {
        signedIn = true
        return wanted ? nil : HubMessage.live(false)
    }

    /// What's wanted now, to say again; nil when not signed in.
    public var current: Data? { signedIn ? HubMessage.live(wanted) : nil }

    /// The connection is gone; what's wanted stays.
    public mutating func lost() { signedIn = false }
}

/// The hub's `glance` characteristic (docs/MESSAGES.md, "Glance"): 34 bytes, little-endian, readable
/// without signing in. For the watch complication. A reading whose age is 0xFFFF is unknown (nil).
public struct HubGlance: Equatable, Sendable {
    public struct Battery: Equatable, Sendable {
        public var percent: Int, volts: Double, amps: Double, age: TimeInterval
        public var level: String?  // the hub's: "good", "low", "critical"; nil from an older hub
    }
    public struct Heater: Equatable, Sendable {
        public var state: Int, on: Bool, thermostat: Bool, fahrenheit: Bool, setTemp: Int
        public var room: Int?  // nil: it answered, but not with its sensors
        public var age: TimeInterval
    }
    public var version: Int
    public var at: Date?  // the hub's clock (nil before it has synced)
    public var battery: Battery?
    public var heater: Heater?
    public var fridgeF: Double?, fridgeAge: TimeInterval?
    public var propanePercent: Int?, propaneAge: TimeInterval?
    public var solarW: Int?, solarAge: TimeInterval?
    public var serverConnected: Bool, watching: Bool
    public var fan: Fan?  // nil: its board was never heard, or an older hub
    public struct Fan: Equatable, Sendable {
        public var on: Bool  // anything but Off, so its lid open too
        public var busy: Bool  // still getting there
        public var age: TimeInterval
    }

    public init?(_ data: Data) {
        let b = [UInt8](data)
        guard b.count >= 31 else { return nil }
        func u16(_ i: Int) -> Int { Int(b[i]) | Int(b[i + 1]) << 8 }
        func i16(_ i: Int) -> Int { Int(Int16(bitPattern: UInt16(u16(i)))) }
        func age(_ i: Int) -> TimeInterval? { u16(i) == 0xFFFF ? nil : TimeInterval(u16(i)) }
        version = Int(b[0])
        let t = UInt32(b[1]) | UInt32(b[2]) << 8 | UInt32(b[3]) << 16 | UInt32(b[4]) << 24
        at = t == 0 ? nil : Date(timeIntervalSince1970: TimeInterval(t))
        battery = age(10).map {
            Battery(
                percent: Int(b[5]), volts: Double(u16(6)) / 100, amps: Double(i16(8)) / 10, age: $0,
                level: [1: "good", 2: "low", 3: "critical"][b[29]])
        }
        heater = age(16).map {
            Heater(
                state: Int(b[12]), on: b[13] & 1 != 0, thermostat: b[13] & 2 != 0, fahrenheit: b[13] & 4 != 0,
                setTemp: Int(b[14]), room: b[15] == 0x80 ? nil : Int(Int8(bitPattern: b[15])), age: $0)
        }
        fridgeAge = age(20); fridgeF = fridgeAge.map { _ in Double(i16(18)) / 10 }
        propaneAge = age(23); propanePercent = propaneAge.map { _ in Int(b[22]) }
        solarAge = age(27); solarW = solarAge.map { _ in u16(25) }
        serverConnected = b[30] & 1 != 0
        watching = b[30] & 2 != 0
        if b.count >= 34 { fan = age(32).map { Fan(on: b[31] & 1 != 0, busy: b[31] & 2 != 0, age: $0) } }
    }
}
