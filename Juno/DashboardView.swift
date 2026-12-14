#if canImport(JunoKit)
import JunoKit
#endif
import SwiftUI

struct DashboardView: View {
    let ble: VanBLE
    let spaceBeam: SpaceBeam
    let remote: RemoteVan
    let hubLink: HubLink
    @State private var panel: Panel?

    enum Panel: String, Identifiable { case battery, solar, heater, fridge, propane, spaceBeam, hub; var id: String { rawValue } }

    var body: some View {
        TimelineView(.periodic(from: .now, by: 1)) { context in
            ScrollViewReader { scroller in
            ScrollView {
                VStack(spacing: 14) {
                    header
                    Button { panel = .battery } label: {
                        BatteryCard(reading: ble.battery, estimate: ble.batteryEstimate, level: ble.batteryLevel,
                                    updated: ble.batteryUpdated, staleAfter: ble.staleAfter(.battery),
                                    link: ble.batteryLink, now: context.date, viaHub: ble.viaHub.contains(.battery))
                    }
                    .buttonStyle(PressableCard())
                    Button { panel = .solar } label: {
                        SolarCard(reading: ble.solar, updated: ble.solarUpdated, staleAfter: ble.staleAfter(.solar),
                                  scanning: ble.bluetoothReady, now: context.date, viaHub: ble.viaHub.contains(.solar))
                    }
                    .buttonStyle(PressableCard())
                    Button { panel = .heater } label: {
                        HeaterCard(status: ble.heaterStatus, stateLabel: ble.heaterStateLabel,
                                   sensors: ble.heaterSensors, updated: ble.heaterUpdated, staleAfter: ble.staleAfter(.heater),
                                   link: ble.heaterLink, now: context.date, viaHub: ble.viaHub.contains(.heater))
                    }
                    .buttonStyle(PressableCard())
                    Button { panel = .propane } label: {
                        PropaneCard(reading: ble.propane, fraction: ble.propaneFraction, pounds: ble.propanePounds,
                                    level: ble.propaneLevel, staleAfter: ble.staleAfter(.propane),
                                    updated: ble.propaneUpdated, confidentAt: ble.propaneConfidentAt,
                                    claimed: ble.propaneClaimed, scanning: ble.bluetoothReady, now: context.date,
                                    viaHub: ble.viaHub.contains(.propane))
                    }
                    .buttonStyle(PressableCard())
                    .disabled(!ble.propaneClaimed)
                    Button { panel = .spaceBeam } label: {
                        SpaceBeamCard(summary: spaceBeam.summary, linkLabel: spaceBeam.linkLabel,
                                      updated: spaceBeam.updated, staleAfter: spaceBeam.staleAfter,
                                      now: context.date, viaHub: spaceBeam.viaHub)
                    }
                    .buttonStyle(PressableCard())
                    .disabled(spaceBeam.summary == nil)
                    Button { panel = .fridge } label: {
                        FridgeCard(reading: ble.fridge, state: ble.fridge?.temperatureF.map(ble.fridgeState),
                                   word: ble.fridge?.temperatureF.map(ble.fridgeWord),
                                   updated: ble.fridgeUpdated, staleAfter: ble.staleAfter(.fridge),
                                   encrypted: ble.fridgeEncrypted, scanning: ble.bluetoothReady, now: context.date,
                                   viaHub: ble.viaHub.contains(.fridge))
                    }
                    .buttonStyle(PressableCard())
                    .id("bottom")
                }
                .padding(.horizontal, 16)
                .padding(.bottom, 24)
                // Through the hub, every card comes the same way: the header says which, not each card.
                .environment(\.cardShowsSource, !hubLink.enabled)
            }
            #if DEBUG
            .onAppear {   // `-scrollBottom`: show the last cards (simulator screenshots)
                if ProcessInfo.processInfo.arguments.contains("-scrollBottom") { scroller.scrollTo("bottom", anchor: .bottom) }
            }
            #endif
            }
        }
        .background(Theme.background.ignoresSafeArea())
        .foregroundStyle(Theme.ink)
        .tint(Theme.forest)
        .sheet(item: $panel) { p in
            switch p {
            case .battery: BatteryDetailView(ble: ble)
            case .solar: SolarDetailView(ble: ble)
            case .heater: HeaterControlView(ble: ble)
            case .fridge: FridgeDetailView(ble: ble)
            case .propane: PropaneDetailView(ble: ble)
            case .spaceBeam: SpaceBeamDetailView(spaceBeam: spaceBeam)
            case .hub: HubDetailView(remote: remote, ble: ble, hubLink: hubLink)
            }
        }
        #if DEBUG
        .onAppear {
            let args = ProcessInfo.processInfo.arguments
            if args.contains("-openHeater") { panel = .heater }
            if args.contains("-openBattery") { panel = .battery }
            if args.contains("-openSolar") { panel = .solar }
            if args.contains("-openFridge") { panel = .fridge }
            if args.contains("-openPropane") { panel = .propane }
            if args.contains("-openSpaceBeam") { panel = .spaceBeam }
            if args.contains("-openHub") { panel = .hub }
            if args.contains("-demoTurnOn") {
                DispatchQueue.main.asyncAfter(deadline: .now() + 1.5) { ble.heater(.turnOn(thermostat: false)) }
            }
        }
        #endif
    }

