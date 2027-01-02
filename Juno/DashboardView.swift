#if canImport(JunoKit)
import JunoKit
#endif
import SwiftUI

/// The home screen (approved mockups: "Phone"): the inside temperature first, then whether the heater and fan
/// are on, then everything else, without scrolling. It shows what the hub sends and works nothing out.
struct DashboardView: View {
    let van: Van
    let spaceBeam: SpaceBeam
    let remote: RemoteVan
    let hubLink: HubLink
    let vanLink: VanLink
    @State private var panel: Panel?

    enum Panel: String, Identifiable {
        case inside, heater, fan, battery, solar, fridge, propane, spaceBeam, hub; var id: String { rawValue }
    }

    var body: some View {
        TimelineView(.periodic(from: .now, by: 1)) { context in
            // The 24-hour graph where there's room for it. It scrolls only when it has to: a small phone, or large text.
            ViewThatFits(in: .vertical) {
                home(context.date, graph: true)
                home(context.date, graph: false)
                ScrollView { home(context.date, graph: false) }.scrollBounceBehavior(.basedOnSize)
            }
        }
        .dynamicTypeSize(...DynamicTypeSize.accessibility1)
        .background(Theme.background.ignoresSafeArea())
        .foregroundStyle(Theme.ink)
        .tint(Theme.forest)
        .vanHaptics(vanLink)
        // A tapped notification opens its device (the hub's tap target; unknown ones just open Juno).
        .onChange(of: Notifications.shared.opening, initial: true) { _, tap in
            guard let tap else { return }
            Notifications.shared.opening = nil
            let panels: [String: Panel] = [
                "battery": .battery, "solar": .solar, "heater": .heater, "fan": .fan, "fridge": .fridge,
                "propane": .propane, "starlink": .spaceBeam, "air": .inside, "hub": .hub,
            ]
            if let p = panels[tap] { panel = p }
        }
        .sheet(item: $panel) { p in
            switch p {
            case .inside: InsideDetailView(van: van, day: remote.day)
            case .heater: HeaterControlView(van: van)
            case .fan: FanControlView(van: van, day: remote.day?.fan)
            case .battery: BatteryDetailView(van: van, day: remote.day)
            case .solar: SolarDetailView(van: van, day: remote.day)
            case .fridge: FridgeDetailView(van: van, day: remote.day)
            case .propane: PropaneDetailView(van: van)
            case .spaceBeam: SpaceBeamDetailView(spaceBeam: spaceBeam, days: remote.day?.usage)
            case .hub:
                // A stack, for the notification pages; the sheet keeps its own header.
                NavigationStack {
                    HubDetailView(remote: remote, van: van, hubLink: hubLink).toolbar(.hidden, for: .navigationBar)
                }
                .tint(Theme.forest)
            }
        }
        #if DEBUG
        .onAppear {
            let args = ProcessInfo.processInfo.arguments
            // `-open heater`: start on a sheet (simulator screenshots).
            if let i = args.firstIndex(of: "-open"), i + 1 < args.count { panel = Panel(rawValue: args[i + 1]) }
            if args.contains("-demoTurnOn") {
                DispatchQueue.main.asyncAfter(deadline: .now() + 1.5) { van.heater(.turnOn(thermostat: false)) }
            }
        }
        #endif
    }

