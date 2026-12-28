#if canImport(JunoKit)
import JunoKit
#endif
import SwiftUI

/// The pages, in order. Crown or swipe to move between them.
enum WatchPage: Int { case home, van, fan, heater }

struct WatchRootView: View {
    let van: Van
    let vanLink: VanLink
    @State private var page = WatchRootView.initialPage
    /// Focus scope for the pages: the heater hands the crown back here when it's done editing.
    @Namespace private var pagesFocus

    var body: some View {
        NavigationStack {
            TabView(selection: $page) {
                HomePage(van: van) { p in withAnimation { page = p } }.tag(WatchPage.home)
                    .containerBackground(Theme.forest.opacity(0.3).gradient, for: .tabView)
                VanPage(link: vanLink).tag(WatchPage.van)
                    .containerBackground(Theme.peony.opacity(0.3).gradient, for: .tabView)
                FanPage(van: van).tag(WatchPage.fan)
                    .containerBackground(Theme.teal.opacity(0.3).gradient, for: .tabView)
                HeaterPage(van: van, pagesFocus: pagesFocus).tag(WatchPage.heater)
                    .containerBackground(Theme.apricot.opacity(0.3).gradient, for: .tabView)
            }
            .tabViewStyle(.verticalPage)
            .prefersDefaultFocus(in: pagesFocus)
            .focusScope(pagesFocus)
        }
        .vanHaptics(vanLink)
    }

    /// DEBUG: `-page N` opens on a page, counted from 0 as `WatchPage` lists them (for simulator screenshots).
    private static var initialPage: WatchPage {
        #if DEBUG
        let args = ProcessInfo.processInfo.arguments
        if let i = args.firstIndex(of: "-page"), i + 1 < args.count {
            return Int(args[i + 1]).flatMap(WatchPage.init) ?? .home
        }
        #endif
        return .home
    }
}

/// Small "⟳ 2 h ago" line, shown only when the reading on screen isn't live.
private struct AgeLine: View {
    let updated: Date?
    let connecting: Bool
    var staleAfter = staleAfterSeconds

    var body: some View {
        TimelineView(.periodic(from: .now, by: 1)) { ctx in
            let age = updated.map { ctx.date.timeIntervalSince($0) }
            if age == nil || age! > staleAfter {
                HStack(spacing: 4) {
                    if connecting { ProgressView().controlSize(.mini).frame(width: 12, height: 12) }
                    Text(age.map(ageText) ?? "Connecting…")
                }
                .font(.caption2.weight(.medium).monospacedDigit())
                .foregroundStyle(Theme.muted)
            }
        }
    }
}

// MARK: - Fan

/// The roof fan (approved mockup): the modes, the number that matters in this one, and air, lid and timer. Until the hub
/// has heard its board: dashes, and controls that do nothing.
private struct FanPage: View {
    let van: Van

    var body: some View {
        let f = van.fan ?? Van.placeholderFan
        let known = van.fan != nil
        VStack(spacing: 6) {
            Grid(horizontalSpacing: 5, verticalSpacing: 5) {
                GridRow {
                    mode("Off", .off); mode("Vent", .vent)
                }
                GridRow {
                    mode("Auto", .auto); mode("Manual", .manual)
                }
            }
            hero(f)
            HStack(spacing: 5) {
                tile("Air", !known ? "—" : f.airOut ? "Out" : "In", works: known && f.canAir) {
                    van.fan(.init(airOut: !f.airOut))
                }
                tile("Lid", !known ? "—" : f.lidOpen ? "Open" : "Closed", works: known && f.canLid) {
                    van.fan(.init(lidOpen: !f.lidOpen))
                }
                tile("Timer", known ? f.timerText : "—", works: known && f.canTimer) { van.cycleFanTimer() }
            }
        }
        .disabled(!van.fanControllable)
        .opacity(known ? 1 : 0.45)
        .padding(.trailing, 8)  // clear the page dots
        .pageTitle("Fan", Theme.teal)
    }

