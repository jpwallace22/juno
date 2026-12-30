import Foundation

/// The heater on the phone and watch: what it reports, with what the hub wants of it on top, and this app's own taps over that
/// until the hub has them. The hub decides everything. Tested in HeaterControlTests.
public struct HeaterControl: Equatable, Sendable {
    private var reported: Velit.Status?
    private var want: VanSnapshot.Heater.Want?
    private var presses = Presses<RemoteHeaterCommand>()
    private var order: SnapshotOrder?
    /// −/+ or the crown while in use, not sent yet.
    private var draft: Draft<RemoteHeaterCommand>?

    public init() {}

    // MARK: What to show

    /// What's asked for and not there yet.
    private var asked: RemoteHeaterCommand {
        var c = RemoteHeaterCommand(on: want?.on, thermostat: want?.thermo, temp: want?.set, gear: want?.gear)
        for p in presses.held {
            c.on = p.on ?? c.on; c.thermostat = p.thermostat ?? c.thermostat
            c.temp = p.temp ?? c.temp; c.gear = p.gear ?? c.gear
        }
        return c
    }
    public var shown: Velit.Status? {
        guard var s = reported else { return nil }
        let c = asked
        if let v = c.thermostat { s.thermostatMode = v }
        if let v = draft?.command.temp ?? c.temp { s.setTemp = v }
        if let v = draft?.command.gear ?? c.gear { s.gear = v }
        if let on = c.on, on != s.isOn { s.machineState = on ? 1 : 2; s.isOn = on }
        return s
    }
    /// Turning on or off, and not there yet.
    public var power: Bool? { asked.on }
    public var waiting: Bool { asked != RemoteHeaterCommand() }

    // MARK: Taps, and what became of them

    public mutating func ask(_ c: RemoteHeaterCommand, id: String, made: Int64 = Ticks.now()) {
        presses.ask(c, id: id, made: made)
    }

    public mutating func set(temp: Int) { draft = .init(command: .init(temp: temp), made: Ticks.now()) }
    public mutating func set(gear: Int) { draft = .init(command: .init(gear: gear), made: Ticks.now()) }

    /// What −/+ or the crown came to, to send now.
    public mutating func takeDraft() -> Draft<RemoteHeaterCommand>? {
        defer { draft = nil }
        return draft
    }

    /// The heater in a snapshot. False if a later one is already in. `failed`: what to say, if a press didn't happen.
    public mutating func apply(
        _ h: VanSnapshot.Heater, _ report: PressReport?, at: Date, written: Int64?, now: Int64 = Ticks.now()
    ) -> (taken: Bool, failed: String?) {
        let new = SnapshotOrder(at: at, up: report?.up)
        guard new.isAfter(order) else { return (false, nil) }
        order = new
        reported = h.status
        want = h.want
        return (true, presses.apply(report, written: written, now: now).last.map(Self.words))
    }

    /// What to say, if it was one of these.
    public mutating func refused(_ r: PressRefused) -> String? { presses.refused(r) ? Self.words(r.why) : nil }

    /// Nothing said it arrived.
    public mutating func giveUp(_ id: String) -> String? { presses.giveUp(id) ? Self.words("") : nil }

    private static func words(_ why: String) -> String {
        why == "van-offline" ? "Van offline" : "Heater didn't respond"
    }
}