    private func home(_ now: Date, graph: Bool) -> some View {
        let fresh = { (d: Date?, device: Van.Device) in
            Freshness(updated: d, staleAfter: van.staleAfter(device), now: now)
        }
        return VStack(spacing: Theme.Size.cardGap) {
            HStack {
                Text("Juno").text(.brand, .black)
                Spacer()
                Button {
                    panel = .hub
                } label: {
                    HubPill(remote: remote, now: now)
                }.buttonStyle(.plain)
            }
            .padding(.horizontal, 4)

            card(.inside, enabled: van.heaterSensors != nil || van.air != nil) {
                InsideView(
                    temp: van.heaterSensors?.roomTemp, fresh: fresh(van.heaterUpdated, .heater),
                    day: remote.day,
                    air: van.air, airLevel: van.airLevel, airFresh: fresh(van.airUpdated, .air), graph: graph)
            }

            VanButtons(link: vanLink, now: now)

            HStack(spacing: Theme.Size.cardGap) {
                card(.heater, enabled: van.heaterStatus != nil) {
                    StateTile(
                        name: "Heater", icon: Theme.Icon.heater, state: van.heaterState, own: Theme.apricot,
                        onOwn: Theme.Phone.onHeater,
                        fresh: fresh(van.heaterUpdated, .heater))
                }
                card(.fan, enabled: van.fan != nil) {
                    StateTile(
                        name: "Fan", icon: Theme.Icon.fan, state: van.fanState, own: Theme.teal,
                        onOwn: Theme.Phone.onFan,
                        fresh: fresh(van.fanUpdated, .fan))
                }
            }
            .fixedSize(horizontal: false, vertical: true)

            Shares(shares: [3, 2], gap: Theme.Size.cardGap) {
                card(.battery, enabled: van.battery != nil) { battery(fresh(van.batteryUpdated, .battery)) }
                card(.solar, enabled: van.solar != nil) { solar(fresh(van.solarUpdated, .solar)) }
            }
            .fixedSize(horizontal: false, vertical: true)

            HStack(spacing: Theme.Size.cardGap) {
                card(.fridge, enabled: van.fridge != nil) {
                    let state = van.fridgeState
                    SmallCard(
                        name: "Fridge", icon: Theme.Icon.fridge, tint: Theme.glacier,
                        fresh: fresh(van.fridgeUpdated, .fridge),
                        value: van.fridge?.temperatureF.map { String(format: "%.0f°", $0) },
                        valueColor: state == nil || state == "cold" ? Theme.ink : Theme.fridge(state: state!),
                        detail: van.fridgeWord,
                        backdrop: van.fridge.map { _ in
                            .init(
                                kind: .day(remote.day?.fridge, minSpan: 4, height: 40), color: Theme.fridgeFill)
                        })
                }
                card(.propane, enabled: van.propane != nil) {
                    SmallCard(
                        name: "Propane", icon: Theme.Icon.propane, tint: Theme.teak,
                        fresh: fresh(van.propaneUpdated, .propane),
                        value: van.propaneFraction.map { String(format: "%.0f%%", $0 * 100) },
                        valueColor: Theme.level(van.propaneLevel, good: Theme.ink),
                        detail: van.propanePounds.map { String(format: "%.1f lb", $0) },
                        backdrop: van.propaneFraction.map {
                            .init(
                                kind: .up($0), color: Theme.levelFill(van.propaneLevel, good: Theme.propaneFill))
                        })
                }
                card(.spaceBeam, enabled: spaceBeam.summary != nil) {
                    let state = spaceBeam.state(now)
                    let fresh = Freshness(updated: spaceBeam.updated, staleAfter: spaceBeam.staleAfter, now: now)
                    let used = spaceBeam.usage?.gb.map { gb in
                        String(format: "%.0f", gb)
                            + (spaceBeam.usage?.limitGB.map { String(format: " / %.0f GB", $0) } ?? " GB")
                    }
                    SmallCard(
                        name: "Space Beam", icon: Theme.Icon.starlink, tint: Theme.dusk, fresh: fresh,
                        value: spaceBeam.summary.map { _ in state.word },
                        detail: used ?? state.line,
                        warning: state.fault ? state.note : nil,
                        paint: StatePaint(state, old: fresh.old, own: Theme.dusk, onOwn: Theme.Phone.onSpaceBeam))
                }
            }
            .fixedSize(horizontal: false, vertical: true)
        }
        .padding(.horizontal, Theme.Phone.margin)
        .padding(.vertical, 8)
    }

