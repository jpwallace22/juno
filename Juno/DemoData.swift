import Foundation
#if canImport(JunoKit)
import JunoKit
#endif

/// Demo mode: the Simulator has no Bluetooth, so feed the real decoders frames
/// captured from the van on 2026-11-29, with small jitter so values move.
extension VanBLE {
    static let isSimulator: Bool = {
        #if targetEnvironment(simulator)
        true
        #else
        false
        #endif
    }()

    static let capturedBattery = "000065019355AA007338000002370000C50DC40DB70DC20D0000000000000000000000000000000000000000000000000000000011001100000000000000FF6FFF6F000048000100040000000000000000000000000000000000640068000000120000004915000099"
    static let capturedHeaterStatus = "AA14000000010000002D53460A000201440050000226"
    static let capturedHeaterSensors = "AA1A000000010000002D53460B00008000000092006D006300F6046E"

    /// One demo update. Battery and heater go through the real parsers; Victron is built
    /// directly because its captures are encrypted per-broadcast.
    func demoTick() -> (Redodo.Reading?, Velit.Status?, Velit.Sensors?, Victron.SolarReading) {
        var battery = Redodo.parse(Self.capturedBattery.hexBytes)
        if var b = battery {
            b.volts += Double.random(in: -0.01...0.01)
            b.amps = Double.random(in: -3.5...2.5)
            battery = b
        }
        let status = Velit.unwrap(Self.capturedHeaterStatus.hexBytes).flatMap { Velit.parseStatus($0.payload) }
        var sensors = Velit.unwrap(Self.capturedHeaterSensors.hexBytes)
            .flatMap { Velit.parseSensors($0.payload, unit: status?.unit ?? .fahrenheit) }
        sensors?.roomTemp? += Int.random(in: -1...1)

        var solar = Victron.SolarReading()
        solar.chargeState = 4
        solar.error = 0
        solar.batteryVolts = 14.2 + Double.random(in: -0.02...0.02)
        solar.batteryAmps = 2.5 + Double.random(in: -0.2...0.2)
        solar.pvWatts = 36 + Int.random(in: -1...1)
        solar.yieldTodayWh = 500
        return (battery, status, sensors, solar)
    }
}

extension VanBLE {
    /// Shelly BLU H&T beacon: battery 96 %, humidity 41 %, 3.4 °C (built from the BTHome spec).
    static let capturedFridge = "440160 2E29 4522 00".replacingOccurrences(of: " ", with: "")

    /// Mopeka Pro Check: 2.9 V, 12 °C, about 60 % of a 10 lb tank, good quality.
    static let capturedPropane = "5900" + "035D34" + "91C1" + "AABBCC0102"

    func demoPropane() -> Mopeka.Reading? { Mopeka.decode(manufacturerData: Data(Self.capturedPropane.hexBytes)) }

    func demoFridge() -> BTHome.Reading? {
        var r = try? BTHome.decode(Self.capturedFridge.hexBytes)
        r?.temperatureC? += Double.random(in: -0.2...0.2)
        return r
    }
}

/// Shapes for skeleton screens (shown redacted) when a device has never been seen.
extension VanBLE {
    static let placeholderBattery = Redodo.parse(capturedBattery.hexBytes)!
    static let placeholderHeaterStatus = Velit.unwrap(capturedHeaterStatus.hexBytes).flatMap { Velit.parseStatus($0.payload) }!
    static let placeholderHeaterSensors = Velit.unwrap(capturedHeaterSensors.hexBytes)
        .flatMap { Velit.parseSensors($0.payload, unit: .fahrenheit) }!
    static let placeholderPropane = Mopeka.decode(manufacturerData: Data(capturedPropane.hexBytes))!
    static let placeholderFridge = try! BTHome.decode(capturedFridge.hexBytes)
    static let placeholderSolar: Victron.SolarReading = {
        var s = Victron.SolarReading()
        s.chargeState = 3; s.error = 0; s.batteryVolts = 13.6; s.batteryAmps = 8.4; s.pvWatts = 120; s.yieldTodayWh = 640
        return s
    }()
}

extension String {
    var hexBytes: [UInt8] {
        var out: [UInt8] = []
        var i = startIndex
        while i < endIndex, let j = index(i, offsetBy: 2, limitedBy: endIndex) {
            if let b = UInt8(self[i..<j], radix: 16) { out.append(b) }
            i = j
        }
        return out
    }
}
