#if canImport(JunoKit)
import JunoKit
#endif
import SwiftUI

// MARK: - Shared sheet chrome

struct PanelHeader: View {
    let title: String
    let icon: String
    let tint: Color
    let subtitle: String?

    var body: some View {
        HStack(alignment: .center) {
            Label(title, systemImage: icon)
                .font(.system(.title3, design: .rounded).weight(.bold))
                .foregroundStyle(tint)
            if let subtitle {
                Text("· \(subtitle)").font(.subheadline.weight(.semibold)).foregroundStyle(Theme.muted)
            }
            Spacer()
        }
    }
}

struct PanelSection<Content: View>: View {
    let title: String
    var trailing: String? = nil
    @ViewBuilder let content: () -> Content

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack {
                Text(title).font(.caption.weight(.semibold)).foregroundStyle(Theme.muted)
                Spacer()
                if let trailing { Text(trailing).font(.caption.monospacedDigit().weight(.semibold)).foregroundStyle(Theme.muted) }
            }
            content()
        }
        .padding(14)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(RoundedRectangle(cornerRadius: 16, style: .continuous).fill(Theme.card))
        .overlay(RoundedRectangle(cornerRadius: 16, style: .continuous).strokeBorder(Theme.cardEdge, lineWidth: 1))
    }
}

/// Shown under a sheet's header when its numbers aren't live: how old they are, and that
/// Juno is still trying. Hidden while readings are fresh.
struct StaleNote: View {
    let updated: Date?
    let connecting: Bool
    var staleAfter = staleAfterSeconds

    var body: some View {
        TimelineView(.periodic(from: .now, by: 1)) { ctx in
            let age = updated.map { ctx.date.timeIntervalSince($0) }
            if age == nil || age! > staleAfter {
                HStack(spacing: 6) {
                    if connecting { ProgressView().controlSize(.mini).tint(Theme.muted) }
                    Text(age.map { "Last reading \(ageText($0)) · " + (connecting ? "reconnecting" : "not in range") }
                         ?? (connecting ? "Connecting for the first time…" : "Not in range"))
                }
                .font(.footnote.weight(.medium))
                .foregroundStyle(Theme.muted)
                .frame(maxWidth: .infinity, alignment: .leading)
            }
        }
    }
}

extension View {
    /// Never-seen skeleton, or dimmed when the reading is old.
    func readingStyle(skeleton: Bool, updated: Date?, staleAfter: TimeInterval = staleAfterSeconds) -> some View {
        TimelineView(.periodic(from: .now, by: 1)) { ctx in
            let stale = updated.map { ctx.date.timeIntervalSince($0) > staleAfter } ?? true
            self.redacted(reason: skeleton ? .placeholder : [])
                .opacity(skeleton ? 0.5 : (stale ? 0.55 : 1))
        }
    }
}

extension View {
    /// `full`: open at full height (sheets with more than fits in half the screen).
    func panelStyle(full: Bool = false) -> some View {
        self
            .padding(20)
            .foregroundStyle(Theme.ink)
            .background(Theme.background.ignoresSafeArea())
            .presentationDetents(full ? [.large] : [.medium, .large])
            .presentationDragIndicator(.visible)
    }
}

// MARK: - Battery

struct BatteryDetailView: View {
    let van: Van

    var body: some View {
        ScrollView {
            VStack(spacing: 14) {
                PanelHeader(title: "Battery", icon: "battery.100.bolt", tint: Theme.forest, subtitle: van.battery.map(direction))
                StaleNote(updated: van.batteryUpdated, connecting: true, staleAfter: van.staleAfter(.battery))
                let r = van.battery ?? Van.placeholderBattery
                VStack(spacing: 14) {
                    runtime(r)
                    cells(r)
                    health(r)
                }
                .readingStyle(skeleton: van.battery == nil, updated: van.batteryUpdated, staleAfter: van.staleAfter(.battery))
            }
        }
        .scrollBounceBehavior(.basedOnSize)
        .panelStyle()
    }