    /// Everything opens its sheet, once it has been heard.
    private func card(_ p: Panel, enabled: Bool = true, @ViewBuilder _ content: () -> some View) -> some View {
        Button {
            panel = p
        } label: {
            content()
        }
        .buttonStyle(PressableCard())
        .disabled(!enabled)
        .accessibilityElement(children: .combine)
        .accessibilityAddTraits(.isButton)
    }

    private func battery(_ fresh: Freshness) -> some View {
        let r = van.battery
        return Card(
            name: "Battery", icon: Theme.Icon.battery, tint: Theme.forest, fresh: fresh,
            fault: van.batteryWarning != nil,
            backdrop: r.map {
                .init(
                    kind: .across(Double($0.socPercent) / 100),
                    color: Theme.levelFill(van.batteryLevel, good: Theme.batteryFill))
            }
        ) {
            CardValue(
                value: r.map { "\($0.socPercent)" }, unit: "%", color: Theme.level(van.batteryLevel, good: Theme.ink),
                size: .control
            ).opacity(fresh.fade)
            Spacer(minLength: 0)
            if let w = van.batteryWarning {
                Text(w).text(.detail).foregroundStyle(Theme.rust).oneLine()
            } else {
                HStack {
                    Text(r.map { signedAmps($0.amps) } ?? " ").text(.detail)
                    Spacer(minLength: 4)
                    if r != nil {
                        RunsOutText(runsOut: van.batteryRunsOut, color: Theme.muted, signWidth: 31).text(.line, .heavy)
                    }
                }
                .foregroundStyle(Theme.muted).oneLine().opacity(fresh.fade)
            }
        }
    }

    private func solar(_ fresh: Freshness) -> some View {
        let r = van.solar
        return Card(
            name: "Solar", icon: Theme.Icon.solar, tint: Theme.mustard, fresh: fresh, fault: van.solarWarning != nil,
            backdrop: r.map { _ in
                .init(kind: .sun(remote.day?.solar?.today, height: 54), color: Theme.solarFill)
            }
        ) {
            CardValue(value: r.map { $0.pvWatts.map(String.init) ?? "—" }, unit: " W", size: .state)
                .opacity(fresh.fade)
            if let w = van.solarWarning {
                Text(w).text(.detail).foregroundStyle(Theme.rust).lineLimit(3).minimumScaleFactor(0.8)
                Spacer(minLength: 0)
            } else {
                Text(r?.chargeStateName ?? " ").text(.title, .heavy).oneLine().opacity(fresh.fade)
                Spacer(minLength: 0)
                let day = remote.day?.name(now: fresh.now) ?? "today"
                Text(r?.yieldTodayWh.map { "\(wattHours($0)) \(day)" } ?? " ").text(.detail)
                    .foregroundStyle(Theme.muted)
                    .oneLine().opacity(fresh.fade)
            }
        }
    }
}

// MARK: - Hub pill

/// Green when the hub is online, yellow while its new firmware is unproven, grey with its age when offline (normal while
/// Starlink is off).
private struct HubPill: View {
    let remote: RemoteVan
    let now: Date

    var body: some View {
        let online = remote.hubOnline == true
        HStack(spacing: 6) {
            Circle().fill(!online ? Theme.muted : remote.health?.confirmed == false ? Theme.mustard : Theme.forest)
                .frame(width: 7, height: 7)
            Text(
                remote.hubOnline != false
                    ? "Hub"
                    : remote.lastSeen.map { "Offline, \(shortAge(now.timeIntervalSince($0))) ago" } ?? "Offline")
        }
        .text(.age)
        .padding(.horizontal, 12).padding(.vertical, 6)
        .background(Theme.card, in: Capsule())
        .overlay(Capsule().strokeBorder(Theme.cardEdge, lineWidth: 1))
        .contentShape(Capsule())
        .accessibilityLabel(online ? "Hub, online" : remote.hubOnline == nil ? "Hub" : "Hub, offline")
    }
}

// MARK: - Inside

