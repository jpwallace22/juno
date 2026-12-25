#if canImport(JunoKit)
import JunoKit
#endif
import SwiftUI

/// Vertical pages: Battery, Solar, Fan (while the hub has one), Heater, Propane, Fridge, Air. Crown or swipe to move between them.
struct WatchRootView: View {
    let van: Van
    @State private var page = WatchRootView.initialPage
    /// Focus scope for the pages: the heater hands the crown back here when it's done editing.
    @Namespace private var pagesFocus

    var body: some View {
        NavigationStack {
            TabView(selection: $page) {
                BatteryPage(van: van).tag(0)
                    .containerBackground(Theme.forest.opacity(0.35).gradient, for: .tabView)
                SolarPage(van: van).tag(1)
                    .containerBackground(Theme.mustard.opacity(0.3).gradient, for: .tabView)
                if van.fan != nil {
                    FanPage(van: van).tag(6)
                        .containerBackground(Theme.teal.opacity(0.3).gradient, for: .tabView)
                }
                HeaterPage(van: van, pagesFocus: pagesFocus).tag(2)
                    .containerBackground(Theme.apricot.opacity(0.3).gradient, for: .tabView)
                PropanePage(van: van).tag(3)
                    .containerBackground(Theme.teak.opacity(0.3).gradient, for: .tabView)
                FridgePage(van: van).tag(4)
                    .containerBackground(Theme.glacier.opacity(0.3).gradient, for: .tabView)
                AirPage(van: van).tag(5)
                    .containerBackground(Theme.muted.opacity(0.3).gradient, for: .tabView)
            }
            .tabViewStyle(.verticalPage)
            .prefersDefaultFocus(in: pagesFocus)
            .focusScope(pagesFocus)
        }
    }

    /// DEBUG: `-page 1` / `-page 2` / `-page 6` opens on Solar / Heater / Fan (for simulator screenshots).
    private static var initialPage: Int {
        #if DEBUG
        let args = ProcessInfo.processInfo.arguments
        if let i = args.firstIndex(of: "-page"), i + 1 < args.count { return Int(args[i + 1]) ?? 0 }
        #endif
        return 0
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
                .foregroundStyle(.secondary)
            }
        }
    }
}

private extension View {
    /// Never-seen skeleton, or dimmed when the reading is old.
    func readingStyle(skeleton: Bool, updated: Date?, staleAfter: TimeInterval = staleAfterSeconds) -> some View {
        TimelineView(.periodic(from: .now, by: 1)) { ctx in
            let stale = updated.map { ctx.date.timeIntervalSince($0) > staleAfter } ?? true
            self.redacted(reason: skeleton ? .placeholder : [])
                .opacity(skeleton ? 0.5 : (stale ? 0.5 : 1))
        }
    }
}

// MARK: - Battery

private struct BatteryPage: View {
    let van: Van

    var body: some View {
        let r = van.battery ?? Van.placeholderBattery
        let tint = r.socPercent < 20 ? Theme.rust : Theme.forest
        VStack(spacing: 6) {
            VStack(spacing: 6) {
                ZStack {
                    Circle().stroke(tint.opacity(0.25), lineWidth: 10)
                    Circle()
                        .trim(from: 0, to: van.battery == nil ? 0 : CGFloat(min(max(r.socPercent, 0), 100)) / 100)
                        .stroke(tint, style: StrokeStyle(lineWidth: 10, lineCap: .round))
                        .rotationEffect(.degrees(-90))
                    VStack(spacing: 0) {
                        Text("\(r.socPercent)%")
                            .font(.system(size: 34, weight: .bold, design: .rounded).monospacedDigit())
                        Text(String(format: "%.2f V", r.volts))
                            .font(.caption2.monospacedDigit()).foregroundStyle(.secondary)
                    }
                }
                .frame(width: 112, height: 112)
                Text(abs(r.amps) < 0.05 ? "No current" : String(format: "%@%.1f A", r.amps > 0 ? "+" : "", r.amps))
                    .font(.headline.monospacedDigit())
                    .padding(.top, 8)
                Text(van.batteryEstimate?.label ?? "")
                    .font(.footnote).foregroundStyle(.secondary)
            }
            .readingStyle(
                skeleton: van.battery == nil, updated: van.batteryUpdated, staleAfter: van.staleAfter(.battery))
            AgeLine(updated: van.batteryUpdated, connecting: true, staleAfter: van.staleAfter(.battery))
        }
        .pageTitle("Battery", Theme.forest)
    }
}