    private func direction(_ r: Redodo.Reading) -> String {
        r.amps > 0.3 ? "Charging" : (r.amps < -0.3 ? "Discharging" : "Idle")
    }

    private func runtime(_ r: Redodo.Reading) -> some View {
        PanelSection(title: "Time") {
            Text(van.batteryEstimate?.label ?? "—")
                .font(.system(size: 40, weight: .bold, design: .rounded).monospacedDigit())
            Text(abs(r.amps) < 0.05 ? "No current flowing"
                 : String(format: "at %@%.1f A (%@%.0f W)", r.amps > 0 ? "+" : "", r.amps, r.amps > 0 ? "+" : "", r.watts))
                .font(.subheadline.monospacedDigit().weight(.medium))
                .foregroundStyle(Theme.muted)
        }
    }

    private func cells(_ r: Redodo.Reading) -> some View {
        let delta = r.cellDeltaMillivolts
        let deltaColor = delta > 100 ? Theme.rust : (delta > 50 ? Theme.mustard : Theme.forest)
        let lo = r.cellMillivolts.min(), hi = r.cellMillivolts.max()
        return PanelSection(title: "Cells", trailing: "Δ \(delta) mV") {
            LazyVGrid(columns: [GridItem(.flexible(), spacing: 12), GridItem(.flexible(), spacing: 12)], spacing: 10) {
                ForEach(Array(r.cellMillivolts.enumerated()), id: \.offset) { i, mv in
                    VStack(alignment: .leading, spacing: 4) {
                        HStack {
                            Text("Cell \(i + 1)").font(.caption.weight(.medium)).foregroundStyle(Theme.muted)
                            Spacer()
                            Text(String(format: "%.3f V", Double(mv) / 1000))
                                .font(.subheadline.monospacedDigit().weight(.semibold))
                                .foregroundStyle(r.cellMillivolts.count > 1 && (mv == lo || mv == hi) && delta > 50 ? deltaColor : Theme.ink)
                        }
                        // LiFePO4 working range ~3.0–3.65 V
                        Meter(fraction: (Double(mv) - 3000) / 650, color: deltaColor)
                    }
                }
            }
            Text(delta <= 50 ? "Well balanced." : (delta <= 100 ? "Slightly out of balance." : "Out of balance; worth keeping an eye on."))
                .font(.footnote).foregroundStyle(Theme.muted)
        }
    }

    private func health(_ r: Redodo.Reading) -> some View {
        PanelSection(title: "Health") {
            StatRow(items: [
                ("Health", "\(r.healthPercent)%"),
                ("Cycles", "\(r.cycles)"),
                ("Cell temp", "\(fahrenheit(r.cellTempC))°F"),
                ("BMS temp", "\(fahrenheit(r.mosfetTempC))°F"),
            ])
            Divider().overlay(Theme.cardEdge)
            if let w = van.batteryWarning {
                Warning(text: w)
            } else {
                Label("Protection: all clear", systemImage: "checkmark.shield.fill")
                    .font(.footnote.weight(.medium)).foregroundStyle(Theme.forest)
            }
        }
    }
}

// MARK: - Solar

struct SolarDetailView: View {
    let van: Van

    var body: some View {
        ScrollView {
            VStack(spacing: 14) {
                PanelHeader(title: "Solar", icon: "sun.max.fill", tint: Theme.mustard, subtitle: van.solar?.chargeStateName)
                StaleNote(updated: van.solarUpdated, connecting: true, staleAfter: van.staleAfter(.solar))
                let r = van.solar ?? Van.placeholderSolar
                VStack(spacing: 14) {
                    flow(r)
                    stage(r)
                    PanelSection(title: "Today") {
                        StatRow(items: [
                            ("Collected", r.yieldTodayWh.map { $0 >= 1000 ? String(format: "%.2f kWh", Double($0) / 1000) : "\($0) Wh" } ?? "—"),
                            ("Output", r.batteryAmps.map { String(format: "%.1f A", $0) } ?? "—"),
                            ("Voltage", r.batteryVolts.map { String(format: "%.2f V", $0) } ?? "—"),
                        ])
                    }
                }
                .readingStyle(skeleton: van.solar == nil, updated: van.solarUpdated, staleAfter: van.staleAfter(.solar))
            }
        }
        .scrollBounceBehavior(.basedOnSize)
        .panelStyle()
    }

