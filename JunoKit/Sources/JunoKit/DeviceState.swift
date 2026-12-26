import Foundation

/// The heater, the fan or Space Beam as the phone shows it: the hub's state in words, and how it looks. Only wording: the hub
/// decides the state (docs/HUB.md, "What it reads"). Tested in DeviceStateTests.
public struct DeviceState: Equatable, Sendable {
    public enum Look: Equatable, Sendable {
        case unknown  // never heard
        case off
        case waiting  // on or on its way, and not running
        case running  // the only one in solid colour; Space Beam: online
    }

    public var look: Look
    public var word: String
    /// What it's set to: "to 70°", "Auto 72°", "Manual".
    public var line: String?
    public var note: String?
    /// The bar: the fan's speed or, in Manual, the heater's level, out of `barOf`.
    public var bar: Int?
    public var barOf = 10
    /// `note` is a problem: the device's own fault, or why a command didn't happen.
    public var fault = false

    public static let unknown = DeviceState(look: .unknown, word: "—")

    /// `starting`: a power tap the heater hasn't confirmed (true on, false off). `problem`: the hub's warning, or why a
    /// command didn't happen.
    public static func heater(_ s: Velit.Status?, starting: Bool? = nil, problem: String? = nil) -> DeviceState {
        guard let s else { return .unknown }
        let target = s.thermostatMode ? "to \(s.setTemp)°" : "Manual"
        var d: DeviceState
        switch (starting, s.machineState) {
        case (true?, _): d = .init(look: .waiting, word: "Starting…", line: target)
        case (false?, _): d = .init(look: .waiting, word: "Stopping…")
        case (nil, 0): d = .init(look: .off, word: "Off")
        case (nil, 1):
            d = .init(look: .running, word: "Heating", line: target, bar: s.thermostatMode ? nil : s.gear, barOf: 5)
        case (nil, 2): d = .init(look: .waiting, word: "Cooling", note: "Shutting down")
        case (nil, 3):
            d = .init(look: .waiting, word: "Waiting", line: s.thermostatMode ? "set \(s.setTemp)°" : "Manual")
        case (nil, 4): d = .init(look: .waiting, word: "Cleaning")
        default: d = .init(look: s.isOn ? .waiting : .off, word: s.stateName)
        }
        return d.with(problem)
    }

    public static func fan(_ f: VanSnapshot.Fan?, problem: String? = nil) -> DeviceState {
        guard let f else { return .unknown }
        var d: DeviceState
        switch f.mode {
        case .off: d = .init(look: .off, word: "Off", note: f.lidOpen ? "Lid open" : "Lid closed")
        case .vent: d = .init(look: .off, word: "Vent", note: "Lid open, fan off")
        case .auto, .manual:
            let line = f.mode == .auto ? "Auto \(f.set)°" : "Manual"
            d =
                f.running
                ? .init(look: .running, word: "Running", line: line, note: f.timerLeft ?? f.air, bar: f.speed)
                : .init(look: .waiting, word: "Waiting", line: line, note: f.timerLeft)
        case .unknown: d = .init(look: .off, word: f.modeName)
        }
        return d.with(problem)
    }

    /// Solid only when it's online: on but with no internet looks like waiting. `connected`: the hub's word on it isn't old.
    public static func spaceBeam(_ s: Starlink.Summary?, connected: Bool = true, problem: String? = nil) -> DeviceState
    {
        guard let s else { return .unknown }
        guard connected, s.state != .offline else { return .init(look: .off, word: "Offline") }
        let ms = s.latencyMs.map { String(format: "%.0f ms", $0) }
        return DeviceState(look: s.state == .online ? .running : .waiting, word: s.stateName, line: ms).with(problem)
    }

    /// The problem takes the smaller lines' place. What's running still looks it.
    private func with(_ problem: String?) -> DeviceState {
        guard let problem, !problem.isEmpty else { return self }
        var d = self
        d.fault = true; d.note = problem; d.line = nil
        return d
    }
}
