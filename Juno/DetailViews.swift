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

struct SectionTitle: View {
    let title: String
    var trailing: String? = nil

    var body: some View {
        HStack {
            Text(title).font(.caption.weight(.semibold))
            Spacer()
            if let trailing { Text(trailing).font(.caption.monospacedDigit().weight(.semibold)) }
        }
        .foregroundStyle(Theme.muted)
    }
}

struct PanelSection<Content: View>: View {
    /// nil: what's in it has titles of its own.
    var title: String? = nil
    var trailing: String? = nil
    @ViewBuilder let content: () -> Content

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            if let title { SectionTitle(title: title, trailing: trailing) }
            content()
        }
        .padding(14)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(RoundedRectangle(cornerRadius: Theme.Phone.sectionRadius, style: .continuous).fill(Theme.card))
        .overlay(
            RoundedRectangle(cornerRadius: Theme.Phone.sectionRadius, style: .continuous).strokeBorder(
                Theme.cardEdge, lineWidth: 1))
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
                    Text(
                        age.map { "Last reading \(ageText($0)) · " + (connecting ? "reconnecting" : "not in range") }
                            ?? (connecting ? "Connecting for the first time…" : "Not in range"))
                }
                .font(.footnote.weight(.medium))
                .foregroundStyle(Theme.muted)
                .frame(maxWidth: .infinity, alignment: .leading)
                .padding(.top, 8)
            }
        }
    }
}

extension View {
    /// `full`: open at full height (sheets with more than fits in half the screen).
    func panelStyle(full: Bool = false) -> some View {
        self
            .padding(Theme.Phone.sheetMargin)
            .foregroundStyle(Theme.ink)
            .background(Theme.background.ignoresSafeArea())
            .presentationDetents(full ? [.large] : [.medium, .large])
            .presentationDragIndicator(.visible)
    }
}

/// A reading's sheet: its name, how old it is, its number, then its sections, faded together when old.
private struct ReadingSheet<Content: View>: View {
    let title: String
    let icon: String
    let tint: Color
    var subtitle: String? = nil
    let value: String?
    var valueColor = Theme.ink
    var unit = ""
    var beside: String? = nil
    let updated: Date?
    let staleAfter: TimeInterval
    var full = false
    @ViewBuilder let content: (Freshness) -> Content

    var body: some View {
        ScrollView {
            TimelineView(.periodic(from: .now, by: 1)) { ctx in
                let fresh = Freshness(updated: updated, staleAfter: staleAfter, now: ctx.date)
                VStack(spacing: 14) {
                    VStack(spacing: 0) {
                        SheetTitle(title: title, icon: icon, tint: tint, subtitle: subtitle)
                        StaleNote(updated: updated, connecting: true, staleAfter: staleAfter)
                    }
                    VStack(spacing: 14) {
                        HStack(alignment: .firstTextBaseline) {
                            HStack(alignment: .firstTextBaseline, spacing: 0) {
                                Text(value ?? "—").text(.sheetValue, .black).foregroundStyle(
                                    value == nil ? Theme.muted : valueColor)
                                if value != nil { Text(unit).text(.sheetUnit, .heavy).foregroundStyle(Theme.muted) }
                            }
                            Spacer()
                            if let beside { Text(beside).text(.lead).foregroundStyle(Theme.muted) }
                        }
                        .oneLine()
                        content(fresh)
                    }
                    .opacity(fresh.fade)
                }
            }
        }
        .scrollBounceBehavior(.basedOnSize)
        .graphTouches()
        .panelStyle(full: full)
    }
}

struct SheetTitle: View {
    let title: String
    let icon: String
    let tint: Color
    var subtitle: String? = nil
    var trailing: String? = nil
    var working = false

    var body: some View {
        HStack(spacing: 8) {
            HStack(spacing: 7) {
                Image(systemName: icon); Text(title)
            }.text(.sheetTitle, .heavy).foregroundStyle(tint)
            if let subtitle { Text("· \(subtitle)").text(.title).foregroundStyle(Theme.muted) }
            if working { ProgressView().controlSize(.small).tint(tint) }
            Spacer()
            if let trailing { Text(trailing).text(.title).foregroundStyle(Theme.muted) }
        }
    }
}

// MARK: - Inside

/// The inside temperature (the heater's sensor) and the air (the hub's own sensor), now and over 24 hours.
struct InsideDetailView: View {
    let van: Van
    let day: HubDay?