    /// Solar → van ← / → battery. Van use is inferred: charger output − battery charge.
    private func flow(_ r: Victron.SolarReading) -> some View {
        let solarW = (r.batteryVolts ?? 0) * (r.batteryAmps ?? 0)
        let batteryW = van.battery?.watts
        let vanW = batteryW.map { max(solarW - $0, 0) }
        return PanelSection(title: "Power flow") {
            HStack(alignment: .center, spacing: 6) {
                FlowNode(icon: "sun.max.fill", tint: Theme.mustard, value: "\(r.pvWatts ?? Int(solarW)) W", label: "Solar")
                FlowArrow(pointsRight: true, active: solarW > 1)
                FlowNode(icon: "box.truck.fill", tint: Theme.teak,
                         value: vanW.map { "~\(Int($0.rounded())) W" } ?? "—", label: "Van")
                FlowArrow(pointsRight: (batteryW ?? 0) >= 0, active: abs(batteryW ?? 0) > 1)
                FlowNode(icon: "battery.100.bolt", tint: Theme.forest,
                         value: batteryW.map { String(format: "%@%.0f W", $0 > 0.5 ? "+" : "", $0) } ?? "—", label: "Battery")
            }
            Text(flowCaption(solarW: solarW, batteryW: batteryW))
                .font(.footnote).foregroundStyle(Theme.muted)
        }
    }

    private func flowCaption(solarW: Double, batteryW: Double?) -> String {
        guard let b = batteryW else { return "Battery not connected, so van use can't be worked out yet." }
        if solarW < 1 { return b < -1 ? "No sun; the battery is running the van." : "No sun and very little being used." }
        if b > 1 { return "Solar is covering the van and charging the battery." }
        if b < -1 { return "The van is using more than the sun provides; the battery is making up the difference." }
        return "Solar is covering everything the van is using."
    }

    private func stage(_ r: Victron.SolarReading) -> some View {
        PanelSection(title: "Charge stage") {
            HStack {
                Chip(text: r.chargeStateName, color: Theme.mustard)
                Spacer()
            }
            if let s = r.chargeState, let d = Victron.chargeStateDescriptions[s] {
                Text(d).font(.subheadline).foregroundStyle(Theme.ink)
            }
            if let w = van.solarWarning { Warning(text: w) }
        }
    }
}

private struct FlowNode: View {
    let icon: String
    let tint: Color
    let value: String
    let label: String

    var body: some View {
        VStack(spacing: 6) {
            Image(systemName: icon)
                .font(.title3)
                .foregroundStyle(tint)
                .frame(width: 48, height: 48)
                .background(Circle().fill(tint.opacity(0.14)))
            Text(value).font(.subheadline.monospacedDigit().weight(.bold)).lineLimit(1).minimumScaleFactor(0.7)
            Text(label).font(.caption.weight(.medium)).foregroundStyle(Theme.muted)
        }
        .frame(maxWidth: .infinity)
    }
}

private struct FlowArrow: View {
    let pointsRight: Bool
    let active: Bool
    var body: some View {
        Image(systemName: pointsRight ? "arrow.right" : "arrow.left")
            .font(.subheadline.weight(.bold))
            .foregroundStyle(active ? Theme.ink : Theme.cardEdge)
            .padding(.bottom, 36)   // align with the icon circles
    }
}

#Preview("Battery") {
    Color.clear.sheet(isPresented: .constant(true)) { BatteryDetailView(van: Van(demo: true)) }
}

#Preview("Solar") {
    Color.clear.sheet(isPresented: .constant(true)) { SolarDetailView(van: Van(demo: true)) }
}

// MARK: - Fridge

struct FridgeDetailView: View {
    let van: Van