    private func mode(_ title: String, _ m: VanSnapshot.Fan.Mode) -> some View {
        let selected = van.fanControl.mode == m
        return Button {
            van.fanMode(m)
        } label: {
            Text(title).font(.footnote.weight(.semibold))
                .foregroundStyle(Theme.ink)
                .pill(selected ? Theme.Watch.chosen : Theme.card, height: 32)
        }
        .buttonStyle(.plain)
        .allowsHitTesting(!selected)
        .accessibilityAddTraits(selected ? .isSelected : [])
    }

    private func hero(_ f: VanSnapshot.Fan) -> some View {
        let steps = van.fan != nil && !f.stopped
        return HStack {
            step("minus", "Less", f) { van.stepFan(up: false) }.opacity(steps ? 1 : 0)
            VStack(spacing: -4) {
                Text(van.fan == nil ? "—" : f.hero)
                    .font(Theme.font(.big).monospacedDigit())
                    .lineLimit(1).fixedSize()
                    .contentTransition(.numericText())
                    .animation(.snappy, value: f.hero)
                caption(f).font(.caption2.weight(.medium)).lineLimit(1).fixedSize()
            }
            .frame(maxWidth: .infinity)
            step("plus", "More", f) { van.stepFan(up: true) }.opacity(steps ? 1 : 0)
        }
        .disabled(!steps)
    }

    /// Under the number: why the last tap didn't happen, how old this is, or what the number is.
    private func caption(_ f: VanSnapshot.Fan) -> some View {
        TimelineView(.periodic(from: .now, by: 1)) { ctx in
            let age = van.fanUpdated.map { ctx.date.timeIntervalSince($0) }
            if let n = van.fanControl.notice {
                Text(n).foregroundStyle(Theme.rust)
            } else if van.fan == nil {
                Text("Connecting…").foregroundStyle(Theme.muted)
            } else if let age, age > van.staleAfter(.fan) {
                Text(ageText(max(60, age))).foregroundStyle(Theme.muted)
            } else {
                Text(f.mode == .auto ? "set · speed \(f.speed)" : f.mode == .manual ? "speed" : "fan stopped")
                    .foregroundStyle(Theme.muted)
            }
        }
    }

    private func step(_ icon: String, _ label: String, _ f: VanSnapshot.Fan, action: @escaping () -> Void) -> some View
    {
        HoldButton(f.mode == .auto ? .degrees : .few, step: { _ in action() }) {
            Image(systemName: icon).font(.body.weight(.bold))
                .foregroundStyle(Theme.ink)
                .pill(Theme.cardEdge, height: 40)
                .frame(width: 40)
        }
        .accessibilityLabel(label)
    }

    private func tile(_ title: String, _ value: String, works: Bool, action: @escaping () -> Void) -> some View {
        Button(action: action) {
            VStack(spacing: -1) {
                Text(title).font(Theme.font(.tileLabel, .semibold)).foregroundStyle(Theme.muted)
                Text(value).font(Theme.font(.tileValue)).lineLimit(1).minimumScaleFactor(
                    0.7)
            }
            .frame(maxWidth: .infinity, minHeight: 40, maxHeight: 40)
            .background(RoundedRectangle(cornerRadius: 13).fill(Theme.cardEdge))
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .disabled(!works)
        .opacity(works ? 1 : 0.6)  // watchOS already fades it when disabled
    }
}

// MARK: - Heater

private struct HeaterPage: View {
    let van: Van
    let pagesFocus: Namespace.ID
    @Environment(\.resetFocus) private var resetFocus

    /// Value shown while the crown or −/+ is being used; sent after a short pause.
    @State private var draft: Int?
    @State private var crown: Double = 0
    @State private var sendTask: Task<Void, Never>?
    /// The crown pages between screens until the number is tapped; then it adjusts the value.
    @State private var editing = false
    @State private var editTimeout: Task<Void, Never>?
    @FocusState private var crownFocused: Bool

    private var status: Velit.Status? { van.heaterStatus }

    var body: some View {
        // Until the heater is heard: dashes, and controls that can't be used.
        controls(status ?? Van.placeholderHeaterStatus)
            .pageTitle("Heater", Theme.apricot)
            .onChange(of: status?.setTemp) { _, _ in clearDraftIfConfirmed() }
            .onChange(of: status?.gear) { _, _ in clearDraftIfConfirmed() }
            .onChange(of: status?.thermostatMode) { _, _ in
                draft = nil; sendTask?.cancel()
            }
    }

