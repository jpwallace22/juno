import XCTest
@testable import JunoKit

/// Signing in over Bluetooth, against the same examples as the hub's tests and the probe's.
final class BluetoothSignInTests: XCTestCase {
    private struct Examples: Decodable {
        struct Sealed: Decodable { var count: Int, json: String, bytes: String }
        var key: String, hello: String, prove: String, hubProof: String, appProof: String, sealed: [Sealed]
    }
    private var ex: Examples!

    override func setUpWithError() throws {
        let repo = URL(fileURLWithPath: #filePath).deletingLastPathComponent().deletingLastPathComponent()
            .deletingLastPathComponent().deletingLastPathComponent()
        ex = try JSONDecoder().decode(
            Examples.self,
            from: Data(contentsOf: repo.appendingPathComponent("firmware/test/fixtures/sign-in.json")))
    }

    private func hex(_ d: Data?) -> String? { d?.map { String(format: "%02x", $0) }.joined() }
    private func data(_ hex: String) -> Data {
        let c = Array(hex)
        return Data(stride(from: 0, to: c.count, by: 2).map { UInt8(String(c[$0...$0 + 1]), radix: 16)! })
    }
    private var prove: Data { Data(ex.prove.utf8) + data(ex.hubProof) }

    func testTheSharedExamples() throws {
        var s = try XCTUnwrap(BluetoothSignIn(key: ex.key, hello: Data(ex.hello.utf8)))
        XCTAssertNil(s.seal(Data("{}".utf8)))  // nothing goes out before the hub has proved itself
        XCTAssertTrue(BluetoothSignIn.isProve(prove))
        let proof = try XCTUnwrap(s.proof(prove))
        XCTAssertEqual(String(decoding: proof.message, as: UTF8.self), #"{"t":"proof","mac":"\#(ex.appProof)"}"#)
        let said = try XCTUnwrap(JSONSerialization.jsonObject(with: Data(ex.prove.utf8)) as? [String: Any])
        XCTAssertEqual(proof.up, said["up"] as? Int64)
        XCTAssertFalse(ex.sealed.isEmpty)
        for m in ex.sealed where m.count < 10 { XCTAssertEqual(hex(s.seal(Data(m.json.utf8))), m.bytes) }
    }

    func testAStrangerIsToldNothing() throws {
        var s = try XCTUnwrap(BluetoothSignIn(key: ex.key, hello: Data(ex.hello.utf8)))
        var changed = prove
        changed[changed.count - 1] ^= 1
        XCTAssertNil(s.proof(changed))
        XCTAssertNil(s.proof(Data()))
        XCTAssertNil(s.seal(Data("{}".utf8)))
        var other = try XCTUnwrap(BluetoothSignIn(key: String(repeating: "ab", count: 32), hello: Data(ex.hello.utf8)))
        XCTAssertNil(other.proof(prove))
    }

    func testHello() throws {
        let a = try XCTUnwrap(BluetoothSignIn(key: ex.key, client: "phone", app: "1", install: "abc")).hello
        let b = try XCTUnwrap(BluetoothSignIn(key: ex.key, client: "phone", app: "1")).hello
        let said = try XCTUnwrap(JSONSerialization.jsonObject(with: a) as? [String: String])
        XCTAssertEqual(said["t"], "hello")
        XCTAssertEqual(said["client"], "phone")
        XCTAssertEqual(said["install"], "abc")
        XCTAssertEqual(said["n"]?.count, 32)
        XCTAssertNotEqual(a, b)
        XCTAssertFalse(String(decoding: a, as: UTF8.self).contains(ex.key))
        for bad in ["", "ab", String(repeating: "x", count: 64)] {
            XCTAssertNil(BluetoothSignIn(key: bad, client: "phone", app: "1"))
        }
    }
}