    var body: some View {
        ScrollView {
            VStack(spacing: 14) {
                let r = van.fridge ?? Van.placeholderFridge
                PanelHeader(title: "Fridge", icon: "refrigerator.fill", tint: Theme.glacier,
                            subtitle: van.fridge == nil ? nil : van.fridgeWord)
                StaleNote(updated: van.fridgeUpdated, connecting: true, staleAfter: van.staleAfter(.fridge))
                extremes(van.fridge24)
                sensor(r)
                    .readingStyle(skeleton: van.fridge == nil, updated: van.fridgeUpdated, staleAfter: van.staleAfter(.fridge))
            }
        }
        .scrollBounceBehavior(.basedOnSize)
        .panelStyle()
    }

    private func extremes(_ e: (low: Van.Extreme, high: Van.Extreme)?) -> some View {
        PanelSection(title: "Last 24 hours") {
            HStack(spacing: 10) {
                stat("Low", e?.low)
                stat("High", e?.high)
            }
            Text(e == nil ? "Nothing yet. Juno notes the low and high whenever it hears the sensor."
                          : "From the times Juno heard the sensor.")
                .font(.caption).foregroundStyle(Theme.muted)
        }
    }

    private func stat(_ title: String, _ x: Van.Extreme?) -> some View {
        VStack(alignment: .leading, spacing: 3) {
            Text(title).font(.caption.weight(.semibold)).foregroundStyle(Theme.muted)
            Text(x.map { String(format: "%.0f°F", $0.tempF) } ?? "—")
                .font(.system(size: 34, weight: .bold, design: .rounded).monospacedDigit())
                .foregroundStyle(x.map { $0.tempF > 40 ? Theme.rust : ($0.tempF < 33 ? Theme.mustard : Theme.ink) } ?? Theme.ink)
            Text(x.map { $0.date.formatted(date: .omitted, time: .shortened) } ?? " ")
                .font(.caption).foregroundStyle(Theme.muted)
        }
        .frame(maxWidth: .infinity, alignment: .leading)
    }

    private func sensor(_ r: BTHome.Reading) -> some View {
        PanelSection(title: "Sensor") {
            StatRow(items: [
                ("Humidity", r.humidityPercent.map { String(format: "%.0f%%", $0) } ?? "—"),
                ("Battery", r.batteryPercent.map { "\($0)%" } ?? "—"),
                ("Broadcasts", "Every minute"),
            ])
        }
    }
}

// MARK: - Propane

struct PropaneDetailView: View {
    let van: Van

    var body: some View {
        ScrollView {
            VStack(spacing: 14) {
                let r = van.propane ?? Van.placeholderPropane
                PanelHeader(title: "Propane", icon: "cylinder.fill", tint: Theme.teak,
                            subtitle: van.propaneFraction.map { String(format: "%.0f%%", $0 * 100) })
                StaleNote(updated: van.propaneUpdated, connecting: true, staleAfter: van.staleAfter(.propane))
                VStack(spacing: 14) {
                    PanelSection(title: "Confidence") {
                        Text(r.quality.stars).font(.title).foregroundStyle(Theme.teak)
                    }
                    level(r)
                }
                .readingStyle(skeleton: van.propane == nil, updated: van.propaneUpdated, staleAfter: van.staleAfter(.propane))
            }
        }
        .scrollBounceBehavior(.basedOnSize)
        .panelStyle()
    }

    /// The accelerometer reads up to about ±0.125 G (≈7°) before it saturates.
    private static let tiltRange = 0.125

    private func degrees(_ g: Double) -> String {
        if abs(g) >= 127.0 / 1024 { return "> 7°" }
        return String(format: "%.0f°", abs(asin(max(-1, min(1, g))) * 180 / .pi))
    }