    private var header: some View {
        HStack(alignment: .firstTextBaseline, spacing: 8) {
                Text("Juno").font(.system(size: 36, weight: .heavy, design: .rounded))
                Image(systemName: "hare.fill").font(.title3).foregroundStyle(Theme.teak)
                Spacer()
                if !hubLink.enabled && !ble.bluetoothReady {  // the phone's own device scanning
                    Label("Bluetooth off", systemImage: "antenna.radiowaves.left.and.right.slash")
                        .font(.footnote.weight(.medium)).foregroundStyle(Theme.rust)
                }
                Button { panel = .hub } label: { HubPill(remote: remote, hubLink: hubLink) }
                    .buttonStyle(.plain)
        }
        .padding(.top, 8)
        .padding(.bottom, 4)
    }
}

// MARK: - Hub pill

/// Header status for the hub: green when online, yellow when something needs a look, grey when
/// offline (normal while Starlink is off), plus unread alerts. Reading through the hub, it also shows
/// the way: radio waves for Bluetooth in the van, a globe for the server. (The old way, each card shows
/// its own source.)
private struct HubPill: View {
    let remote: RemoteVan
    let hubLink: HubLink

    private var color: Color {
        guard let online = remote.hubOnline, online else { return Theme.muted }
        if let h = remote.health, h.confirmed == false || h.restartWasAProblem || (h.heapLowKB ?? 999) < 40 {
            return Theme.mustard
        }
        return Theme.forest
    }

    var body: some View {
        HStack(spacing: 5) {
            Circle().fill(color).frame(width: 7, height: 7)
            Text("Hub")
            if hubLink.enabled, hubLink.way != .searching {
                Image(systemName: hubLink.way == .bluetooth ? "dot.radiowaves.left.and.right" : "globe")
                    .foregroundStyle(Theme.dusk)
                    .accessibilityLabel(hubLink.way == .bluetooth ? "Via Bluetooth" : "Via the server")
            }
            if remote.alerts.unread > 0 {
                Text("\(remote.alerts.unread)")
                    .font(.caption2.weight(.bold).monospacedDigit())
                    .foregroundStyle(.white)
                    .padding(.horizontal, 6)
                    .padding(.vertical, 1)
                    .background(remote.alerts.unreadUrgent ? Theme.rust : Theme.mustard, in: Capsule())
                    .accessibilityLabel("\(remote.alerts.unread) new alerts")
            }
        }
        .font(.footnote.weight(.semibold))
        .foregroundStyle(Theme.ink)
        .padding(.horizontal, 10)
        .padding(.vertical, 5)
        .background(Theme.card, in: Capsule())
        .overlay(Capsule().strokeBorder(Theme.cardEdge, lineWidth: 1))
    }
}

// MARK: - Cards

private struct BatteryCard: View {
    let reading: Redodo.Reading?
    /// The hub's answers (VanBLE): time to full or empty, and green / amber / red.
    let estimate: Redodo.Reading.Estimate?
    let level: VanBLE.HubLevel?
    let updated: Date?
    let staleAfter: TimeInterval
    let link: VanBLE.Link
    let now: Date
    var viaHub = false

