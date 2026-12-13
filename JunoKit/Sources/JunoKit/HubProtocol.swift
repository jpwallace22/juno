import Foundation

/// The hub's Bluetooth service for Juno (docs/HUB-FIRST.md §3): UUIDs and message framing. The same
/// rules as the hub's C++ (`firmware/lib/core/framing`), tested the same way.
public enum HubService {
    public static let service = "7B2D0001-0E1D-4586-9787-30944A426A07"
    public static let rx = "7B2D0002-0E1D-4586-9787-30944A426A07"      // app → hub, write
    public static let tx = "7B2D0003-0E1D-4586-9787-30944A426A07"      // hub → app, notify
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
    public static func hello(token: String, client: String, app: String) -> Data {
        (try? JSONSerialization.data(withJSONObject: ["t": "hello", "token": token, "client": client, "app": app])) ?? Data()
    }

    /// The message type of a decoded JSON message, e.g. "welcome" or "settings".
    public static func type(of message: Data) -> String? {
        (try? JSONSerialization.jsonObject(with: message) as? [String: Any])?["t"] as? String
    }
}