/// The inside temperature (the heater's sensor), the air beside it, and its last 24 hours as a horizon under both.
private struct InsideView: View {
    let temp: Int?
    let fresh: Freshness
    let day: HubDay?
    let air: VanSnapshot.Air?
    let airLevel: HubLevel?
    let airFresh: Freshness
    let graph: Bool

    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            HStack(alignment: .bottom, spacing: 12) {
                Text(temp.map { "\($0)°" } ?? "—")
                    .text(.display, .black).tracking(-5).lineLimit(1).fixedSize()
                    .padding(.vertical, -20)  // the line's own space above and below the digits
                    .foregroundStyle(temp == nil ? Theme.muted : Theme.ink)
                    .opacity(fresh.fade)
                    .accessibilityLabel("Inside, \(temp.map { "\($0)°" } ?? "not heard")")
                Spacer(minLength: 0)
                VStack(alignment: .trailing, spacing: 3) {
                    Text("Air \(air.map { $0.word?.lowercased() ?? "" } ?? "—")").text(.stateLine, .heavy)
                        .foregroundStyle(Theme.level(airLevel, good: air == nil ? Theme.muted : Theme.ink))
                    Group {
                        if let air {
                            Text(verbatim: "\(air.co2) ppm")
                            if let rh = air.rh { Text(String(format: "%.0f%% humidity", rh)) }
                        }
                        // One dot, the temperature's: the air says its age only when it alone is old.
                        if airFresh.old, !fresh.old { Text("\(shortAge(airFresh.age)) ago") }
                    }
                    .text(.line).foregroundStyle(Theme.muted)
                }
                .oneLine()
                .opacity(airFresh.fade)
            }
            // Whatever height the screen has left.
            VStack(spacing: 6) {
                if graph {
                    Horizon(series: day?.inside, fresh: fresh).frame(minHeight: 28)
                        .padding(.horizontal, -4 - Theme.Phone.margin)
                } else {
                    Spacer(minLength: 0)
                    if fresh.old {
                        AgeDot(fresh: fresh, color: Theme.apricot).frame(maxWidth: .infinity, alignment: .trailing)
                    }
                }
                HStack {
                    Text((day?.name(now: fresh.now) ?? "today").localizedCapitalized)
                    Spacer()
                    Text(lowHigh(day?.inside) ?? "")
                }
                .text(.detail).foregroundStyle(Theme.muted).oneLine()
                .opacity(fresh.known && day?.inside?.drawable == true ? fresh.fade : 0)
            }
        }
        .padding(.horizontal, 4).padding(.top, 12).padding(.bottom, 8)
        .contentShape(Rectangle())
    }
}

/// Inside's last 24 hours, from the screen's edge to now, over a ground that fades away behind what's below it. The dot is
/// the latest reading: outlined, with its age, once that's old.
private struct Horizon: View {
    let series: HubDay.Series?
    let fresh: Freshness

    var body: some View {
        GeometryReader { g in
            let w = g.size.width, h = g.size.height, now = w - 24
            let band = CGRect(x: 0, y: h * 0.1, width: now, height: h * 0.75)
            let line = Skyline(series?.p ?? [], minSpan: 6)
            let end = line?.latest(in: band) ?? CGPoint(x: now, y: h / 2)
            if fresh.known {
                if let line { ground(line, band, end, w, now) }
                ZStack {
                    line?.line(in: band)
                        .stroke(Theme.apricot, style: StrokeStyle(lineWidth: 3, lineCap: .round, lineJoin: .round))
                    Circle().fill(Theme.apricot).frame(width: 12, height: 12).position(end)
                }
                .compositingGroup()  // faded as one, or the line shows through the dot
                .opacity(fresh.fade)
            }
        }
        .accessibilityElement(children: .ignore)
        .accessibilityLabel(fresh.old ? "\(shortAge(fresh.age)) ago" : "")
    }