    var body: some View {
        ReadingSheet(
            title: "Inside", icon: Theme.Icon.inside, tint: Theme.muted,
            value: van.heaterSensors?.roomTemp.map { "\($0)°" },
            updated: van.heaterUpdated, staleAfter: van.staleAfter(.heater), full: true
        ) { fresh in
            if day?.inside?.drawable == true {
                PanelSection {
                    DayGraph(
                        title: "Temperature, \(day?.name(now: fresh.now) ?? "today")", trailing: lowHigh(day?.inside),
                        series: day?.inside, color: Theme.apricot, minSpan: 6, fresh: fresh
                    ) { String(format: "%.0f°", $0) }
                }
            }
            // One card for the air: what it is now, then its CO2 over the day.
            let air = Freshness(updated: van.airUpdated, staleAfter: van.staleAfter(.air), now: fresh.now)
            let old = van.air != nil && air.old
            if van.air != nil || day?.air?.drawable == true {
                PanelSection(title: old ? "Air" : nil, trailing: old ? ageText(air.age) : nil) {
                    if let a = van.air {
                        StatRow(items: [
                            ("Air", a.word ?? "—"), ("CO2", "\(a.co2) ppm"),
                            ("Humidity", a.rh.map { String(format: "%.0f%%", $0) } ?? "—"),
                        ])
                    }
                    if day?.air?.drawable == true {
                        DayGraph(
                            title: "CO2, \(day?.name(now: fresh.now) ?? "today")",
                            trailing: lowHigh(day?.air, unit: ""),
                            series: day?.air, color: Theme.muted, minSpan: 300, fresh: fresh
                        ) { String(format: "%.0f ppm", $0) }
                    }
                }
                .opacity(old && !fresh.old ? air.fade : 1)
            }
        }
    }
}

// MARK: - Battery

struct BatteryDetailView: View {
    let van: Van
    let day: HubDay?

    /// Apple asks for this link, and the words with it, wherever something worked out from its weather is shown.
    private static let weatherSource = URL(string: "https://weatherkit.apple.com/legal-attribution.html")!

    /// Under when it runs out: only what there is to say.
    private var more: [(String, String)] {
        [
            van.batteryFullIn.map { ("Full in", onForText($0)) },
            van.batteryRunsOut?.forecastAge.map { ("Forecast", "\(shortAge($0)) old") },
        ].compactMap { $0 }
    }

    var body: some View {
        let r = van.battery
        ReadingSheet(
            title: "Battery", icon: Theme.Icon.battery, tint: Theme.forest, value: r.map { "\($0.socPercent)" },
            valueColor: Theme.level(van.batteryLevel, good: Theme.ink), unit: "%",
            beside: r.map { String(format: "%.0f / %d Ah", $0.remainingAh, $0.capacityAh) },
            updated: van.batteryUpdated, staleAfter: van.staleAfter(.battery), full: true
        ) { fresh in
            if let w = van.batteryWarning { Warning(text: w) }
            if let r {
                PanelSection {
                    DayGraph(
                        title: "Charge, \(day?.name(now: fresh.now) ?? "today")",
                        trailing: lowHigh(day?.battery, unit: "%"),
                        series: day?.battery, color: Theme.forest, minSpan: 10, fresh: fresh
                    ) { String(format: "%.0f%%", $0) }
                    StatGrid(items: [("Voltage", String(format: "%.2f V", r.volts)), ("Current", signedAmps(r.amps))])
                }
                PanelSection(title: "Runs out", trailing: "at \(van.batteryRunsOut?.to ?? 10)%") {
                    RunsOutText(runsOut: van.batteryRunsOut, color: Theme.ink, signWidth: 62)
                        .text(.value, .heavy).oneLine().frame(height: 44)
                    if !more.isEmpty { StatRow(items: more) }
                    Link(destination: Self.weatherSource) {
                        Text("Source: \u{F8FF} Weather, modified").text(.label).foregroundStyle(Theme.muted)
                    }
                }
                if !r.cellMillivolts.isEmpty {
                    PanelSection(title: "Cells") {
                        StatGrid(
                            items: r.cellMillivolts.enumerated().map {
                                ("Cell \($0 + 1)", String(format: "%.3f V", Double($1) / 1000))
                            })
                    }
                }
                PanelSection(title: "Health") {
                    StatRow(items: [
                        ("Health", "\(r.healthPercent)%"), ("Cycles", "\(r.cycles)"),
                        ("Cell temp", "\(fahrenheit(r.cellTempC))°F"),
                    ])
                }
            }
        }
    }
}