    var body: some View {
        let r = reading ?? VanBLE.placeholderBattery
        return Card(title: "Battery", icon: "battery.100.bolt", tint: Theme.forest, updated: updated, now: now, tappable: true,
             staleAfter: staleAfter, skeleton: reading == nil, connecting: link != .connected && !viaHub, viaHub: viaHub) {
                HStack(alignment: .firstTextBaseline) {
                    BigValue(value: "\(r.socPercent)", unit: "%")
                    Spacer()
                    VStack(alignment: .trailing, spacing: 2) {
                        Text(String(format: "%.2f V", r.volts)).font(.title3.monospacedDigit().weight(.semibold))
                        Text(flowText(r)).font(.subheadline.monospacedDigit().weight(.medium)).foregroundStyle(flowColor(r))
                        Text((estimate ?? r.estimate).label).font(.caption.weight(.semibold)).foregroundStyle(Theme.muted)
                    }
                }
                Meter(fraction: reading == nil ? 0 : Double(r.socPercent) / 100, color: Theme.level(level, good: Theme.forest))
                StatRow(items: [
                    ("Remaining", String(format: "%.0f / %d Ah", min(r.remainingAh, Double(r.capacityAh)), r.capacityAh)),
                    ("Temp", "\(fahrenheit(r.cellTempC))°F"),
                    ("Cell Δ", "\(r.cellDeltaMillivolts) mV"),
                ])
                if r.faultFlags != 0 {
                    Warning(text: String(format: "BMS fault 0x%08X", r.faultFlags))
                }
        }
    }

    private func flowText(_ r: Redodo.Reading) -> String {
        if abs(r.amps) < 0.05 { return "Idle" }
        return String(format: "%@%.1f A · %.0f W", r.amps > 0 ? "+" : "", r.amps, r.watts)
    }
    private func flowColor(_ r: Redodo.Reading) -> Color { r.amps > 0.05 ? Theme.forest : (r.amps < -0.05 ? Theme.apricot : Theme.muted) }
}

private struct SolarCard: View {
    let reading: Victron.SolarReading?
    let updated: Date?
    let staleAfter: TimeInterval
    let scanning: Bool
    let now: Date
    var viaHub = false

    var body: some View {
        let r = reading ?? VanBLE.placeholderSolar
        let fresh = updated.map { now.timeIntervalSince($0) <= staleAfter } ?? false
        return Card(title: "Solar", icon: "sun.max.fill", tint: Theme.mustard, updated: updated, now: now, tappable: true,
             staleAfter: staleAfter, skeleton: reading == nil, connecting: scanning && !fresh && !viaHub, viaHub: viaHub) {
                HStack(alignment: .firstTextBaseline) {
                    BigValue(value: r.pvWatts.map(String.init) ?? "—", unit: "W")
                    Spacer()
                    Chip(text: r.chargeStateName, color: Theme.mustard)
                }
                StatRow(items: [
                    ("Output", r.batteryAmps.map { String(format: "%.1f A", $0) } ?? "—"),
                    ("Voltage", r.batteryVolts.map { String(format: "%.2f V", $0) } ?? "—"),
                    ("Today", r.yieldTodayWh.map { $0 >= 1000 ? String(format: "%.2f kWh", Double($0) / 1000) : "\($0) Wh" } ?? "—"),
                ])
                if let e = r.error, e != 0 {
                    Warning(text: "Charger error \(e)")
                }
        }
    }
}

private struct HeaterCard: View {
    let status: Velit.Status?
    let stateLabel: String?
    let sensors: Velit.Sensors?
    let updated: Date?
    let staleAfter: TimeInterval
    let link: VanBLE.Link
    let now: Date
    var viaHub = false