    private func level(_ r: Mopeka.Reading) -> some View {
        let flat = r.tiltDegrees < 1.5
        return PanelSection(title: "Level") {
            HStack(spacing: 24) {
                GeometryReader { g in
                    let radius = g.size.width / 2
                    let dx = max(-1, min(1, r.tiltX / Self.tiltRange)) * (radius - 9)
                    let dy = max(-1, min(1, r.tiltY / Self.tiltRange)) * (radius - 9)
                    ZStack {
                        Circle().fill(Theme.track)
                        Circle().strokeBorder(Theme.muted.opacity(0.4), lineWidth: 1).frame(width: radius * 0.6, height: radius * 0.6)
                        Rectangle().fill(Theme.muted.opacity(0.25)).frame(width: 1)
                        Rectangle().fill(Theme.muted.opacity(0.25)).frame(height: 1)
                        Circle().fill(flat ? Theme.forest : Theme.mustard)
                            .frame(width: 18, height: 18)
                            .offset(x: dx, y: -dy)
                            .animation(.snappy, value: dx)
                            .animation(.snappy, value: dy)
                    }
                }
                .frame(width: 96, height: 96)
                VStack(alignment: .leading, spacing: 10) {
                    tilt("Side to side", degrees(r.tiltX))
                    tilt("Front to back", degrees(r.tiltY))
                }
            }
        }
    }

    private func tilt(_ title: String, _ value: String) -> some View {
        VStack(alignment: .leading, spacing: 2) {
            Text(title).font(.caption.weight(.medium)).foregroundStyle(Theme.muted)
            Text(value).font(.system(.title3, design: .rounded).weight(.bold).monospacedDigit())
        }
    }
}

// MARK: - Space Beam

struct SpaceBeamDetailView: View {
    let spaceBeam: SpaceBeam

    var body: some View {
        ScrollView {
            VStack(spacing: 14) {
                let s = spaceBeam.summary ?? SpaceBeam.placeholder
                PanelHeader(title: "Space Beam", icon: "antenna.radiowaves.left.and.right", tint: Theme.dusk,
                            subtitle: spaceBeam.summary?.stateName)
                StaleNote(updated: spaceBeam.updated, connecting: false, staleAfter: spaceBeam.staleAfter)
                if let w = spaceBeam.warning { Warning(text: w) }
                VStack(spacing: 14) {
                    power(s)
                    dropouts(s)
                }
                .readingStyle(skeleton: spaceBeam.summary == nil, updated: spaceBeam.updated, staleAfter: spaceBeam.staleAfter)
            }
        }
        .scrollBounceBehavior(.basedOnSize)
        .panelStyle()
    }

    /// When the dish started: "2:10 PM", or "Tue 2:10 PM" if it wasn't today.
    private func since(_ uptime: TimeInterval) -> String {
        let start = (spaceBeam.updated ?? .now) - uptime
        return Calendar.current.isDateInToday(start)
            ? start.formatted(date: .omitted, time: .shortened)
            : start.formatted(.dateTime.weekday(.abbreviated).hour().minute())
    }

    private func watts(_ w: Double?) -> String { w.map { String(format: "%.0f W", $0) } ?? "—" }

    private func power(_ s: Starlink.Summary) -> some View {
        PanelSection(title: "Power") {
            HStack(alignment: .firstTextBaseline, spacing: 6) {
                Text(s.powerNowW.map { String(format: "%.0f", $0) } ?? "—")
                    .font(.system(size: 40, weight: .bold, design: .rounded).monospacedDigit())
                Text("W now").font(.title3.weight(.semibold)).foregroundStyle(Theme.muted)
            }
            StatRow(items: [
                ("15-min avg", watts(s.powerAvgW)),
                ("Low", watts(s.powerMinW)),
                ("High", watts(s.powerMaxW)),
            ])
        }
    }

    private func dropouts(_ s: Starlink.Summary) -> some View {
        PanelSection(title: "Dropouts", trailing: "since \(since(s.dishUptimeS))") {
            if s.dropouts.isEmpty {
                Text("None").font(.subheadline.weight(.semibold))
            }
            ForEach(s.dropouts, id: \.cause) { d in
                HStack {
                    Text(d.cause).font(.subheadline.weight(.semibold))
                    Spacer()
                    Text("\(d.count) \(d.count == 1 ? "time" : "times"), \(d.seconds < 60 ? String(format: "%.0f s", d.seconds) : durationText(d.seconds)) total")
                        .font(.subheadline.monospacedDigit()).foregroundStyle(Theme.muted)
                }
            }
        }
    }
}