// MARK: - Solar

struct SolarDetailView: View {
    let van: Van
    let day: HubDay?

    var body: some View {
        let r = van.solar
        ReadingSheet(
            title: "Solar", icon: Theme.Icon.solar, tint: Theme.mustard, subtitle: r?.chargeStateName,
            value: r?.pvWatts.map(String.init), unit: " W",
            beside: r?.yieldTodayWh.map { "\(wattHours($0)) \(day?.name() ?? "today")" },
            updated: van.solarUpdated, staleAfter: van.staleAfter(.solar)
        ) { fresh in
            if let w = van.solarWarning { Warning(text: w) }
            if day?.solar?.drawable == true {
                PanelSection {
                    DayGraph(
                        title: "Power, \(day?.name(now: fresh.now) ?? "today")",
                        trailing: day?.solar?.hi.map { "high \(Int($0.rounded())) W" },
                        series: day?.solar, color: Theme.mustard, minSpan: 50, fromZero: true, fresh: fresh
                    ) { String(format: "%.0f W", $0) }
                }
            }
            if let r {
                PanelSection(title: (day?.name(now: fresh.now) ?? "today").localizedCapitalized) {
                    StatRow(items: [
                        ("Collected", r.yieldTodayWh.map(wattHours) ?? "—"),
                        ("Output", r.batteryAmps.map { String(format: "%.1f A", $0) } ?? "—"),
                        ("Voltage", r.batteryVolts.map { String(format: "%.2f V", $0) } ?? "—"),
                    ])
                }
            }
        }
    }
}

// MARK: - Fridge

struct FridgeDetailView: View {
    let van: Van
    let day: HubDay?

    var body: some View {
        let r = van.fridge
        ReadingSheet(
            title: "Fridge", icon: Theme.Icon.fridge, tint: Theme.glacier, subtitle: van.fridgeWord,
            value: r?.temperatureF.map { String(format: "%.0f°", $0) }, updated: van.fridgeUpdated,
            staleAfter: van.staleAfter(.fridge),
            full: true
        ) { fresh in
            PanelSection {
                DayGraph(
                    title: (day?.name(now: fresh.now) ?? "today").localizedCapitalized,
                    series: day?.fridge, color: Theme.glacier, minSpan: 4, height: 96, fresh: fresh
                ) { String(format: "%.0f°", $0) }
                HStack(spacing: 10) {
                    extreme("Low", van.fridgeToday?.low)
                    extreme("High", van.fridgeToday?.high)
                }
            }
            if let r {
                PanelSection(title: "Sensor") {
                    StatRow(items: [
                        ("Humidity", r.humidityPercent.map { String(format: "%.0f%%", $0) } ?? "—"),
                        ("Battery", r.batteryPercent.map { "\($0)%" } ?? "—"),
                    ])
                }
            }
        }
    }

    private func extreme(_ title: String, _ x: Van.Extreme?) -> some View {
        VStack(alignment: .leading, spacing: 3) {
            Text(title).text(.label).foregroundStyle(Theme.muted)
            Text(x.map { String(format: "%.0f°F", $0.tempF) } ?? "—").text(.extreme, .heavy)
            Text(x.map { $0.date.formatted(date: .omitted, time: .shortened) } ?? " ").text(.label).foregroundStyle(
                Theme.muted)
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .accessibilityElement(children: .combine)
    }
}

// MARK: - Propane

struct PropaneDetailView: View {
    let van: Van

    var body: some View {
        let r = van.propane
        ReadingSheet(
            title: "Propane", icon: Theme.Icon.propane, tint: Theme.teak,
            value: van.propaneFraction.map { String(format: "%.0f", $0 * 100) },
            unit: "%", beside: van.propanePounds.map { String(format: "%.1f lb", $0) },
            updated: van.propaneUpdated, staleAfter: van.staleAfter(.propane), full: true
        ) { _ in
            if let r {
                PanelSection(title: "Sensor") {
                    StatGrid(items: [
                        ("Tank temp", "\(r.temperatureF)°F"),
                        ("Sensor battery", String(format: "%.2f V", r.batteryVolts)),
                    ])
                }
                PanelSection(title: "Confidence") {
                    Text(r.quality.stars).text(.sheetUnit).foregroundStyle(Theme.teak)
                        .accessibilityLabel("\(r.quality.rawValue) of 3 stars")
                }
                PanelSection(title: "Level") { bubble(r) }
            }
        }
    }