    var body: some View {
        let skeleton = status == nil && sensors == nil
        let status = status ?? (skeleton ? VanBLE.placeholderHeaterStatus : nil)
        let sensors = sensors ?? (skeleton ? VanBLE.placeholderHeaterSensors : nil)
        return Card(title: "Heater", icon: "flame.fill", tint: Theme.apricot, updated: updated, now: now, tappable: true,
             staleAfter: staleAfter, skeleton: skeleton, connecting: link != .connected && !viaHub, viaHub: viaHub) {
            let unit = status?.unit == .celsius ? "°C" : "°F"
            HStack(alignment: .firstTextBaseline) {
                BigValue(value: sensors?.roomTemp.map(String.init) ?? "—", unit: unit)
                Text("inside").font(.subheadline).foregroundStyle(Theme.muted)
                Spacer()
                if let s = status {
                    VStack(alignment: .trailing, spacing: 4) {
                        Chip(text: stateLabel ?? s.stateName, color: s.isOn ? Theme.apricot : Theme.muted)
                        Text(s.thermostatMode ? "Set \(s.setTemp)\(unit)" : "Gear \(s.gear)")
                            .font(.subheadline.monospacedDigit().weight(.medium)).foregroundStyle(Theme.muted)
                    }
                }
            }
            StatRow(items: [
                ("Mode", status.map { $0.thermostatMode ? "Thermostat" : "Manual" } ?? "—"),
                ("Supply", sensors?.supplyVolts.map { String(format: "%.1f V", $0) } ?? "—"),
            ])
            if let f = status?.faultName {
                Warning(text: f)
            }
        }
    }
}

/// Shelly BLU H&T in the fridge. It broadcasts once a minute, so a reading only counts as
/// old after a few missed broadcasts.
private struct FridgeCard: View {
    let reading: BTHome.Reading?
    /// The hub's state ("cold" / "warm" / "freezing") and its word, via VanBLE.
    let state: String?
    let word: String?
    let updated: Date?
    let staleAfter: TimeInterval
    let encrypted: Bool
    let scanning: Bool
    let now: Date
    var viaHub = false

    var body: some View {
        let r = reading ?? VanBLE.placeholderFridge
        let fresh = updated.map { now.timeIntervalSince($0) <= staleAfter } ?? false
        let f = r.temperatureF
        return Card(title: "Fridge", icon: "refrigerator.fill", tint: Theme.glacier, updated: updated, now: now, tappable: true,
                    staleAfter: staleAfter, skeleton: reading == nil, connecting: scanning && !fresh && !viaHub,
                    viaHub: viaHub) {
            HStack(alignment: .firstTextBaseline) {
                BigValue(value: f.map { String(format: "%.0f", $0) } ?? "—", unit: "°F")
                Spacer()
                if f != nil, let word, let state { Chip(text: word, color: Theme.fridge(state: state)) }
            }
            StatRow(items: [
                ("Humidity", r.humidityPercent.map { String(format: "%.0f%%", $0) } ?? "—"),
                ("Sensor battery", r.batteryPercent.map { "\($0)%" } ?? "—"),
            ])
            if encrypted {
                Warning(text: "Sensor is encrypted. Remove its passkey in the Shelly app.")
            } else if let b = r.batteryPercent, b <= 15 {
                Warning(text: "Sensor battery low")
            }
        }
    }
}

/// Mopeka Pro Check under the 10 lb tank.
private struct PropaneCard: View {
    let reading: Mopeka.Reading?
    /// The tank's fill (0–1) and pounds left: the hub's, when it sends them (VanBLE.propaneFraction).
    let fraction: Double?
    let pounds: Double?
    let level: VanBLE.HubLevel?
    let staleAfter: TimeInterval
    let updated: Date?
    let confidentAt: Date?
    let claimed: Bool
    let scanning: Bool
    let now: Date
    var viaHub = false

    var body: some View {
        let r = reading ?? VanBLE.placeholderPropane
        // Never heard: a greyed placeholder fill so the layout shows.
        let fraction = reading == nil ? 0.6 : self.fraction
        let pounds = reading == nil ? 6.3 : self.pounds
        let fresh = updated.map { now.timeIntervalSince($0) <= staleAfter } ?? false
        return Card(title: "Propane", icon: "cylinder.fill", tint: Theme.teak, updated: updated, now: now,
                    tappable: claimed, staleAfter: staleAfter, skeleton: reading == nil,
                    connecting: claimed && scanning && !fresh && !viaHub, viaHub: viaHub) {
            HStack(alignment: .firstTextBaseline) {
                BigValue(value: fraction.map { String(format: "%.0f", $0 * 100) } ?? "—", unit: "%")
                Spacer()
                if let pounds {
                    Text(String(format: "~%.1f lb left", pounds))
                        .font(.title3.monospacedDigit().weight(.semibold))
                }
            }
            Meter(fraction: reading == nil ? 0 : fraction ?? 0, color: Theme.level(level, good: Theme.teak))
            StatRow(items: [
                ("Sensor", r.quality.stars),
                ("Tank temp", "\(r.temperatureF)°F"),
                ("Sensor battery", "\(r.batteryPercent)%"),
            ])
            if !claimed {
                Label("Hold SYNC on the sensor to add it. Brand new? Press it 5 times first to wake it.",
                      systemImage: "hand.tap.fill")
                    .font(.footnote.weight(.medium)).foregroundStyle(Theme.ink)
                    .unredacted()
            } else if reading != nil, !r.levelTrusted {
                Label(confidentAt.map { "Sensor unsure. Showing its last confident reading, from \($0.formatted(date: .omitted, time: .shortened))." }
                      ?? "Sensor unsure, so no level yet. Press SYNC on it to help it lock on.",
                      systemImage: "questionmark.circle.fill")
                    .font(.footnote.weight(.medium)).foregroundStyle(Theme.mustard)
            }
        }
    }

}