// MARK: - Solar

private struct SolarPage: View {
    let van: Van

    var body: some View {
        let r = van.solar ?? Van.placeholderSolar
        VStack(spacing: 6) {
            VStack(spacing: 6) {
                Image(systemName: "sun.max.fill").font(.title2).foregroundStyle(Theme.mustard)
                Text("\(r.pvWatts ?? 0) W")
                    .font(.system(size: 40, weight: .bold, design: .rounded).monospacedDigit())
                Text(r.chargeStateName)
                    .font(.footnote.weight(.semibold))
                    .padding(.horizontal, 10).padding(.vertical, 3)
                    .background(Capsule().fill(Theme.mustard.opacity(0.3)))
                if let wh = r.yieldTodayWh {
                    Text(wh >= 1000 ? String(format: "%.2f kWh today", Double(wh) / 1000) : "\(wh) Wh today")
                        .font(.footnote.monospacedDigit()).foregroundStyle(.secondary)
                }
                if let w = van.solarWarning {
                    Text(w)
                        .font(.caption2).foregroundStyle(Theme.rust).multilineTextAlignment(.center)
                }
            }
            .readingStyle(skeleton: van.solar == nil, updated: van.solarUpdated, staleAfter: van.staleAfter(.solar))
            AgeLine(updated: van.solarUpdated, connecting: true, staleAfter: van.staleAfter(.solar))
        }
        .pageTitle("Solar", Theme.mustard)
    }
}

// MARK: - Fridge

private struct FridgePage: View {
    let van: Van

    var body: some View {
        let r = van.fridge ?? Van.placeholderFridge
        let f = r.temperatureF ?? 0
        VStack(spacing: 6) {
            VStack(spacing: 6) {
                Image(systemName: "refrigerator.fill").font(.title2).foregroundStyle(Theme.glacier)
                Text(String(format: "%.0f°F", f))
                    .font(.system(size: 40, weight: .bold, design: .rounded).monospacedDigit())
                Text(van.fridgeWord ?? "Cold")
                    .font(.footnote.weight(.semibold))
                    .padding(.horizontal, 10).padding(.vertical, 3)
                    .background(Capsule().fill(Theme.fridge(state: van.fridgeState ?? "cold").opacity(0.3)))
                if let h = r.humidityPercent {
                    Text(String(format: "%.0f%% humidity", h))
                        .font(.footnote.monospacedDigit()).foregroundStyle(.secondary)
                }
            }
            .readingStyle(skeleton: van.fridge == nil, updated: van.fridgeUpdated, staleAfter: van.staleAfter(.fridge))
            AgeLine(updated: van.fridgeUpdated, connecting: true, staleAfter: van.staleAfter(.fridge))
        }
        .pageTitle("Fridge", Theme.glacier)
    }
}

// MARK: - Air

/// The hub's CO2 sensor (approved mockup): the hub's word big, in ink (amber or red only for a
/// warning), the ppm underneath.
private struct AirPage: View {
    let van: Van

    var body: some View {
        let a = van.air ?? VanSnapshot.Air(co2: 600, word: "Fresh", level: "good")
        let level = van.airLevel
        let warning: Color? = level == .low ? Theme.mustard : level == .critical ? Theme.rust : nil
        VStack(spacing: 6) {
            VStack(spacing: 6) {
                Image(systemName: Theme.Icon.air).font(.title2).foregroundStyle(Theme.muted)
                Text(a.word ?? "\(a.co2)")
                    .font(.system(size: 40, weight: .bold, design: .rounded))
                    .foregroundStyle(warning ?? Theme.ink)
                    .lineLimit(1).minimumScaleFactor(0.7)
                Text("\(a.co2) ppm").font(.footnote.monospacedDigit().weight(.semibold)).foregroundStyle(.secondary)
            }
            .readingStyle(skeleton: van.air == nil, updated: van.airUpdated, staleAfter: van.staleAfter(.air))
            AgeLine(updated: van.airUpdated, connecting: false, staleAfter: van.staleAfter(.air))
        }
        .pageTitle("Air", Theme.muted)
    }
}