// MARK: - Air

/// The hub's own sensor (approved mockup): CO2, temperature and humidity now, and CO2's last 24 hours.
struct AirDetailView: View {
    let van: Van
    let day: HubDay.Series?

    var body: some View {
        ScrollView {
            VStack(spacing: 14) {
                let a = van.air ?? VanSnapshot.Air(co2: 600)
                PanelHeader(title: "Air", icon: Theme.Icon.air, tint: Theme.muted, subtitle: van.air?.word)
                StaleNote(updated: van.airUpdated, connecting: false, staleAfter: van.staleAfter(.air))
                VStack(spacing: 14) {
                    PanelSection(title: "Now") {
                        HStack(alignment: .top) {
                            now("CO2", "\(a.co2)", unit: " ppm")
                            now("Temperature", a.tempF.map { String(format: "%.0f°F", $0) } ?? "—")
                            now("Humidity", a.rh.map { String(format: "%.0f%%", $0) } ?? "—")
                        }
                    }
                    PanelSection(title: "CO2, last 24 hours") {
                        HStack(spacing: 10) {
                            extreme("Low", day?.lo)
                            extreme("High", day?.hi)
                        }
                        Sparkline(series: day, color: Theme.muted, minSpan: 300, maxWidth: .infinity)
                            .frame(height: 56)
                    }
                }
                .readingStyle(skeleton: van.air == nil, updated: van.airUpdated, staleAfter: van.staleAfter(.air))
            }
        }
        .scrollBounceBehavior(.basedOnSize)
        .panelStyle()
    }

    private func now(_ title: String, _ value: String, unit: String = "") -> some View {
        VStack(alignment: .leading, spacing: 3) {
            Text(title).font(.caption.weight(.semibold)).foregroundStyle(Theme.muted)
            (Text(verbatim: value).font(.system(.title2, design: .rounded).weight(.bold).monospacedDigit())
             + Text(unit).font(.subheadline.weight(.semibold)).foregroundColor(Theme.muted))
        }
        .frame(maxWidth: .infinity, alignment: .leading)
    }

    private func extreme(_ title: String, _ v: Double?) -> some View {
        VStack(alignment: .leading, spacing: 3) {
            Text(title).font(.caption.weight(.semibold)).foregroundStyle(Theme.muted)
            Text(verbatim: v.map { "\(Int($0.rounded()))" } ?? "—")  // "1240", as the hub writes it
                .font(.system(size: 34, weight: .bold, design: .rounded).monospacedDigit())
        }
        .frame(maxWidth: .infinity, alignment: .leading)
    }
}

#Preview("Air") {
    Color.clear.sheet(isPresented: .constant(true)) { AirDetailView(van: Van(demo: true), day: nil) }
}

// MARK: - Hub

/// The ESP32 hub in the van, as the Juno server last heard it (docs/HUB.md).
struct HubDetailView: View {
    let remote: RemoteVan
    let van: Van
    let hubLink: HubLink

    var body: some View {
        TimelineView(.periodic(from: .now, by: 1)) { ctx in
            ScrollView {
                VStack(spacing: 14) {
                    PanelHeader(title: "Hub", icon: "cpu", tint: Theme.forest, subtitle: statusText(now: ctx.date))
                    connection(now: ctx.date)
                    if let h = remote.health {
                        // Offline: these are the hub's last report (the header says how old), so dim them.
                        Group {
                            memory(h)
                            signals(h)
                            firmware(h)
                        }
                        .opacity(remote.hubOnline == false ? 0.55 : 1)
                    } else {
                        Text(remote.reachedServer == nil ? "Can't reach the Juno server." : "No health report yet.")
                            .font(.subheadline).foregroundStyle(Theme.muted)
                            .frame(maxWidth: .infinity, alignment: .leading)
                    }
                    NotificationsSection(remote: remote)
                }
            }
            .scrollBounceBehavior(.basedOnSize)
        }
        .panelStyle(full: true)
    }

