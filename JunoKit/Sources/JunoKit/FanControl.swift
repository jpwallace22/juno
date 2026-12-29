import Foundation

/// The roof fan on the phone and watch (docs/HUB.md, "Roof fan"): the hub's state, with what's been asked for and not
/// answered yet on top. The hub decides everything; this only holds the taps in between. Tested in FanControlTests.
public struct FanControl: Equatable, Sendable {
    public typealias Fan = VanSnapshot.Fan

    private var fan: Fan?
    private var order: SnapshotOrder?
    private var presses = Presses<RemoteFanCommand>()
    /// The slider or −/+ while in use, not sent yet.
    private var draft: RemoteFanCommand?
    private var problem: String?

    public init() {}

    // MARK: What to show

    public var shown: Fan? {
        guard var f = fan else { return nil }
        for c in presses.held + [draft].compactMap({ $0 }) {
            if let v = c.speed {
                if f.mode != .manual { f.lidOpen = true }  // Manual starts with it open
                f.mode = .manual; f.speed = v; f.running = true
            }
            if let v = c.airOut { f.airOut = v }
            if let v = c.lidOpen { f.lidOpen = v }
            if let v = c.set { f.set = v }
            if let v = c.timer { f.timerS = v * 60 }
            if let v = c.resync { f.resyncing = v }
        }
        return f
    }

    /// The mode to show as chosen: the last one tapped, else the hub's.
    public var mode: Fan.Mode? { draft?.mode ?? presses.held.last { $0.mode != nil }?.mode ?? fan?.mode }
    /// A tap hasn't had its answer yet.
    public var waiting: Bool { !presses.held.isEmpty }
    /// Why the last request didn't happen.
    public var notice: String? {
        guard !waiting, let n = problem ?? fan?.note, !n.isEmpty else { return nil }
        return n.prefix(1).uppercased() + n.dropFirst()
    }

    // MARK: From the hub

    /// The fan in a snapshot (none: the hub hasn't heard its board yet). False if a later snapshot is already in.
    @discardableResult
    public mutating func apply(
        _ f: Fan?, _ report: PressReport? = nil, at: Date, written: Int64? = nil, now: Int64 = Ticks.now()
    ) -> Bool {
        let new = SnapshotOrder(at: at, up: report?.up)
        guard new.isAfter(order) else { return false }
        fan = f; order = new; problem = nil
        // "No change" is in the fan's own note.
        if let why = presses.apply(report, written: written, now: now).last, why != "no change" { problem = Self.lost }
        return true
    }

    /// The hub's answer to a command. False if it isn't about the fan (the server sends every answer to every app).
    public mutating func answer(_ a: ServerMessage.HeaterAck) -> Bool {
        let how = presses.answer(a)
        guard how != .notMine || a.fan != nil || a.why == "fan-not-responding" else { return false }
        if let f = a.fan { fan = f }
        if case .failed(let why) = how { problem = why == "van-offline" ? "Van offline" : Self.lost }
        return true
    }

    /// Nothing answered in time.
    public mutating func giveUp(_ id: String) {
        if presses.giveUp(id) { problem = Self.lost }
    }
    private static let lost = "Fan not responding"

    // MARK: Taps

    /// Tapping the mode it's already in does nothing.
    public func wants(_ m: Fan.Mode) -> Bool { m != mode }

    public mutating func ask(_ c: RemoteFanCommand, id: String, made: Int64 = Ticks.now()) {
        if c.mode != nil { draft = nil }
        problem = nil
        presses.ask(c, id: id, made: made)
    }

    public mutating func drag(_ speed: Int) {
        edit {
            $0.mode = .manual; $0.speed = min(10, max(1, speed))
        }
    }

    /// −/+ beside the big number: Auto's temperature, Manual's speed.
    public mutating func step(up: Bool) {
        guard let f = shown else { return }
        if f.mode == .auto { edit { $0.set = f.set + (up ? 1 : -1) } }
        if f.mode == .manual { drag(f.speed + (up ? 1 : -1)) }
    }

    /// To the hub's next step above or below the time left; held a while (big), to its next quarter of an hour.
    public mutating func stepTimer(up: Bool, big: Bool = false) {
        guard let f = shown, let all = f.timerSteps, let most = all.last else { return }
        let left = f.timerMinutes, steps = big ? all.filter { $0 % 15 == 0 } : all
        let next = up ? steps.first { $0 > left } ?? most : steps.last { $0 < left } ?? 0
        if next != left { edit { $0.timer = next } }
    }

    /// One button for the timer: up a step at a time, then off.
    public mutating func cycleTimer() {
        guard let f = shown, let most = f.timerSteps?.last else { return }
        if f.timerMinutes >= most { edit { $0.timer = 0 } } else { stepTimer(up: true) }
    }

    /// What the slider or −/+ came to, to send now.
    public mutating func takeDraft() -> RemoteFanCommand? {
        defer { draft = nil }
        return draft
    }

    private mutating func edit(_ change: (inout RemoteFanCommand) -> Void) {
        var c = draft ?? RemoteFanCommand()
        change(&c)
        draft = c
    }
}

/// The hub screen's words for each state, and what works in it (firmware fan_page.cpp).
public extension VanSnapshot.Fan {
    var stopped: Bool { mode == .off || mode == .vent }
    var modeName: String {
        switch mode {
        case .off: "Off"
        case .vent: "Vent"
        case .auto: "Auto"
        case .manual: "Manual"
        case .unknown: "—"
        }
    }

    /// The biggest thing: Auto's temperature, Manual's speed, or "Vent" / "Off".
    var hero: String { mode == .auto ? "\(set)°" : mode == .manual ? "\(speed)" : modeName }
    var heroWord: String { mode == .auto ? "Set temperature" : mode == .manual ? "Speed" : "Fan stopped" }

    /// "Air out", "Air in", "Recirc" (lid closed), "Standby" (Auto, waiting); empty when Off or Vent.
    var air: String {
        if stopped { return "" }
        if !running { return "Standby" }
        return !lidOpen ? "Recirc" : airOut ? "Air out" : "Air in"
    }
    var reading: String { mode == .auto ? "Speed \(speed) · \(air)" : air }
    var watts: String { "\(max(0, Int(w.rounded()))) W" }

    /// Rounded up, so it never says 0 while it's running.
    var timerMinutes: Int { (max(0, timerS) + 59) / 60 }
    var timerText: String {
        let m = timerMinutes
        if m == 0 { return "Off" }
        if m <= 90 { return "\(m)m" }
        return m % 60 == 0 ? "\(m / 60)h" : "\(m / 60)h \(m % 60)m"
    }
    var timerLeft: String? { timerS > 0 ? timerText + " left" : nil }

    var canSpeed: Bool { mode != .auto }
    var canAir: Bool { running && lidOpen }
    var canLid: Bool { mode == .manual }
    var canSet: Bool { mode == .auto }
    var canTimer: Bool { mode == .manual }
}