// MARK: - Propane

private struct PropanePage: View {
    let van: Van

    var body: some View {
        let r = van.propane ?? Van.placeholderPropane
        let fraction = van.propane == nil ? 0.6 : van.propaneFraction  // the hub's
        let pounds = van.propane == nil ? 6.3 : van.propanePounds
        VStack(spacing: 6) {
            VStack(spacing: 6) {
                Image(systemName: "cylinder.fill").font(.title2).foregroundStyle(Theme.teak)
                Text(fraction.map { String(format: "%.0f%%", $0 * 100) } ?? "—")
                    .font(.system(size: 40, weight: .bold, design: .rounded).monospacedDigit())
                if let pounds {
                    Text(String(format: "~%.1f lb left", pounds))
                        .font(.footnote.monospacedDigit()).foregroundStyle(.secondary)
                }
                Text(r.quality.stars).font(.footnote).foregroundStyle(Theme.teak)
            }
            .readingStyle(
                skeleton: van.propane == nil, updated: van.propaneUpdated, staleAfter: van.staleAfter(.propane))
            AgeLine(updated: van.propaneUpdated, connecting: true, staleAfter: van.staleAfter(.propane))
        }
        .pageTitle("Propane", Theme.teak)
    }
}

// MARK: - Fan

/// The roof fan (approved mockup): the modes, the number that matters in this one, and air, lid and timer.
private struct FanPage: View {
    let van: Van

