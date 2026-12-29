#if canImport(JunoKit)
import JunoKit
#endif
import SwiftUI

/// The fan's sheet (approved mockups: "Phone"): every control in view, those that don't work in this
/// mode dimmed.
struct FanControlView: View {
    let van: Van
    let day: HubDay.Series?
    @State private var askResync = false

    var body: some View {
        ScrollView {
            VStack(spacing: 14) {
                VStack(spacing: 0) {
                    SheetTitle(
                        title: "Fan", icon: Theme.Icon.fan, tint: Theme.teal, trailing: van.fan?.watts,
                        working: van.fanControl.waiting)
                    StaleNote(updated: van.fanUpdated, connecting: true, staleAfter: van.staleAfter(.fan))
                }
                TimelineView(.periodic(from: .now, by: 1)) { ctx in
                    StateBox(
                        state: van.fanState, own: Theme.teal, onOwn: Theme.Phone.onFan,
                        fresh: Freshness(updated: van.fanUpdated, staleAfter: van.staleAfter(.fan), now: ctx.date),
                        inside: van.heaterSensors?.roomTemp,
                        insideFresh: Freshness(
                            updated: van.heaterUpdated, staleAfter: van.staleAfter(.heater), now: ctx.date))
                }
                if let f = van.fan {
                    VStack(spacing: 14) {
                        modes
                        if !f.stopped { control(f) }
                        speed(f)
                        HStack(spacing: 10) {
                            pair(
                                "Air", ("Air out", true), ("Air in", false), f.canAir ? f.airOut : nil, works: f.canAir
                            ) {
                                van.fan(.init(airOut: $0))
                            }
                            pair("Lid", ("Lid open", true), ("Closed", false), f.lidOpen, works: f.canLid) {
                                van.fan(.init(lidOpen: $0))
                            }
                        }
                        timer(f)
                    }
                    .disabled(!van.fanControllable)
                    PanelSection(title: "Speed, last 24 hours", graph: "fan") {
                        TimelineView(.periodic(from: .now, by: 1)) { ctx in
                            let fresh = Freshness(
                                updated: van.fanUpdated, staleAfter: van.staleAfter(.fan), now: ctx.date)
                            VStack(spacing: 10) {
                                Sparkline(
                                    series: day, color: Theme.teal, minSpan: 10, fromZero: true, steps: true,
                                    height: 64,
                                    reads: .init(graph: "fan", end: fresh.graphEnd) { String(format: "Speed %.0f", $0) }
                                )
                                if day?.drawable == true { DayAxis(fresh: fresh) }
                            }
                        }
                    }
                    resync(f)
                }
            }
        }
        .scrollBounceBehavior(.basedOnSize)
        .graphTouches()
        .panelStyle(full: true)
        .tint(Theme.teal)
        .alert("Resync the fan?", isPresented: $askResync) {
            Button("Cancel", role: .cancel) {}
            Button("Resync") { van.fan(.init(resync: true)) }
        } message: {
            Text("The lid will move and the fan may run and beep for up to a minute.")
        }
        #if DEBUG
        .onAppear { if ProcessInfo.processInfo.arguments.contains("-askResync") { askResync = true } }
        #endif
    }

    // MARK: Mode

    private var modes: some View {
        Picker("Mode", selection: Binding(get: { van.fanControl.mode }, set: { if let m = $0 { van.fanMode(m) } })) {
            Text("Off").tag(VanSnapshot.Fan.Mode?.some(.off))
            Text("Vent").tag(VanSnapshot.Fan.Mode?.some(.vent))
            Text("Auto").tag(VanSnapshot.Fan.Mode?.some(.auto))
            Text("Manual").tag(VanSnapshot.Fan.Mode?.some(.manual))
        }
        .pickerStyle(.segmented)
        .sensoryFeedback(.impact, trigger: van.fanControl.mode)
    }

    // MARK: What it's set to: Auto's temperature, Manual's speed

    private func control(_ f: VanSnapshot.Fan) -> some View {
        HStack {
            step("minus", "Lower", size: 64, heroKind(f)) { _ in van.stepFan(up: false) }
            Spacer()
            VStack(spacing: 0) {
                Text(f.hero).text(.control, .heavy)
                    .contentTransition(.numericText())
                    .animation(.snappy, value: f.hero)
                Text(f.heroWord).text(.detail).foregroundStyle(Theme.muted)
            }
            Spacer()
            step("plus", "Raise", size: 64, heroKind(f)) { _ in van.stepFan(up: true) }
        }
    }

    private func heroKind(_ f: VanSnapshot.Fan) -> Hold.Kind { f.mode == .auto ? .degrees : .few }