    private func controls(_ s: Velit.Status) -> some View {
        // Reachable through the hub (it holds the heater).
        let connected = van.heaterControllable && status != nil
        return VStack(spacing: 8) {
            HStack(spacing: 4) {
                if connected {
                    Text(van.heaterState.word)
                } else {
                    AgeLine(updated: van.heaterUpdated, connecting: true, staleAfter: van.staleAfter(.heater))
                }
                Spacer()
                if let t = van.heaterSensors?.roomTemp {
                    Text("\(t)° inside").foregroundStyle(Theme.muted)
                }
            }
            .font(.footnote.weight(.semibold))
            VStack(spacing: 8) {
                powerButton(s)
                modeButtons(s)
                adjuster(s)
            }
            .disabled(!connected)
            .opacity(connected ? 1 : 0.45)
            if connected, let note = van.heaterWarning ?? van.heaterNotice {
                Text(note).font(.caption2).foregroundStyle(Theme.rust)
            }
        }
        .padding(.trailing, 8)  // clear the page dots
    }

    /// Always sends: "Cooling down" only says what the heater is doing, and a tap still turns it on. Never orange, so it
    /// can't be taken for "on".
    private func powerButton(_ s: Velit.Status) -> some View {
        let cooling = s.machineState == 2 && van.heaterPending.power == nil
        let plain = s.isOn || cooling
        return Button {
            van.heater(s.isOn ? .turnOff : .turnOn(thermostat: s.thermostatMode))
        } label: {
            HStack(spacing: 6) {
                if !cooling { Image(systemName: Theme.Icon.power) }
                Text(cooling ? "Cooling down" : s.isOn ? "Turn off" : "Turn on")
            }
            .font(.headline)
            .foregroundStyle(plain ? Theme.ink : Theme.background)
            .pill(plain ? Theme.card : Theme.ink, height: 42)
            .overlay(Capsule().strokeBorder(plain ? Theme.Watch.chosen : .clear, lineWidth: 1))
        }
        .buttonStyle(.plain)
        .handGestureShortcut(.primaryAction)
    }

    private func modeButtons(_ s: Velit.Status) -> some View {
        HStack(spacing: 6) {
            modeButton("Thermo", selected: status != nil && s.thermostatMode) { van.heater(.setMode(thermostat: true)) }
            modeButton("Manual", selected: status != nil && !s.thermostatMode) {
                van.heater(.setMode(thermostat: false))
            }
        }
    }

    private func modeButton(_ title: String, selected: Bool, action: @escaping () -> Void) -> some View {
        Button(action: action) {
            Text(title).font(.footnote.weight(.semibold))
                .foregroundStyle(Theme.ink)
                .pill(selected ? Theme.Watch.chosen : Theme.card, height: 32)
        }
        .buttonStyle(.plain)
        .allowsHitTesting(!selected)
    }

    // MARK: Target temperature (thermostat) or level (manual), via crown or −/+

    /// What the crown turns through: the heater's five gears, or for the temperature the whole byte
    /// the command carries (no limits: the heater decides what it accepts).
    private func range(_ s: Velit.Status) -> ClosedRange<Int> {
        s.thermostatMode ? 0...255 : 1...5
    }

    private func current(_ s: Velit.Status) -> Int { draft ?? (s.thermostatMode ? s.setTemp : s.gear) }