    var body: some View {
        let f = van.fan ?? Van.placeholderFan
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
                tile("Air", f.airOut ? "Out" : "In", works: f.canAir) { van.fan(.init(airOut: !f.airOut)) }
                tile("Lid", f.lidOpen ? "Open" : "Closed", works: f.canLid) { van.fan(.init(lidOpen: !f.lidOpen)) }
                tile("Timer", f.timerText, works: f.canTimer) { van.cycleFanTimer() }
            }
        }
        .disabled(!van.fanControllable)
        .padding(.trailing, 8)  // clear the page dots
        .pageTitle("Fan", Theme.teal)
    }

    private func mode(_ title: String, _ m: VanSnapshot.Fan.Mode) -> some View {
        let selected = van.fanControl.mode == m
        return Button {
            van.fanMode(m)
        } label: {
            Text(title).font(.footnote.weight(.semibold))
                .foregroundStyle(selected ? Color.black : Color.primary)
                .pill(selected ? Theme.teal : Color.gray.opacity(0.3), height: 32)
        }
        .buttonStyle(.plain)
        .allowsHitTesting(!selected)
        .accessibilityAddTraits(selected ? .isSelected : [])
    }

    private func hero(_ f: VanSnapshot.Fan) -> some View {
        HStack {
            step("minus", "Less", f) { van.stepFan(up: false) }.opacity(f.stopped ? 0 : 1)
            VStack(spacing: -4) {
                Text(f.hero)
                    .font(.system(size: 40, weight: .bold, design: .rounded).monospacedDigit())
                    .lineLimit(1).fixedSize()
                    .contentTransition(.numericText())
                    .animation(.snappy, value: f.hero)
                caption(f).font(.caption2.weight(.medium)).lineLimit(1).fixedSize()
            }
            .frame(maxWidth: .infinity)
            step("plus", "More", f) { van.stepFan(up: true) }.opacity(f.stopped ? 0 : 1)
        }
        .disabled(f.stopped)
    }

    /// Under the number: why the last tap didn't happen, how old this is, or what the number is.
    private func caption(_ f: VanSnapshot.Fan) -> some View {
        TimelineView(.periodic(from: .now, by: 1)) { ctx in
            let age = van.fanUpdated.map { ctx.date.timeIntervalSince($0) }
            if let n = van.fanControl.notice {
                Text(n).foregroundStyle(Theme.rust)
            } else if let age, age > van.staleAfter(.fan) {
                Text(ageText(max(60, age))).foregroundStyle(.secondary)
            } else {
                Text(f.mode == .auto ? "set · speed \(f.speed)" : f.mode == .manual ? "speed" : "fan stopped")
                    .foregroundStyle(.secondary)
            }
        }
    }

    private func step(_ icon: String, _ label: String, _ f: VanSnapshot.Fan, action: @escaping () -> Void) -> some View
    {
        HoldButton(f.mode == .auto ? .degrees : .few, step: { _ in action() }) {
            Image(systemName: icon).font(.body.weight(.bold))
                .foregroundStyle(Theme.teal)
                .pill(Color.gray.opacity(0.25), height: 40)
                .frame(width: 40)
        }
        .accessibilityLabel(label)
    }

    private func tile(_ title: String, _ value: String, works: Bool, action: @escaping () -> Void) -> some View {
        Button(action: action) {
            VStack(spacing: -1) {
                Text(title).font(.system(size: 11, weight: .semibold)).foregroundStyle(.secondary)
                Text(value).font(.system(size: 14, weight: .bold, design: .rounded)).lineLimit(1).minimumScaleFactor(
                    0.7)
            }
            .frame(maxWidth: .infinity, minHeight: 40, maxHeight: 40)
            .background(RoundedRectangle(cornerRadius: 13).fill(Color.gray.opacity(0.25)))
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
        // Until the heater answers, its last-known settings are shown greyed out and can't be changed.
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
                    Text(van.heaterStateLabel ?? "")
                        .foregroundStyle(van.heaterPending.power != nil ? Theme.apricot : .primary)
                } else {
                    AgeLine(updated: van.heaterUpdated, connecting: true, staleAfter: van.staleAfter(.heater))
                }
                Spacer()
                if let t = van.heaterSensors?.roomTemp {
                    Text("\(t)° inside").foregroundStyle(.secondary)
                }
            }
            .font(.footnote.weight(.semibold))
            VStack(spacing: 8) {
                powerButton(s)
                modeButtons(s)
                adjuster(s)
            }
            .disabled(!connected)
            .redacted(reason: status == nil ? .placeholder : [])
            .opacity(connected ? 1 : 0.45)
            if connected, let note = van.heaterWarning ?? van.heaterNotice {
                Text(note).font(.caption2).foregroundStyle(Theme.rust)
            }
        }
        .padding(.trailing, 8)  // clear the page dots
    }

    private func powerButton(_ s: Velit.Status) -> some View {
        let coolingDown = s.machineState == 2 && van.heaterPending.power == nil
        return Button {
            van.heater(s.isOn ? .turnOff : .turnOn(thermostat: s.thermostatMode))
        } label: {
            Label(coolingDown ? "Cooling down" : (s.isOn ? "Turn off" : "Turn on"), systemImage: "power")
                .font(.headline)
                .foregroundStyle(s.isOn ? Color.white : Color.black)
                .pill(s.isOn ? Color.gray.opacity(0.35) : Theme.apricot, height: 42)
        }
        .buttonStyle(.plain)
        .disabled(coolingDown)
        .opacity(coolingDown ? 0.6 : 1)
        .handGestureShortcut(.primaryAction)
    }

    private func modeButtons(_ s: Velit.Status) -> some View {
        HStack(spacing: 6) {
            modeButton("Thermo", selected: s.thermostatMode) { van.heater(.setMode(thermostat: true)) }
            modeButton("Manual", selected: !s.thermostatMode) { van.heater(.setMode(thermostat: false)) }
        }
    }

    private func modeButton(_ title: String, selected: Bool, action: @escaping () -> Void) -> some View {
        Button(action: action) {
            Text(title).font(.footnote.weight(.semibold))
                .foregroundStyle(selected ? Color.black : Color.primary)
                .pill(selected ? Theme.apricot.opacity(0.85) : Color.gray.opacity(0.3), height: 32)
        }
        .buttonStyle(.plain)
        .allowsHitTesting(!selected)
    }

    // MARK: Target temperature (thermostat) or fan level (manual), via crown or −/+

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
                Text(s.thermostatMode ? "\(value)°" : "\(value)")
                    .font(.system(size: 30, weight: .bold, design: .rounded).monospacedDigit())
                    .contentTransition(.numericText())
                    .animation(.snappy, value: value)
                Text(editing ? "turn crown" : (s.thermostatMode ? "target" : "fan level"))
                    .font(.caption2).foregroundStyle(editing ? Theme.apricot : .secondary).lineLimit(1)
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
                .foregroundStyle(Theme.apricot)
                .pill(Color.gray.opacity(0.25), height: 40)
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

private extension View {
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
    WatchRootView(van: Van(demo: true))
}