    private func ground(_ line: Skyline, _ band: CGRect, _ end: CGPoint, _ w: CGFloat, _ now: CGFloat) -> some View {
        let foot = band.minY + 118
        return Path { p in
            p.addPath(line.area(in: band, foot: foot))
            if end.x >= now { p.addRect(CGRect(x: now, y: end.y, width: w - now, height: foot - end.y)) }
        }
        .fill(
            LinearGradient(
                colors: [Theme.horizon, Theme.background], startPoint: UnitPoint(x: 0, y: 0),
                endPoint: UnitPoint(x: 0, y: 1))
        )
        .frame(width: w, height: foot)
        .mask {
            LinearGradient(
                stops: [.init(color: .black, location: now / w), .init(color: .clear, location: 1)],
                startPoint: .leading,
                endPoint: .trailing)
        }
        .opacity(fresh.fade)
    }
}

// MARK: - Cards

/// The heater or the fan: its state first, readable without reading. Solid colour means it's running, nothing else does.
struct StateTile: View {
    let name: String
    let icon: String
    let state: DeviceState
    let own: Color
    let onOwn: Color
    let fresh: Freshness

    var body: some View {
        let paint = StatePaint(state, old: fresh.old, own: own, onOwn: onOwn)
        VStack(alignment: .leading, spacing: 11) {
            CardTitle(name: name, icon: icon, tint: paint.head, fresh: fresh, dot: paint.dot, ink: paint.detail)
            HStack(alignment: .top, spacing: 8) {
                VStack(alignment: .leading, spacing: 2) {
                    Text(state.word).text(.state, .black).foregroundStyle(paint.ink).oneLine()
                    if let line = state.line {
                        Text(line).text(.stateLine, .heavy).foregroundStyle(paint.ink).oneLine()
                    }
                    if let note = state.note {
                        Text(note).text(.title).foregroundStyle(paint.detail).lineLimit(state.line == nil ? 2 : 1)
                            .minimumScaleFactor(0.7)
                    }
                }
                Spacer(minLength: 0)
                if let bar = state.bar { LevelBar(value: bar, of: state.barOf, paint: paint) }
            }
            .opacity(fresh.fade)
            Spacer(minLength: 0)
        }
        .cardFrame(fill: paint.fill, edge: paint.edge, lineWidth: 2)
        .frame(minHeight: Theme.Phone.tileHeight)
    }
}

private struct Card<Content: View>: View {
    let name: String
    let icon: String
    let tint: Color
    let fresh: Freshness
    var fault = false
    var backdrop: Backdrop? = nil
    @ViewBuilder let content: () -> Content

    var body: some View {
        VStack(alignment: .leading, spacing: 9) {
            CardTitle(name: name, icon: icon, tint: tint, fresh: fresh, dot: tint)
            content()
        }
        .cardFrame(
            fill: Theme.card, edge: fault && !fresh.old ? Theme.rust : Theme.cardEdge,
            lineWidth: fault && !fresh.old ? 2 : 1, backdrop: backdrop, fade: fresh.fade)
    }
}

private struct SmallCard: View {
    let name: String
    let icon: String
    let tint: Color
    let fresh: Freshness
    let value: String?
    var valueColor = Theme.ink
    let detail: String?
    var warning: String? = nil
    var backdrop: Backdrop? = nil
    /// Space Beam looks like the heater and fan: solid while it's online.
    var paint: StatePaint? = nil

    var body: some View {
        VStack(alignment: .leading, spacing: 2) {
            HStack {
                Image(systemName: icon).text(.title, .bold).foregroundStyle(paint?.head ?? tint).frame(height: 18)
                Spacer(minLength: 0)
                AgeDot(fresh: fresh, color: paint?.dot ?? tint)
            }
            .padding(.bottom, 6)
            Text(value ?? "—").text(.smallValue, .black).foregroundStyle(
                value == nil ? Theme.muted : paint?.ink ?? valueColor
            )
            .oneLine().opacity(fresh.fade)
            Text(name).text(.detail, .heavy).foregroundStyle(paint?.solid == true ? paint!.ink : Theme.ink).oneLine()
            Text(warning ?? detail ?? " ").text(.age)
                .foregroundStyle(paint?.detail ?? (warning == nil ? Theme.muted : Theme.rust))
                .oneLine()
            Spacer(minLength: 0)
        }
        .cardFrame(
            fill: paint?.fill ?? Theme.card,
            edge: paint?.edge ?? (warning != nil && !fresh.old ? Theme.rust : Theme.cardEdge),
            lineWidth: warning != nil && !fresh.old ? 2 : 1, padding: 12, backdrop: backdrop, fade: fresh.fade)
    }
}