    private func step(
        _ icon: String, _ label: String, size: CGFloat, _ kind: Hold.Kind, action: @escaping (_ big: Bool) -> Void
    ) -> some View {
        HoldButton(kind, step: action) {
            Image(systemName: icon)
                .font((size > 50 ? Font.title2 : .body).weight(.bold))
                .frame(width: size, height: size)
                .foregroundStyle(Theme.teal)
                .background(Circle().fill(size > 50 ? Theme.card : Theme.background))
                .overlay(Circle().strokeBorder(Theme.cardEdge, lineWidth: 1))
        }
        .accessibilityLabel(label)
    }

    // MARK: Speed

    private func speed(_ f: VanSnapshot.Fan) -> some View {
        PanelSection(title: "Speed", trailing: f.mode == .manual ? nil : "\(f.speed)") {
            GeometryReader { g in
                let fill = f.speed > 0 ? CGFloat(f.speed) / 10 : 0.07
                ZStack(alignment: .leading) {
                    Theme.track
                    Capsule().fill(f.mode == .manual ? Theme.teal : Theme.muted.opacity(0.35))
                        .overlay(alignment: .trailing) {
                            if f.canSpeed {
                                Capsule().fill(Theme.background.opacity(0.45)).frame(width: 5, height: 22).padding(
                                    .trailing, 9)
                            }
                        }
                        .frame(width: g.size.width * fill)
                        .animation(.snappy(duration: 0.15), value: f.speed)
                }
                .clipShape(Capsule())
                .contentShape(Capsule())
                .gesture(
                    DragGesture(minimumDistance: 0)
                        .onChanged { van.dragFan(Int((($0.location.x / g.size.width) * 10).rounded(.up))) }
                        .onEnded { _ in van.releaseFan() }, isEnabled: f.canSpeed)
            }
            .frame(height: 44)
            .sensoryFeedback(.selection, trigger: f.speed)
            .accessibilityElement()
            .accessibilityLabel("Speed")
            .accessibilityValue("\(f.speed)")
            .accessibilityAdjustableAction { d in
                guard f.canSpeed else { return }
                van.dragFan(f.speed + (d == .increment ? 1 : -1))
                van.releaseFan()
            }
        }
    }

    // MARK: Air and lid

    /// Two choices, as the mode picker; `on` nil: neither means anything now.
    private func pair(
        _ name: String, _ a: (String, Bool), _ b: (String, Bool), _ on: Bool?, works: Bool,
        pick: @escaping (Bool) -> Void
    ) -> some View {
        Picker(name, selection: Binding(get: { on }, set: { if let v = $0 { pick(v) } })) {
            Text(a.0).tag(Bool?.some(a.1))
            Text(b.0).tag(Bool?.some(b.1))
        }
        .pickerStyle(.segmented)
        .disabled(!works)
        .opacity(works ? 1 : 0.7)  // iOS already fades it when disabled
    }

    // MARK: Timer

    private func timer(_ f: VanSnapshot.Fan) -> some View {
        HStack {
            step("minus", "Timer: less", size: 44, .timer) { van.stepFanTimer(up: false, big: $0) }
            Spacer()
            VStack(spacing: 2) {
                Text("Timer").font(.caption.weight(.semibold)).foregroundStyle(Theme.muted)
                Text(f.timerText).font(.system(.title2, design: .rounded).weight(.bold).monospacedDigit())
            }
            Spacer()
            step("plus", "Timer: more", size: 44, .timer) { van.stepFanTimer(up: true, big: $0) }
        }
        .padding(.horizontal, 10).padding(.vertical, 12)
        .background(RoundedRectangle(cornerRadius: Theme.Phone.sectionRadius, style: .continuous).fill(Theme.card))
        .overlay(
            RoundedRectangle(cornerRadius: Theme.Phone.sectionRadius, style: .continuous).strokeBorder(
                Theme.cardEdge, lineWidth: 1)
        )
        .disabled(!f.canTimer)
        .opacity(f.canTimer ? 1 : 0.55)
    }

    private func resync(_ f: VanSnapshot.Fan) -> some View {
        Button {
            askResync = true
        } label: {
            Text(f.resyncing ? "Resyncing…" : "Resync")
                .font(.subheadline.weight(.semibold))
                .frame(maxWidth: .infinity, minHeight: 44)
                .background(
                    RoundedRectangle(cornerRadius: Theme.Phone.sectionRadius, style: .continuous).fill(Theme.card)
                )
                .overlay(
                    RoundedRectangle(cornerRadius: Theme.Phone.sectionRadius, style: .continuous).strokeBorder(
                        Theme.cardEdge, lineWidth: 1))
        }
        .buttonStyle(.plain)
        .disabled(f.resyncing || !van.fanControllable)
    }
}

#Preview {
    Color.clear.sheet(isPresented: .constant(true)) { FanControlView(van: Van(demo: true), day: nil) }
}