    private func statusText(now: Date) -> String {
        switch remote.hubOnline {
        case .some(true): "Online"
        case .some(false): remote.lastSeen.map { "Offline · seen \(ageText(now.timeIntervalSince($0)))" } ?? "Offline"
        case .none: "Checking…"
        }
    }

    private func connection(now: Date) -> some View {
        PanelSection(title: "Connection") {
            StatRow(items: [
                ("Last heard", remote.lastSeen.map { ageText(now.timeIntervalSince($0)) } ?? "—"),
                ("Juno", hubLink.label),
                ("Hub Wi-Fi", remote.hubOnline == false ? "Off" : (remote.health?.wifi.map { Signal(wifiDBm: $0).word } ?? "—")),
            ])
        }
    }

    private func firmware(_ h: HubHealth) -> some View {
        PanelSection(title: "Firmware") {
            StatRow(items: [
                ("Version", h.fw ?? "—"),
                ("Up", h.up.map(durationText) ?? "—"),
                ("Restarted", h.reset.map { $0.prefix(1).uppercased() + $0.dropFirst() } ?? "—"),
            ])
            if h.confirmed == false {
                Warning(text: "New firmware not confirmed yet")
            }
            if h.restartWasAProblem, let r = h.reset {
                Warning(text: "Last restart: \(r)")
            }
        }
    }

    private func memory(_ h: HubHealth) -> some View {
        PanelSection(title: "Memory") {
            StatRow(items: [
                ("Free", h.heapKB.map { "\($0) KB" } ?? "—"),
                ("Lowest", h.heapLowKB.map { "\($0) KB" } ?? "—"),
                ("Chip", h.chipC.map { "\(Int(($0 * 9 / 5 + 32).rounded()))°F" } ?? "—"),
            ])
            StatRow(items: [
                ("History", h.history.map { durationText(TimeInterval($0 * 60)) } ?? "—"),
            ])
            if let low = h.heapLowKB, low < 40 {
                Warning(text: "Memory running low")
            }
        }
    }

    private func signals(_ h: HubHealth) -> some View {
        let order: [(String, String)] = [("battery", "Battery"), ("solar", "Solar"), ("heater", "Heater"),
                                         ("propane", "Propane"), ("fridge", "Fridge")]
        return PanelSection(title: "Signal Strength") {
            VStack(spacing: 10) {
                ForEach(order, id: \.0) { key, label in
                    SignalLine(label: label, signal: h.rssi?[key].map { Signal(bluetoothDBm: $0) })
                }
            }
        }
    }
}

/// Radio signal in words: "Strong" … "Weak", with bars. dBm on its own means nothing to most people.
struct Signal {
    let bars: Int  // 1–4

    /// Bluetooth from a device to the hub. BLE stays usable down to about −90 dBm.
    init(bluetoothDBm d: Int) { bars = d >= -65 ? 4 : d >= -75 ? 3 : d >= -85 ? 2 : 1 }
    /// Wi-Fi from the Starlink router to the hub.
    init(wifiDBm d: Int) { bars = d >= -60 ? 4 : d >= -70 ? 3 : d >= -80 ? 2 : 1 }

    var word: String { ["Weak", "Fair", "Good", "Strong"][bars - 1] }
    var color: Color { bars >= 3 ? Theme.forest : bars == 2 ? Theme.mustard : Theme.rust }
}

private struct SignalLine: View {
    let label: String
    let signal: Signal?

    var body: some View {
        HStack {
            Text(label).font(.subheadline.weight(.medium))
            Spacer()
            if let signal {
                Image(systemName: "cellularbars", variableValue: Double(signal.bars) / 4)
                    .foregroundStyle(signal.color)
                    .accessibilityLabel(signal.word)
            } else {
                Text("Not heard").font(.subheadline).foregroundStyle(Theme.muted)
            }
        }
    }
}