/// Starlink Mini, read over the van's Wi-Fi.
private struct SpaceBeamCard: View {
    let summary: Starlink.Summary?
    /// Set when the dish can't be reached ("No Wi-Fi", "Other Wi-Fi"); replaces its last state.
    let linkLabel: String?
    let updated: Date?
    let staleAfter: TimeInterval
    let now: Date
    var viaHub = false

    var body: some View {
        let s = summary ?? SpaceBeam.placeholder
        return Card(title: "Space Beam", icon: "antenna.radiowaves.left.and.right", tint: Theme.dusk,
                    updated: updated, now: now, tappable: summary != nil, staleAfter: staleAfter, skeleton: summary == nil,
                    viaHub: viaHub) {
            HStack(alignment: .firstTextBaseline) {
                VStack(alignment: .leading, spacing: 0) {
                    BigValue(value: s.latencyMs.map { String(format: "%.0f", $0) } ?? "—", unit: "ms")
                    Text(s.upFraction.map { String(format: "%.1f%% up", $0 * 100) } ?? " ")
                        .font(.subheadline.monospacedDigit().weight(.medium)).foregroundStyle(Theme.muted)
                }
                Spacer()
                if let linkLabel {
                    Chip(text: linkLabel, color: Theme.muted)
                } else {
                    Chip(text: s.stateName, color: s.state == .online ? Theme.dusk : Theme.rust)
                }
            }
            StatRow(items: [
                ("Obstructed", s.obstructedFraction.map { String(format: "%.1f%%", $0 * 100) } ?? "Learning…"),
                ("Packet loss", s.packetLoss.map { String(format: "%.1f%%", $0 * 100) } ?? "—"),
                ("Using", s.downlinkBps.map(bitRate) ?? "—"),
            ])
            if let a = s.alert {
                Warning(text: a)
            }
            if summary == nil {
                Label("Connect to the van's Starlink Wi-Fi.", systemImage: "wifi")
                    .font(.footnote.weight(.medium)).foregroundStyle(Theme.ink)
                    .unredacted()
            }
        }
    }

    private func bitRate(_ bps: Double) -> String {
        bps >= 1_000_000 ? String(format: "↓ %.1f Mbps", bps / 1_000_000) : String(format: "↓ %.0f kbps", bps / 1000)
    }
}

// MARK: - Building blocks

private struct Card<Content: View>: View {
    let title: String
    let icon: String
    let tint: Color
    let updated: Date?
    let now: Date
    var tappable = false
    /// Older than this, the reading is dimmed and marked as old.
    var staleAfter: TimeInterval = staleAfterSeconds
    /// Never seen this device: show the layout greyed out instead of numbers.
    var skeleton = false
    /// Not receiving from the device right now (a small spinner sits by the age).
    var connecting = false
    /// The reading came through the hub (remote), not the phone's own Bluetooth: a small globe while it's live.
    var viaHub = false
    @Environment(\.cardShowsSource) private var showsSource
    @ViewBuilder let content: () -> Content

