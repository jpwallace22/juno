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
                                    link: ble.batteryLink, now: context.date, viaHub: ble.viaHub.contains(.battery),
                                    day: remote.day?.battery)
                    }
                    .buttonStyle(PressableCard())
                    Button { panel = .solar } label: {
                        SolarCard(reading: ble.solar, updated: ble.solarUpdated, staleAfter: ble.staleAfter(.solar),
                                  scanning: ble.bluetoothReady, now: context.date, viaHub: ble.viaHub.contains(.solar),
                                  day: remote.day?.solar)
                    }
                    .buttonStyle(PressableCard())
                    Button { panel = .heater } label: {
                        HeaterCard(status: ble.heaterStatus, stateLabel: ble.heaterStateLabel,
                                   sensors: ble.heaterSensors, updated: ble.heaterUpdated, staleAfter: ble.staleAfter(.heater),
                                   link: ble.heaterLink, now: context.date, viaHub: ble.viaHub.contains(.heater),
                                   day: remote.day?.inside)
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
                                   viaHub: ble.viaHub.contains(.fridge), day: remote.day?.fridge)
                    }
                    .buttonStyle(PressableCard())
                    AirCard(air: ble.air, level: ble.airLevel, updated: ble.airUpdated,
                            staleAfter: ble.staleAfter(.air), now: context.date, day: remote.day?.air)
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
        // A tapped notification opens its device (the hub's tap target; unknown ones just open Juno).
        .onChange(of: Notifications.shared.opening, initial: true) { _, tap in
            guard let tap else { return }
            Notifications.shared.opening = nil
            let panels: [String: Panel] = ["battery": .battery, "solar": .solar, "heater": .heater, "fridge": .fridge,
                                           "propane": .propane, "starlink": .spaceBeam, "hub": .hub]
            if let p = panels[tap] { panel = p }
        }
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
    var day: HubDay.Series? = nil

    var body: some View {
        let r = reading ?? VanBLE.placeholderBattery
        return Card(title: "Battery", icon: Theme.Icon.battery, tint: Theme.forest, updated: updated, now: now, tappable: true,
             staleAfter: staleAfter, skeleton: reading == nil, connecting: link != .connected && !viaHub, viaHub: viaHub,
             alarm: level == nil || level == .good ? nil : Theme.level(level, good: Theme.forest)) {
                HStack(alignment: .bottom) {
                    BigValue(value: "\(r.socPercent)", unit: "%")
                    Spacer()
                    Sparkline(series: day, color: Theme.forest, minSpan: 10)
                }
                Meter(fraction: reading == nil ? 0 : Double(r.socPercent) / 100, color: Theme.level(level, good: Theme.forest))
                HStack(spacing: 14) {
                    Text(String(format: "%.2f V", r.volts))
                    Text(flowText(r)).foregroundStyle(flowColor(r))
                    Spacer()
                    Text((estimate ?? r.estimate).label).foregroundStyle(Theme.muted)
                }
                .font(.callout.monospacedDigit().weight(.semibold))
                RuledStatRow(items: [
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
    var day: HubDay.Series? = nil

    var body: some View {
        let r = reading ?? VanBLE.placeholderSolar
        let fresh = updated.map { now.timeIntervalSince($0) <= staleAfter } ?? false
        return Card(title: "Solar", icon: Theme.Icon.solar, tint: Theme.mustard, updated: updated, now: now, tappable: true,
             staleAfter: staleAfter, skeleton: reading == nil, connecting: scanning && !fresh && !viaHub, viaHub: viaHub,
             alarm: (r.error ?? 0) != 0 ? Theme.rust : nil) {
                HStack(alignment: .bottom) {
                    HStack(alignment: .firstTextBaseline, spacing: 10) {
                        BigValue(value: r.pvWatts.map(String.init) ?? "—", unit: "W")
                        Chip(text: r.chargeStateName, color: Theme.mustard)
                    }
                    Spacer()
                    Sparkline(series: day, color: Theme.mustard, minSpan: 50, fromZero: true)
                }
                RuledStatRow(items: [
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
    /// Inside, over the day (the heater's room sensor).
    var day: HubDay.Series? = nil

    var body: some View {
        let skeleton = status == nil && sensors == nil
        let status = status ?? (skeleton ? VanBLE.placeholderHeaterStatus : nil)
        let sensors = sensors ?? (skeleton ? VanBLE.placeholderHeaterSensors : nil)
        return Card(title: "Heater", icon: Theme.Icon.heater, tint: Theme.apricot, updated: updated, now: now, tappable: true,
             staleAfter: staleAfter, skeleton: skeleton, connecting: link != .connected && !viaHub, viaHub: viaHub,
             alarm: status?.faultName != nil ? Theme.rust : nil) {
            let unit = status?.unit == .celsius ? "°C" : "°F"
            HStack(alignment: .bottom) {
                HStack(alignment: .firstTextBaseline, spacing: 8) {
                    BigValue(value: sensors?.roomTemp.map(String.init) ?? "—", unit: unit)
                    Text("inside").font(.subheadline.weight(.semibold)).foregroundStyle(Theme.muted)
                }
                Spacer()
                Sparkline(series: day, color: Theme.apricot, minSpan: 6)
            }
            if let s = status {
                HStack(spacing: 10) {
                    Chip(text: stateLabel ?? s.stateName, color: s.isOn ? Theme.apricot : Theme.muted)
                    Text(s.thermostatMode ? "Set \(s.setTemp)\(unit)" : "Gear \(s.gear)")
                    Spacer()
                    if let lh = lowHigh(day) { Text(lh) }
                }
                .font(.subheadline.monospacedDigit().weight(.semibold)).foregroundStyle(Theme.muted)
            }
            RuledStatRow(items: [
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
    var day: HubDay.Series? = nil

    var body: some View {
        let r = reading ?? VanBLE.placeholderFridge
        let fresh = updated.map { now.timeIntervalSince($0) <= staleAfter } ?? false
        let f = r.temperatureF
        return Card(title: "Fridge", icon: Theme.Icon.fridge, tint: Theme.glacier, updated: updated, now: now, tappable: true,
                    staleAfter: staleAfter, skeleton: reading == nil, connecting: scanning && !fresh && !viaHub,
                    viaHub: viaHub, alarm: state == nil || state == "cold" ? nil : Theme.fridge(state: state!)) {
            HStack(alignment: .bottom) {
                HStack(alignment: .firstTextBaseline, spacing: 10) {
                    BigValue(value: f.map { String(format: "%.0f", $0) } ?? "—", unit: "°F")
                    if f != nil, let word, let state { Chip(text: word, color: Theme.fridge(state: state)) }
                }
                Spacer()
                Sparkline(series: day, color: Theme.glacier, minSpan: 4)
            }
            if let lh = lowHigh(day) {
                HStack {
                    Text(lh)
                    Spacer()
                    Text("24 h")
                }
                .font(.subheadline.monospacedDigit().weight(.semibold)).foregroundStyle(Theme.muted)
            }
            RuledStatRow(items: [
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
        return Card(title: "Propane", icon: Theme.Icon.propane, tint: Theme.teak, updated: updated, now: now,
                    tappable: claimed, staleAfter: staleAfter, skeleton: reading == nil,
                    connecting: claimed && scanning && !fresh && !viaHub, viaHub: viaHub,
                    alarm: level == nil || level == .good ? nil : Theme.level(level, good: Theme.teak)) {
            HStack(alignment: .firstTextBaseline) {
                BigValue(value: fraction.map { String(format: "%.0f", $0 * 100) } ?? "—", unit: "%")
                Spacer()
                if let pounds {
                    Text(String(format: "%.1f lb", pounds))
                        .font(.title3.monospacedDigit().weight(.semibold))
                }
            }
            Meter(fraction: reading == nil ? 0 : fraction ?? 0, color: Theme.level(level, good: Theme.teak))
            RuledStatRow(items: [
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

/// The hub's CO2 sensor, as the hub screen shows it (approved mockup): the hub's word big, in ink (amber
/// or red only for a warning), its 24-hour line beside it, the ppm underneath.
private struct AirCard: View {
    let air: VanSnapshot.Air?
    let level: VanBLE.HubLevel?
    let updated: Date?
    let staleAfter: TimeInterval
    let now: Date
    var day: HubDay.Series? = nil

    var body: some View {
        let a = air ?? VanSnapshot.Air(co2: 600, word: "Fresh", level: "good")
        let warning: Color? = level == .low ? Theme.mustard : level == .critical ? Theme.rust : nil
        return Card(title: "Air", icon: Theme.Icon.air, tint: Theme.muted, updated: updated, now: now,
                    staleAfter: staleAfter, skeleton: air == nil, viaHub: true, alarm: warning) {
            HStack(alignment: .bottom) {
                Text(a.word ?? "\(a.co2)")
                    .font(.system(size: 48, weight: .bold, design: .rounded))
                    .foregroundStyle(warning ?? Theme.ink)
                    .lineLimit(1)
                    .fixedSize()
                Spacer()
                Sparkline(series: day, color: Theme.muted, minSpan: 300)
            }
            HStack {
                Text("\(a.co2) ppm")
                Spacer()
                if day?.drawable == true { Text("24 h") }
            }
            .font(.subheadline.monospacedDigit().weight(.semibold)).foregroundStyle(Theme.muted)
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
        return Card(title: "Space Beam", icon: Theme.Icon.starlink, tint: Theme.dusk,
                    updated: updated, now: now, tappable: summary != nil, staleAfter: staleAfter, skeleton: summary == nil,
                    viaHub: viaHub, alarm: summary != nil && linkLabel == nil && s.state != .online ? Theme.rust : nil) {
            HStack(alignment: .firstTextBaseline) {
                BigValue(value: s.latencyMs.map { String(format: "%.0f", $0) } ?? "—", unit: "ms")
                Spacer()
                if let linkLabel {
                    Chip(text: linkLabel, color: Theme.muted)
                } else {
                    Chip(text: s.stateName, color: s.state == .online ? Theme.dusk : Theme.rust)
                }
            }
            RuledStatRow(items: [
                ("Up", s.upFraction.map { String(format: "%.1f%%", $0 * 100) } ?? "—"),
                ("Obstructed", s.obstructedFraction.map { String(format: "%.1f%%", $0 * 100) } ?? "Learning…"),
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
    /// A live warning (the hub's level or state): the edge takes its colour instead of the card's.
    var alarm: Color? = nil
    @Environment(\.cardShowsSource) private var showsSource
    @ViewBuilder let content: () -> Content

    private var age: TimeInterval? { updated.map { now.timeIntervalSince($0) } }
    private var stale: Bool { (age ?? 0) > staleAfter }

    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            // The design system's header (docs/DESIGN.md): icon and title in the card's colour; a dot in
            // the same colour, filled while live, an outline once stale and only then the age.
            HStack(spacing: 7) {
                Image(systemName: icon).font(.system(size: 15, weight: .bold))
                Text(title.uppercased()).font(.system(size: 13, weight: .heavy, design: .rounded)).tracking(0.8)
                Spacer()
                HStack(spacing: 6) {
                    if viaHub && showsSource && !skeleton && !stale {   // only on live readings; an old one shows just its age
                        Image(systemName: "globe")
                            .foregroundStyle(Theme.dusk)
                            .accessibilityLabel("Remote")
                    }
                    if connecting && (stale || skeleton) {
                        ProgressView().controlSize(.mini).tint(Theme.muted)
                    } else if !skeleton {
                        if stale {
                            Circle().strokeBorder(tint, lineWidth: 2).frame(width: 8, height: 8)
                        } else {
                            Circle().fill(tint).frame(width: 8, height: 8)
                        }
                    }
                    if let age, stale, !skeleton { Text(shortAge(age)) }
                }
                .font(.caption.monospacedDigit().weight(.semibold))
                .foregroundStyle(Theme.muted)
                .accessibilityElement(children: .combine)
                .accessibilityLabel(skeleton ? "" : stale ? "Old reading, \(age.map(shortAge) ?? "")" : "Live")
                if tappable {
                    Image(systemName: "chevron.right")
                        .font(.caption.weight(.bold))
                        .foregroundStyle(Theme.muted)
                }
            }
            .foregroundStyle(tint)
            content()
                .redacted(reason: skeleton ? .placeholder : [])
                .opacity(skeleton ? 0.5 : (stale ? 0.55 : 1))
                .animation(.easeOut(duration: 0.25), value: stale)
        }
        .padding(16)
        .padding(.leading, 4)
        .background(Theme.card)
        .overlay(alignment: .leading) {
            // Painted accent edge: a live warning's colour, plain if never heard, else the card's.
            Rectangle().fill(skeleton ? Theme.cardEdge : (alarm != nil && !stale ? alarm! : tint))
                .frame(width: Theme.Size.accentEdge)
        }
        .clipShape(RoundedRectangle(cornerRadius: Theme.Size.cardRadius, style: .continuous))
        .overlay {
            RoundedRectangle(cornerRadius: Theme.Size.cardRadius, style: .continuous).strokeBorder(Theme.cardEdge, lineWidth: 1)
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
        .lineLimit(1)
        .fixedSize()  // never wraps: the sparkline beside it gives way instead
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

/// The hub's 24 hours as a line with a faint area under it (docs/DESIGN.md); unknown points leave gaps.
/// The y range is at least `minSpan` wide so noise stays flat; `fromZero` starts it at 0 (solar).
struct Sparkline: View {
    let series: HubDay.Series?
    let color: Color
    var minSpan: Double = 1
    var fromZero = false

    var body: some View {
        Canvas { ctx, size in
            guard let s = series, s.drawable else { return }
            let known = s.p.compactMap { $0 }
            var lo = known.min()!, hi = known.max()!
            if fromZero { lo = min(lo, 0) }
            if hi - lo < minSpan {
                if !fromZero { lo -= (minSpan - (hi - lo)) / 2 }
                hi = lo + minSpan
            }
            let n = s.p.count
            let x = { (i: Int) in CGFloat(i) * size.width / CGFloat(max(1, n - 1)) }
            let y = { (v: Double) in 1.5 + (size.height - 3) * CGFloat(1 - (v - lo) / (hi - lo)) }
            var line = Path(), area = Path()
            var i = 0
            while i < n {
                guard let v0 = s.p[i] else { i += 1; continue }
                var run = [CGPoint(x: x(i), y: y(v0))]
                i += 1
                while i < n, let v = s.p[i] { run.append(CGPoint(x: x(i), y: y(v))); i += 1 }
                guard run.count >= 2 else { continue }
                line.addLines(run)
                area.addLines([CGPoint(x: run[0].x, y: size.height)] + run + [CGPoint(x: run.last!.x, y: size.height)])
                area.closeSubpath()
            }
            ctx.fill(area, with: .color(color.opacity(0.18)))
            ctx.stroke(line, with: .color(color), style: StrokeStyle(lineWidth: 2.5, lineCap: .round, lineJoin: .round))
        }
        .frame(minWidth: 64, maxWidth: 132)  // gives way to the value and chip beside it
        .frame(height: 46)
        .accessibilityHidden(true)
    }
}

/// "low 64° · high 81°" from the hub's day series; nil if it has none.
func lowHigh(_ s: HubDay.Series?) -> String? {
    guard let lo = s?.lo, let hi = s?.hi else { return nil }
    return "low \(Int(lo.rounded()))° · high \(Int(hi.rounded()))°"
}

struct Chip: View {
    let text: String
    let color: Color
    var body: some View {
        Text(text)
            .font(.subheadline.weight(.semibold))
            .lineLimit(1)
            .fixedSize()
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

/// A card's stat row, set off from what's above it by a hairline (docs/DESIGN.md mockup).
struct RuledStatRow: View {
    let items: [(String, String)]
    var body: some View {
        StatRow(items: items)
            .padding(.top, 10)
            .overlay(alignment: .top) { Rectangle().fill(Theme.cardEdge).frame(height: 1) }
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
