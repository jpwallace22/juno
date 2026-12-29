import CryptoKit
import Foundation

/// An app's side of signing in to the hub over Bluetooth, once per connection (docs/MESSAGES.md, "Signing in"): each side proves
/// it has the key, and never sends it. Tested on the hub's own examples (firmware/test/fixtures/sign-in.json).
public struct BluetoothSignIn {
    public struct Proof: Equatable {
        public var message: Data
        /// The hub's uptime when it answered, ms.
        public var up: Int64
    }

    public let hello: Data
    private let key: SymmetricKey
    private var seals: SymmetricKey?
    private var count: UInt32 = 0

    /// Nil if the key isn't 64 hex digits. `install`: the phone's install of Juno (its push registration), so the hub can tell the
    /// server which phone showed a problem itself.
    public init?(key: String, client: String, app: String, install: String? = nil) {
        var hello = ["t": "hello", "n": Self.hex(SymmetricKey(size: .bits128).withUnsafeBytes { Data($0) })]
        hello["client"] = client; hello["app"] = app; hello["install"] = install
        guard let data = try? JSONEncoder().encode(hello) else { return nil }
        self.init(key: key, hello: data)
    }

    init?(key: String, hello: Data) {
        guard let bytes = Self.bytes(key), bytes.count == 32 else { return nil }
        self.key = SymmetricKey(data: bytes)
        self.hello = hello
    }

    public static func isProve(_ message: Data) -> Bool { message.starts(with: Data(#"{"t":"prove""#.utf8)) }

    /// What to answer the hub's `prove` with; nil if it doesn't have our key. Nothing in it is used before that's checked.
    public mutating func proof(_ prove: Data) -> Proof? {
        struct Prove: Decodable { var up: Int64 }
        let json = Data(prove.dropLast(SHA256.byteCount))
        let transcript = Data(
            SHA256.hash(data: Self.littleEndian(hello.count) + hello + Self.littleEndian(json.count) + json))
        guard
            HMAC<SHA256>.isValidAuthenticationCode(
                prove.suffix(SHA256.byteCount), authenticating: Data("juno hub 1".utf8) + transcript, using: key),
            let said = try? JSONDecoder().decode(Prove.self, from: json)
        else { return nil }
        let mac = { [key] (words: String) in
            Data(HMAC<SHA256>.authenticationCode(for: Data(words.utf8) + transcript, using: key))
        }
        seals = SymmetricKey(data: mac("juno seal 1"))
        return .init(message: Data(#"{"t":"proof","mac":"\#(Self.hex(mac("juno app 1")))"}"#.utf8), up: said.up)
    }

    /// A message as the hub takes it once signed in; nil before that.
    public mutating func seal(_ message: Data) -> Data? {
        guard let seals else { return nil }
        count += 1
        let n = Self.littleEndian(Int(count))
        let mac = Data(HMAC<SHA256>.authenticationCode(for: Data("app".utf8) + n + message, using: seals))
        return Data([1]) + n + mac.prefix(16) + message
    }

    private static func littleEndian(_ n: Int) -> Data { withUnsafeBytes(of: UInt32(n).littleEndian) { Data($0) } }
    private static func hex(_ data: Data) -> String { data.map { String(format: "%02x", $0) }.joined() }
    private static func bytes(_ hex: String) -> Data? {
        let digits = hex.compactMap(\.hexDigitValue)
        guard digits.count == hex.count, digits.count.isMultiple(of: 2) else { return nil }
        return Data(stride(from: 0, to: digits.count, by: 2).map { UInt8(digits[$0] << 4 | digits[$0 + 1]) })
    }
}