    private func adjuster(_ s: Velit.Status) -> some View {
        let r = range(s)
        let value = current(s)
        return HStack {
            stepButton("minus", s, enabled: value > r.lowerBound, up: false)
            VStack(spacing: -2) {
                Text(status == nil ? "—" : s.thermostatMode ? "\(value)°" : "\(value)")
                    .font(Theme.font(.control).monospacedDigit())
                    .contentTransition(.numericText())
                    .animation(.snappy, value: value)
                Text(status == nil ? "" : editing ? "turn crown" : s.thermostatMode ? "target" : "level")
                    .font(.caption2).foregroundStyle(editing ? Theme.apricot : Theme.muted).lineLimit(1)
            }
            .frame(maxWidth: .infinity)
            .padding(.vertical, 2)
            .background(RoundedRectangle(cornerRadius: 12).strokeBorder(Theme.apricot, lineWidth: editing ? 2 : 0))
            .contentShape(Rectangle())
            .onTapGesture { editing ? stopEditing() : startEditing(value) }
            .focusable(editing)
            .focused($crownFocused)
            .digitalCrownRotation(
                $crown, from: Double(r.lowerBound), through: Double(r.upperBound),
                by: 1, sensitivity: .low, isContinuous: false, isHapticFeedbackEnabled: true
            )
            .onChange(of: value) { _, v in if Int(crown.rounded()) != v { crown = Double(v) } }
            .onChange(of: crown) { _, c in
                guard editing else { return }
                let v = Int(c.rounded())
                if v != current(s) { set(v, s) }
                extendEditing()
            }
            .onChange(of: crownFocused) { _, focused in if !focused && editing { stopEditing() } }
            stepButton("plus", s, enabled: value < r.upperBound, up: true)
        }
    }

    private func goesOn(up: Bool) -> Bool {
        guard let s = status else { return false }
        return !s.thermostatMode || s.goesOn(from: current(s), up: up)
    }

    private func step(_ by: Int) {
        guard let s = status, range(s).contains(current(s) + by) else { return }
        set(current(s) + by, s)
    }

    private func stepButton(_ icon: String, _ s: Velit.Status, enabled: Bool, up: Bool) -> some View {
        HoldButton(s.thermostatMode ? .degrees : .few, goesOn: { goesOn(up: up) }, step: { _ in step(up ? 1 : -1) }) {
            Image(systemName: icon).font(.body.weight(.bold))
                .foregroundStyle(Theme.ink)
                .pill(Theme.cardEdge, height: 40)
                .frame(width: 40)
        }
        .disabled(!enabled)
        .opacity(enabled ? 1 : 0.4)
    }

    private func startEditing(_ value: Int) {
        crown = Double(value)
        editing = true
        crownFocused = true
        extendEditing()
    }

    private func stopEditing() {
        editTimeout?.cancel()
        editing = false
        crownFocused = false
        // Dropping focus alone leaves the crown attached to nothing; give it back to the pages.
        DispatchQueue.main.async { resetFocus(in: pagesFocus) }
    }

    /// Hand the crown back to page switching after 3 s without turning.
    private func extendEditing() {
        editTimeout?.cancel()
        editTimeout = Task {
            try? await Task.sleep(for: .seconds(3))
            guard !Task.isCancelled else { return }
            stopEditing()
        }
    }

    private func set(_ v: Int, _ s: Velit.Status) {
        let next = v
        draft = next
        sendTask?.cancel()
        sendTask = Task {
            try? await Task.sleep(for: .milliseconds(900))
            guard !Task.isCancelled else { return }
            van.heater(s.thermostatMode ? .setTemp(next, s.unit) : .setGear(next))
        }
    }

    private func clearDraftIfConfirmed() {
        guard let d = draft, let s = status else { return }
        if d == (s.thermostatMode ? s.setTemp : s.gear) { draft = nil }
    }
}

extension Theme {
    static func font(_ size: WatchText, _ weight: Font.Weight = .bold) -> Font {
        .system(size: size.rawValue, weight: weight, design: .rounded)
    }
}

extension View {
    /// Page heading at the top left, level with the clock.
    func pageTitle(_ title: String, _ tint: Color) -> some View {
        toolbar {
            ToolbarItem(placement: .topBarLeading) {
                Text(title).font(.headline).foregroundStyle(tint)
            }
        }
    }

    /// Full-width capsule button background at a fixed height (watch buttons are otherwise 44+ pt).
    func pill(_ fill: Color, height: CGFloat) -> some View {
        frame(maxWidth: .infinity, minHeight: height, maxHeight: height)
            .background(Capsule().fill(fill))
            .contentShape(Capsule())
    }
}

#Preview {
    WatchRootView(van: Van(demo: true), vanLink: VanLink(from: "watch"))
}
