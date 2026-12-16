#if canImport(JunoKit)
import JunoKit
#endif
import SwiftUI

/// Vertical pages: Battery, Solar, Heater, Propane, Fridge, Air. Crown or swipe to move between them.
struct WatchRootView: View {
    let ble: VanBLE
    @State private var page = WatchRootView.initialPage
    /// Focus scope for the pages: the heater hands the crown back here when it's done editing.
    @Namespace private var pagesFocus

    var body: some View {
        NavigationStack {
        TabView(selection: $page) {
            BatteryPage(ble: ble).tag(0)
                .containerBackground(Theme.forest.opacity(0.35).gradient, for: .tabView)
            SolarPage(ble: ble).tag(1)
                .containerBackground(Theme.mustard.opacity(0.3).gradient, for: .tabView)
            HeaterPage(ble: ble, pagesFocus: pagesFocus).tag(2)
                .containerBackground(Theme.apricot.opacity(0.3).gradient, for: .tabView)
            PropanePage(ble: ble).tag(3)
                .containerBackground(Theme.teak.opacity(0.3).gradient, for: .tabView)
            FridgePage(ble: ble).tag(4)
                .containerBackground(Theme.glacier.opacity(0.3).gradient, for: .tabView)
            AirPage(ble: ble).tag(5)
                .containerBackground(Theme.muted.opacity(0.3).gradient, for: .tabView)
        }
        .tabViewStyle(.verticalPage)
        .prefersDefaultFocus(in: pagesFocus)
        .focusScope(pagesFocus)
        }
    }

    /// DEBUG: `-page 1` / `-page 2` opens on Solar / Heater (for simulator screenshots).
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
    let ble: VanBLE

    var body: some View {
        let r = ble.battery ?? VanBLE.placeholderBattery
        let tint = r.socPercent < 20 ? Theme.rust : Theme.forest
        VStack(spacing: 6) {
            VStack(spacing: 6) {
                ZStack {
                    Circle().stroke(tint.opacity(0.25), lineWidth: 10)
                    Circle()
                        .trim(from: 0, to: ble.battery == nil ? 0 : CGFloat(min(max(r.socPercent, 0), 100)) / 100)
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
                Text((ble.batteryEstimate ?? r.estimate).label)
                    .font(.footnote).foregroundStyle(.secondary)
            }
            .readingStyle(skeleton: ble.battery == nil, updated: ble.batteryUpdated, staleAfter: ble.staleAfter(.battery))
            AgeLine(updated: ble.batteryUpdated, connecting: ble.batteryLink != .connected, staleAfter: ble.staleAfter(.battery))
        }
        .pageTitle("Battery", Theme.forest)
    }
}

// MARK: - Solar

private struct SolarPage: View {
    let ble: VanBLE

    var body: some View {
        let r = ble.solar ?? VanBLE.placeholderSolar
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
                if let e = r.error, e != 0 {
                    Text(Victron.errorDescriptions[e] ?? "Charger error \(e)")
                        .font(.caption2).foregroundStyle(Theme.rust).multilineTextAlignment(.center)
                }
            }
            .readingStyle(skeleton: ble.solar == nil, updated: ble.solarUpdated, staleAfter: ble.staleAfter(.solar))
            AgeLine(updated: ble.solarUpdated, connecting: ble.bluetoothReady, staleAfter: ble.staleAfter(.solar))
        }
        .pageTitle("Solar", Theme.mustard)
    }
}

// MARK: - Fridge

private struct FridgePage: View {
    let ble: VanBLE

    var body: some View {
        let r = ble.fridge ?? VanBLE.placeholderFridge
        let f = r.temperatureF ?? 0
        VStack(spacing: 6) {
            VStack(spacing: 6) {
                Image(systemName: "refrigerator.fill").font(.title2).foregroundStyle(Theme.glacier)
                Text(String(format: "%.0f°F", f))
                    .font(.system(size: 40, weight: .bold, design: .rounded).monospacedDigit())
                Text(ble.fridgeWord(f))
                    .font(.footnote.weight(.semibold))
                    .padding(.horizontal, 10).padding(.vertical, 3)
                    .background(Capsule().fill(Theme.fridge(state: ble.fridgeState(f)).opacity(0.3)))
                if let h = r.humidityPercent {
                    Text(String(format: "%.0f%% humidity", h))
                        .font(.footnote.monospacedDigit()).foregroundStyle(.secondary)
                }
                if ble.fridgeEncrypted {
                    Text("Sensor is encrypted").font(.caption2).foregroundStyle(Theme.rust)
                } else if let b = r.batteryPercent, b <= 15 {
                    Text("Sensor battery low").font(.caption2).foregroundStyle(Theme.rust)
                }
            }
            .readingStyle(skeleton: ble.fridge == nil, updated: ble.fridgeUpdated, staleAfter: ble.staleAfter(.fridge))
            AgeLine(updated: ble.fridgeUpdated, connecting: ble.bluetoothReady, staleAfter: ble.staleAfter(.fridge))
        }
        .pageTitle("Fridge", Theme.glacier)
    }
}

// MARK: - Air

/// The hub's CO2 sensor: the reading with the hub's word and level.
private struct AirPage: View {
    let ble: VanBLE