    /// The accelerometer reads up to about ±0.125 G before it saturates: the dial's edge.
    private static let tiltRange = 0.125

    /// How the sensor sits, to help seat it: centred is flat.
    private func bubble(_ r: Mopeka.Reading) -> some View {
        let radius: CGFloat = 48
        let at = { (g: Double) in max(-1, min(1, g / Self.tiltRange)) * (radius - 9) }
        return ZStack {
            Circle().fill(Theme.track)
            Circle().strokeBorder(Theme.muted.opacity(0.4), lineWidth: 1).frame(
                width: radius * 0.6, height: radius * 0.6)
            Rectangle().fill(Theme.muted.opacity(0.25)).frame(width: 1)
            Rectangle().fill(Theme.muted.opacity(0.25)).frame(height: 1)
            Circle().fill(Theme.teak).frame(width: 18, height: 18)
                .offset(x: at(r.tiltX), y: -at(r.tiltY))
                .animation(.snappy, value: r.tiltX)
                .animation(.snappy, value: r.tiltY)
        }
        .frame(width: radius * 2, height: radius * 2)
        .accessibilityElement()
        .accessibilityLabel("Sensor level")
    }
}

// MARK: - Space Beam

struct SpaceBeamDetailView: View {
    let spaceBeam: SpaceBeam
    let days: HubDay.Usage?

    var body: some View {
        let s = spaceBeam.summary
        ReadingSheet(
            title: "Space Beam", icon: Theme.Icon.starlink, tint: Theme.dusk,
            subtitle: s.map { _ in spaceBeam.state(.now).word },
            value: spaceBeam.latencyMs(.now).map { String(format: "%.0f", $0) }, unit: " ms",
            updated: spaceBeam.updated, staleAfter: spaceBeam.staleAfter, full: true
        ) { fresh in
            if let w = spaceBeam.warning { Warning(text: w) }
            data(spaceBeam.usageFresh(fresh.now), sheetFaded: fresh.old)
            if let s {
                PanelSection(title: "Connection") {
                    StatGrid(items: [
                        ("On for", s.dishUptimeS > 0 ? onForText(s.dishUptimeS) : "—"),
                        ("Up", s.upFraction.map { String(format: "%.1f%%", $0 * 100) } ?? "—"),
                        (
                            "Obstructed",
                            s.obstructedFraction.map { String(format: "%.1f%%", $0 * 100) }
                                ?? (s.state == .offline ? "—" : "Learning…")
                        ),
                        ("Using", s.downlinkBps.map(bitRate) ?? "—"),
                    ])
                }
                power(s)
                dropouts(s)
            }
        }
    }

    /// The month's data and each day of it. The usage has an age of its own: Starlink counts it, not the dish.
    private func data(_ fresh: Freshness, sheetFaded: Bool) -> some View {
        let u = spaceBeam.usage
        return PanelSection(title: "Data", trailing: fresh.old ? "\(shortAge(fresh.age)) ago" : nil) {
            if u?.ended == true { Warning(text: "Sign-in expired") }
            VStack(alignment: .leading, spacing: 10) {
                HStack(alignment: .firstTextBaseline, spacing: 6) {
                    Text(u?.gb.map { String(format: "%.1f", $0) } ?? "—").text(.value, .heavy)
                    if u?.gb != nil {
                        Text(u?.limitGB.map { String(format: "/ %.0f GB", $0) } ?? "GB")
                            .text(.sheetTitle).foregroundStyle(Theme.muted)
                    }
                }
                .accessibilityElement(children: .combine)
                Meter(fraction: (u?.pct ?? 0) / 100, color: Theme.dusk)
                if let days, let from = u?.from, let to = u?.to {
                    HStack {
                        Text("Each day")
                        Spacer()
                        Text(String(format: "high %.1f GB", days.hi))
                    }
                    .text(.label).foregroundStyle(Theme.muted)
                    .givesWay(to: DayBars.graph)
                    DayBars(usage: days, color: Theme.dusk)
                    HStack {
                        Text(from)
                        Spacer()
                        Text("Resets \(to)")
                    }
                    .text(.label).foregroundStyle(Theme.muted)
                }
            }
            .opacity(sheetFaded || !fresh.old ? 1 : 0.6)
        }
    }