    private var age: TimeInterval? { updated.map { now.timeIntervalSince($0) } }
    private var stale: Bool { (age ?? 0) > staleAfter }

    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            HStack {
                Label(title, systemImage: icon)
                    .font(.system(.headline, design: .rounded).weight(.bold))
                    .foregroundStyle(tint)
                Spacer()
                HStack(spacing: 5) {
                    if viaHub && showsSource && !skeleton && !stale {   // only on live readings; an old one shows just its age
                        Image(systemName: "globe")
                            .foregroundStyle(Theme.dusk)
                            .accessibilityLabel("Remote")
                    }
                    if connecting && (stale || skeleton) {
                        ProgressView().controlSize(.mini).tint(Theme.muted)
                    } else if !skeleton {
                        Circle().fill(stale ? Theme.mustard : tint).frame(width: 6, height: 6)
                    }
                    if let age, !skeleton { Text(ageText(age)) }
                }
                .font(.caption.monospacedDigit().weight(.medium))
                .foregroundStyle(Theme.muted)
                if tappable {
                    Image(systemName: "chevron.right")
                        .font(.caption.weight(.bold))
                        .foregroundStyle(Theme.muted)
                }
            }
            content()
                .redacted(reason: skeleton ? .placeholder : [])
                .opacity(skeleton ? 0.5 : (stale ? 0.55 : 1))
                .animation(.easeOut(duration: 0.25), value: stale)
        }
        .padding(16)
        .padding(.leading, 4)
        .background(Theme.card)
        .overlay(alignment: .leading) {
            Rectangle().fill(tint).frame(width: 5)   // painted accent edge
        }
        .clipShape(RoundedRectangle(cornerRadius: 20, style: .continuous))
        .overlay {
            RoundedRectangle(cornerRadius: 20, style: .continuous).strokeBorder(Theme.cardEdge, lineWidth: 1)
        }
    }
}

/// Subtle press feedback for tappable cards.
private struct PressableCard: ButtonStyle {
    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .scaleEffect(configuration.isPressed ? 0.98 : 1)
            .animation(.snappy(duration: 0.15), value: configuration.isPressed)
    }
}

struct BigValue: View {
    let value: String
    let unit: String
    var body: some View {
        HStack(alignment: .firstTextBaseline, spacing: 2) {
            Text(value).font(.system(size: 52, weight: .bold, design: .rounded).monospacedDigit())
            Text(unit).font(.system(.title2, design: .rounded).weight(.semibold)).foregroundStyle(Theme.muted)
        }
    }
}

struct Meter: View {
    let fraction: Double
    let color: Color
    var body: some View {
        GeometryReader { g in
            ZStack(alignment: .leading) {
                Capsule().fill(Theme.track)
                Capsule().fill(color).frame(width: g.size.width * max(0, min(1, fraction)))
            }
        }
        .frame(height: 8)
    }
}

struct Chip: View {
    let text: String
    let color: Color
    var body: some View {
        Text(text)
            .font(.subheadline.weight(.semibold))
            .padding(.horizontal, 10).padding(.vertical, 4)
            .background(Capsule().fill(color.opacity(0.16)))
            .foregroundStyle(color)
    }
}

struct Warning: View {
    let text: String
    var body: some View {
        Label(text, systemImage: "exclamationmark.triangle.fill")
            .font(.footnote.weight(.medium)).foregroundStyle(Theme.rust)
    }
}

struct StatRow: View {
    let items: [(String, String)]
    var body: some View {
        HStack(alignment: .top) {
            ForEach(items.indices, id: \.self) { i in
                VStack(alignment: .leading, spacing: 2) {
                    Text(items[i].0).font(.caption.weight(.medium)).foregroundStyle(Theme.muted)
                    Text(items[i].1).font(.subheadline.monospacedDigit().weight(.semibold))
                }
                if i < items.count - 1 { Spacer() }
            }
        }
    }
}


#Preview("Day") {
    DashboardView(ble: VanBLE(demo: true), spaceBeam: SpaceBeam(demo: true), remote: RemoteVan(demo: true), hubLink: HubLink())
}

#Preview("Night") {
    DashboardView(ble: VanBLE(demo: true), spaceBeam: SpaceBeam(demo: true), remote: RemoteVan(demo: true), hubLink: HubLink())
        .preferredColorScheme(.dark)
}

private struct CardShowsSourceKey: EnvironmentKey { static let defaultValue = true }
extension EnvironmentValues {
    /// Whether a card marks a reading that came through the hub (off when everything does).
    var cardShowsSource: Bool {
        get { self[CardShowsSourceKey.self] }
        set { self[CardShowsSourceKey.self] = newValue }
    }
}