// MARK: - Notifications

/// The Hub sheet's Notifications section (approved mockup): one row per device, its status, and a page of
/// its switches. Built from the hub's catalogue, so a notification added on the hub appears here.
private struct NotificationsSection: View {
    let remote: RemoteVan

    var body: some View {
        PanelSection(title: "Notifications") {
            if remote.problemKinds.isEmpty {
                Text("The hub hasn't sent its notifications yet.").font(.subheadline).foregroundStyle(Theme.muted)
            } else {
                VStack(spacing: 0) {
                    ForEach(Array(groups(remote.problemKinds).enumerated()), id: \.element.id) { i, g in
                        NavigationLink {
                            NotificationGroupView(remote: remote, group: g)
                        } label: {
                            HStack(spacing: 12) {
                                Circle().fill(Theme.device(g.id)).frame(width: 10, height: 10)
                                Text(g.title).font(.body.weight(.semibold))
                                Spacer()
                                Text(status(g)).font(.subheadline.weight(.semibold)).foregroundStyle(Theme.muted)
                                Image(systemName: "chevron.right").font(.caption.weight(.bold)).foregroundStyle(Theme.muted)
                            }
                            .frame(minHeight: 50)
                            .contentShape(Rectangle())
                        }
                        .buttonStyle(.plain)
                        .overlay(alignment: .top) { if i > 0 { Rectangle().fill(Theme.cardEdge).frame(height: 1) } }
                    }
                }
            }
            Button { remote.sendTestNotification() } label: {
                Text("Send test notification").font(.body.weight(.semibold)).frame(maxWidth: .infinity, minHeight: 44)
            }
            .buttonStyle(.plain)
            .background(Theme.cardEdge, in: RoundedRectangle(cornerRadius: 12, style: .continuous))
        }
    }

    private func status(_ g: NotificationGroup) -> String {
        let on = g.kinds.filter { !remote.notifyOff.contains($0.key) }.count
        return on == g.kinds.count ? "All on" : "\(on) of \(g.kinds.count)"
    }
}

/// A device's notifications in the hub's catalogue, in its order.
struct NotificationGroup: Identifiable {
    let id: String
    let title: String
    let kinds: [ProblemKind]
}

func groups(_ kinds: [ProblemKind]) -> [NotificationGroup] {
    var out: [NotificationGroup] = []
    for k in kinds {
        let id = k.group ?? k.key
        if let i = out.firstIndex(where: { $0.id == id }) {
            out[i] = NotificationGroup(id: id, title: out[i].title, kinds: out[i].kinds + [k])
        } else {
            out.append(NotificationGroup(id: id, title: k.groupTitle ?? k.title, kinds: [k]))
        }
    }
    return out
}

/// One device's switches (approved mockup): a name and a switch per notification.
private struct NotificationGroupView: View {
    let remote: RemoteVan
    let group: NotificationGroup

    var body: some View {
        ScrollView {
            VStack(spacing: 0) {
                ForEach(Array(group.kinds.enumerated()), id: \.element.id) { i, k in
                    Toggle(k.name ?? k.title, isOn: Binding(
                        get: { !remote.notifyOff.contains(k.key) },
                        set: { remote.setNotify(k.key, on: $0) }))
                        .font(.body.weight(.semibold))
                        .tint(Theme.forest)
                        .frame(minHeight: 52)
                        .overlay(alignment: .top) { if i > 0 { Rectangle().fill(Theme.cardEdge).frame(height: 1) } }
                }
            }
            .padding(.horizontal, 14)
            .background(RoundedRectangle(cornerRadius: 16, style: .continuous).fill(Theme.card))
            .overlay(RoundedRectangle(cornerRadius: 16, style: .continuous).strokeBorder(Theme.cardEdge, lineWidth: 1))
            .padding(20)
        }
        .background(Theme.background.ignoresSafeArea())
        .foregroundStyle(Theme.ink)
        .navigationTitle("\(group.title) notifications")
        .navigationBarTitleDisplayMode(.large)
    }
}