    private func bitRate(_ bps: Double) -> String {
        bps >= 1_000_000 ? String(format: "↓ %.1f Mbps", bps / 1_000_000) : String(format: "↓ %.0f kbps", bps / 1000)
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
                Text(s.powerNowW.map { String(format: "%.0f", $0) } ?? "—").text(.value, .heavy)
                Text("W now").text(.sheetTitle).foregroundStyle(Theme.muted)
            }
            StatRow(items: [
                ("15-min avg", watts(s.powerAvgW)), ("Low", watts(s.powerMinW)), ("High", watts(s.powerMaxW)),
            ])
        }
    }

    private func dropouts(_ s: Starlink.Summary) -> some View {
        PanelSection(title: "Dropouts", trailing: s.dishUptimeS > 0 ? "since \(since(s.dishUptimeS))" : nil) {
            if s.dropouts.isEmpty, s.state != .offline { Text("None").text(.title) }
            ForEach(s.dropouts, id: \.cause) { d in
                HStack {
                    Text(d.cause).text(.title)
                    Spacer()
                    Text(
                        "\(d.count) \(d.count == 1 ? "time" : "times"), \(d.seconds < 60 ? String(format: "%.0f s", d.seconds) : durationText(d.seconds)) total"
                    )
                    .text(.title, .medium).foregroundStyle(Theme.muted)
                }
            }
        }
    }
}

#Preview("Battery") {
    Color.clear.sheet(isPresented: .constant(true)) {
        BatteryDetailView(van: Van(demo: true), day: RemoteVan(demo: true).day)
    }
}

#Preview("Inside") {
    Color.clear.sheet(isPresented: .constant(true)) {
        InsideDetailView(van: Van(demo: true), day: RemoteVan(demo: true).day)
    }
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
                (
                    "Hub Wi-Fi",
                    remote.hubOnline == false ? "Off" : (remote.health?.wifi.map { Signal(wifiDBm: $0).word } ?? "—")
                ),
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
                ("History", h.history.map { durationText(TimeInterval($0 * 60)) } ?? "—")
            ])
            if let low = h.heapLowKB, low < 40 {
                Warning(text: "Memory running low")
            }
        }
    }

    private func signals(_ h: HubHealth) -> some View {
        let order: [(String, String)] = [
            ("battery", "Battery"), ("solar", "Solar"), ("heater", "Heater"),
            ("propane", "Propane"), ("fridge", "Fridge"),
        ]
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
                                Image(systemName: "chevron.right").font(.caption.weight(.bold)).foregroundStyle(
                                    Theme.muted)
                            }
                            .frame(minHeight: 50)
                            .contentShape(Rectangle())
                        }
                        .buttonStyle(.plain)
                        .overlay(alignment: .top) { if i > 0 { Rectangle().fill(Theme.cardEdge).frame(height: 1) } }
                    }
                }
            }
            Button {
                remote.sendTestNotification()
            } label: {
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
                    Toggle(
                        k.name ?? k.title,
                        isOn: Binding(
                            get: { !remote.notifyOff.contains(k.key) },
                            set: { remote.setNotify(k.key, on: $0) })
                    )
                    .font(.body.weight(.semibold))
                    .tint(Theme.forest)
                    .frame(minHeight: 52)
                    .overlay(alignment: .top) { if i > 0 { Rectangle().fill(Theme.cardEdge).frame(height: 1) } }
                }
            }
            .padding(.horizontal, 14)
            .background(RoundedRectangle(cornerRadius: Theme.Phone.sectionRadius, style: .continuous).fill(Theme.card))
            .overlay(
                RoundedRectangle(cornerRadius: Theme.Phone.sectionRadius, style: .continuous).strokeBorder(
                    Theme.cardEdge, lineWidth: 1)
            )
            .padding(20)
        }
        .background(Theme.background.ignoresSafeArea())
        .foregroundStyle(Theme.ink)
        .navigationTitle("\(group.title) notifications")
        .navigationBarTitleDisplayMode(.large)
    }
}