    var body: some View {
        let a = ble.air ?? VanSnapshot.Air(co2: 600, word: "Fresh", level: "good")
        let level = ble.airLevel
        VStack(spacing: 6) {
            VStack(spacing: 6) {
                Image(systemName: Theme.Icon.air).font(.title2).foregroundStyle(Theme.muted)
                HStack(alignment: .firstTextBaseline, spacing: 3) {
                    Text("\(a.co2)").font(.system(size: 40, weight: .bold, design: .rounded).monospacedDigit())
                    Text("ppm").font(.footnote.weight(.semibold)).foregroundStyle(.secondary)
                }
                if let w = a.word {
                    Text(w)
                        .font(.footnote.weight(.semibold))
                        .padding(.horizontal, 10).padding(.vertical, 3)
                        .background(Capsule().fill((level == nil || level == .good ? Theme.forest : Theme.level(level, good: Theme.muted)).opacity(0.3)))
                }
            }
            .readingStyle(skeleton: ble.air == nil, updated: ble.airUpdated, staleAfter: ble.staleAfter(.air))
            AgeLine(updated: ble.airUpdated, connecting: false, staleAfter: ble.staleAfter(.air))
        }
        .pageTitle("Air", Theme.muted)
    }
}

// MARK: - Propane

private struct PropanePage: View {
    let ble: VanBLE

    var body: some View {
        let r = ble.propane ?? VanBLE.placeholderPropane
        let fraction = ble.propane == nil ? 0.6 : ble.propaneFraction  // the hub's, when it sends one
        let pounds = ble.propane == nil ? 6.3 : ble.propanePounds
        VStack(spacing: 6) {
            if ble.propaneClaimed {
                VStack(spacing: 6) {
                    Image(systemName: "cylinder.fill").font(.title2).foregroundStyle(Theme.teak)
                    Text(fraction.map { String(format: "%.0f%%", $0 * 100) } ?? "—")
                        .font(.system(size: 40, weight: .bold, design: .rounded).monospacedDigit())
                    if let pounds {
                        Text(String(format: "~%.1f lb left", pounds))
                            .font(.footnote.monospacedDigit()).foregroundStyle(.secondary)
                    }
                    Text(r.quality.stars).font(.footnote).foregroundStyle(r.levelTrusted ? Theme.teak : Theme.mustard)
                }
                .readingStyle(skeleton: ble.propane == nil, updated: ble.propaneUpdated, staleAfter: ble.staleAfter(.propane))
                AgeLine(updated: ble.propaneUpdated, connecting: ble.bluetoothReady, staleAfter: ble.staleAfter(.propane))
            } else {
                Image(systemName: "hand.tap.fill").font(.title2).foregroundStyle(Theme.teak)
                Text("Open Juno on your phone near the tank, or hold SYNC on the sensor.")
                    .font(.footnote).multilineTextAlignment(.center)
            }
        }
        .pageTitle("Propane", Theme.teak)
    }
}

// MARK: - Heater

private struct HeaterPage: View {
    let ble: VanBLE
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

    private var status: Velit.Status? { ble.heaterStatus }

    var body: some View {
        // Until the heater answers, its last-known settings are shown greyed out and can't be changed.
        controls(status ?? VanBLE.placeholderHeaterStatus)
        .pageTitle("Heater", Theme.apricot)
        .onChange(of: status?.setTemp) { _, _ in clearDraftIfConfirmed() }
        .onChange(of: status?.gear) { _, _ in clearDraftIfConfirmed() }
        .onChange(of: status?.thermostatMode) { _, _ in draft = nil; sendTask?.cancel() }
    }

    private func controls(_ s: Velit.Status) -> some View {
        // Reachable: the watch's own link (old) or the hub's (the hub holds the heater).
        let connected = (ble.heaterLink == .connected || ble.heaterRemote) && status != nil
        return VStack(spacing: 8) {
            HStack(spacing: 4) {
                if connected {
                    Text(ble.heaterStateLabel ?? "")
                        .foregroundStyle(ble.heaterPending.power != nil ? Theme.apricot : .primary)
                } else {
                    AgeLine(updated: ble.heaterUpdated, connecting: true, staleAfter: ble.staleAfter(.heater))
                }
                Spacer()
                if let t = ble.heaterSensors?.roomTemp {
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
            if connected, let note = s.faultName ?? ble.heaterNotice {
                Text(note).font(.caption2).foregroundStyle(Theme.rust)
            }
        }
        .padding(.trailing, 8)   // clear the page dots
    }

    private func powerButton(_ s: Velit.Status) -> some View {
        let coolingDown = s.machineState == 2 && ble.heaterPending.power == nil
        return Button {
            ble.heater(s.isOn ? .turnOff : .turnOn(thermostat: s.thermostatMode))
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
            modeButton("Thermo", selected: s.thermostatMode) { ble.heater(.setMode(thermostat: true)) }
            modeButton("Manual", selected: !s.thermostatMode) { ble.heater(.setMode(thermostat: false)) }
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
            stepButton("minus", enabled: value > r.lowerBound) { set(value - 1, s) }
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
            .digitalCrownRotation($crown, from: Double(r.lowerBound), through: Double(r.upperBound),
                                  by: 1, sensitivity: .low, isContinuous: false, isHapticFeedbackEnabled: true)
            .onChange(of: value) { _, v in if Int(crown.rounded()) != v { crown = Double(v) } }
            .onChange(of: crown) { _, c in
                guard editing else { return }
                let v = Int(c.rounded())
                if v != current(s) { set(v, s) }
                extendEditing()
            }
            .onChange(of: crownFocused) { _, focused in if !focused && editing { stopEditing() } }
            stepButton("plus", enabled: value < r.upperBound) { set(value + 1, s) }
        }
    }

    private func stepButton(_ icon: String, enabled: Bool, action: @escaping () -> Void) -> some View {
        Button(action: action) {
            Image(systemName: icon).font(.body.weight(.bold))
                .foregroundStyle(Theme.apricot)
                .pill(Color.gray.opacity(0.25), height: 40)
                .frame(width: 40)
        }
        .buttonStyle(.plain)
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
            ble.heater(s.thermostatMode ? .setTemp(next, s.unit) : .setGear(next))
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
    WatchRootView(ble: VanBLE(demo: true))
}