/// Icon and name in the device's colour, and the age dot.
private struct CardTitle: View {
    let name: String
    let icon: String
    let tint: Color
    let fresh: Freshness
    let dot: Color
    var ink = Theme.muted

    var body: some View {
        HStack(spacing: 7) {
            Image(systemName: icon).frame(height: 18)
            Text(name).oneLine()
            Spacer(minLength: 0)
            AgeDot(fresh: fresh, color: dot, ink: ink)
        }
        .text(.title, .heavy)
        .foregroundStyle(tint)
    }
}

private struct CardValue: View {
    let value: String?
    let unit: String
    var color = Theme.ink
    let size: Theme.PhoneText

    var body: some View {
        HStack(alignment: .firstTextBaseline, spacing: 0) {
            Text(value ?? "—").text(size, .black).foregroundStyle(value == nil ? Theme.muted : color)
            if value != nil { Text(unit).text(.lead, .heavy).foregroundStyle(Theme.muted) }
        }
        .oneLine()
        .padding(.vertical, -size.rawValue / 8)  // the line's own space above and below the digits
    }
}

/// Side by side, each with its share of the width, and all as tall as the tallest.
private struct Shares: Layout {
    let shares: [CGFloat]
    let gap: CGFloat

    private func widths(_ width: CGFloat) -> [CGFloat] {
        let room = width - gap * CGFloat(shares.count - 1), all = shares.reduce(0, +)
        return shares.map { room * $0 / all }
    }
    func sizeThatFits(proposal: ProposedViewSize, subviews: Subviews, cache: inout ()) -> CGSize {
        let width = proposal.replacingUnspecifiedDimensions().width
        let heights = zip(subviews, widths(width)).map { $0.sizeThatFits(.init(width: $1, height: nil)).height }
        return CGSize(width: width, height: heights.max() ?? 0)
    }
    func placeSubviews(in bounds: CGRect, proposal: ProposedViewSize, subviews: Subviews, cache: inout ()) {
        var x = bounds.minX
        for (view, width) in zip(subviews, widths(bounds.width)) {
            view.place(at: CGPoint(x: x, y: bounds.minY), proposal: .init(width: width, height: bounds.height))
            x += width + gap
        }
    }
}

private extension View {
    func cardFrame(
        fill: Color, edge: Color, lineWidth: CGFloat, padding: CGFloat = Theme.Size.cardPadding,
        backdrop: Backdrop? = nil, fade: Double = 1
    ) -> some View {
        let shape = RoundedRectangle(cornerRadius: Theme.Size.cardRadius, style: .continuous)
        return
            self
            .padding(.horizontal, padding)
            .padding(.vertical, min(padding, 14))
            .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
            .background { backdrop.opacity(fade).clipShape(shape) }
            .background(fill, in: shape)
            .overlay(shape.strokeBorder(edge, lineWidth: lineWidth))
            .contentShape(shape)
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

#Preview("Day") {
    DashboardView(
        van: Van(demo: true), spaceBeam: SpaceBeam(demo: true), remote: RemoteVan(demo: true), hubLink: HubLink(),
        vanLink: VanLink(from: "phone"))
}

#Preview("Night") {
    DashboardView(
        van: Van(demo: true), spaceBeam: SpaceBeam(demo: true), remote: RemoteVan(demo: true), hubLink: HubLink(),
        vanLink: VanLink(from: "phone")
    )
    .preferredColorScheme(.dark)
}
