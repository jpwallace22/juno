#if canImport(JunoKit)
import JunoKit
#endif
import SwiftUI

/// The heater's sheet (approved mockups: "Phone redesign"): what it's doing, then its controls.
struct HeaterControlView: View {
    let van: Van

    /// Target shown while the user is tapping −/+; sent after a short pause.
    @State private var draftTemp: Int?
    @State private var sendTask: Task<Void, Never>?

    private var status: Velit.Status? { van.heaterStatus }
    private var unit: Velit.Unit { status?.unit ?? .fahrenheit }
    /// Controls work when the phone has the heater, or through the hub when Juno is remote.
    private var connected: Bool { van.heaterControllable && status != nil }

    var body: some View {
        ScrollView {
            VStack(spacing: 16) {
                VStack(spacing: 0) {
                    SheetTitle(
                        title: "Heater", icon: Theme.Icon.heater, tint: Theme.apricot,
                        trailing: van.heaterSensors?.supplyVolts.map { String(format: "%.1f V", $0) },
                        working: van.heaterCommandPending)
                    StaleNote(updated: van.heaterUpdated, connecting: true, staleAfter: van.staleAfter(.heater))
                }
                TimelineView(.periodic(from: .now, by: 1)) { ctx in
                    let fresh = Freshness(
                        updated: van.heaterUpdated, staleAfter: van.staleAfter(.heater), now: ctx.date)
                    StateBox(
                        state: van.heaterState, own: Theme.apricot, onOwn: Theme.Phone.onHeater, fresh: fresh,
                        inside: van.heaterSensors?.roomTemp, insideFresh: fresh)
                }
                if let s = status {
                    VStack(spacing: 16) {
                        powerButton(s)
                        modePicker(s)
                        if s.thermostatMode { tempControl(s) } else { gearControl(s) }
                    }
                    .disabled(!connected)
                    .opacity(connected ? 1 : 0.45)
                }
            }
            .padding(Theme.Phone.sheetMargin)
        }
        .scrollBounceBehavior(.basedOnSize)
        .foregroundStyle(Theme.ink)
        .background(Theme.background.ignoresSafeArea())
        .presentationDetents([.height(450), .large])
        .presentationDragIndicator(.visible)
        .onChange(of: status?.setTemp) { _, new in
            if new == draftTemp { draftTemp = nil }  // heater confirmed the new target
        }
    }

    // MARK: Power

    /// Always sends: "Cooling down" only says what the heater is doing, and a tap still turns it on. Never orange, so it
    /// can't be taken for "on".
    private func powerButton(_ s: Velit.Status) -> some View {
        let cooling = s.machineState == 2 && van.heaterPending.power == nil
        let plain = s.isOn || cooling
        return Button {
            van.heater(s.isOn ? .turnOff : .turnOn(thermostat: s.thermostatMode))
        } label: {
            HStack(spacing: 9) {
                if !cooling { Image(systemName: Theme.Icon.power) }
                Text(cooling ? "Cooling down" : s.isOn ? "Turn off" : "Turn on")
            }
            .text(.sheetTitle, .heavy)
            .frame(maxWidth: .infinity, minHeight: 58)
            .foregroundStyle(plain ? Theme.ink : Theme.background)
            .background(plain ? Theme.card : Theme.ink, in: RoundedRectangle(cornerRadius: 18, style: .continuous))
            .overlay(
                RoundedRectangle(cornerRadius: 18, style: .continuous).strokeBorder(
                    plain ? Theme.cardEdge : .clear, lineWidth: 1))
        }
        .buttonStyle(.plain)
        .sensoryFeedback(.impact, trigger: s.isOn)
    }

    // MARK: Mode

    private func modePicker(_ s: Velit.Status) -> some View {
        Picker(
            "Mode",
            selection: Binding(
                get: { s.thermostatMode },
                set: { van.heater(.setMode(thermostat: $0)) }
            )
        ) {
            Text("Thermostat").tag(true)
            Text("Manual").tag(false)
        }
        .pickerStyle(.segmented)
    }

    // MARK: Thermostat target

    private func tempControl(_ s: Velit.Status) -> some View {
        let shown = draftTemp ?? s.setTemp
        return HStack {
            // No limits: whatever you choose is sent; the heater decides what it accepts.
            stepButton("minus", up: false)
            Spacer()
            VStack(spacing: 0) {
                Text("Set temperature").text(.detail).foregroundStyle(Theme.muted)
                Text("\(shown)°").text(.control, .heavy)
            }
            .contentTransition(.numericText())
            .animation(.snappy, value: shown)
            Spacer()
            stepButton("plus", up: true)
        }
    }

    private func adjust(by delta: Int) {
        guard let current = draftTemp ?? status?.setTemp else { return }
        let next = current + delta
        draftTemp = next
        sendTask?.cancel()
        sendTask = Task {
            try? await Task.sleep(for: .milliseconds(900))
            guard !Task.isCancelled else { return }
            van.heater(.setTemp(next, unit))
        }
    }

    // MARK: Manual level

    private func gearControl(_ s: Velit.Status) -> some View {
        VStack(alignment: .leading, spacing: 8) {
            Text("Heat level").text(.detail).foregroundStyle(Theme.muted)
            HStack(spacing: 8) {
                ForEach(1...5, id: \.self) { g in
                    Button {
                        van.heater(.setGear(g))
                    } label: {
                        Text("\(g)")
                            .text(.sheetTitle, .heavy)
                            .frame(maxWidth: .infinity, minHeight: 48)
                            .foregroundStyle(g == s.gear ? Theme.background : Theme.ink)
                            .background(
                                RoundedRectangle(cornerRadius: 12, style: .continuous)
                                    .fill(g == s.gear ? Theme.ink : Theme.card)
                            )
                            .overlay(
                                RoundedRectangle(cornerRadius: 12, style: .continuous)
                                    .strokeBorder(g == s.gear ? .clear : Theme.cardEdge, lineWidth: 1)
                            )
                    }
                    .buttonStyle(.plain)
                    .accessibilityAddTraits(g == s.gear ? .isSelected : [])
                }
            }
        }
    }

    private func stepButton(_ icon: String, up: Bool) -> some View {
        HoldButton(
            .degrees, goesOn: { status.map { $0.goesOn(from: draftTemp ?? $0.setTemp, up: up) } ?? false },
            step: { _ in adjust(by: up ? 1 : -1) }
        ) {
            Image(systemName: icon)
                .font(.title2.weight(.bold))
                .frame(width: 64, height: 64)
                .foregroundStyle(Theme.ink)
                .background(Circle().fill(Theme.card))
                .overlay(Circle().strokeBorder(Theme.cardEdge, lineWidth: 1))
        }
        .accessibilityLabel(up ? "Raise" : "Lower")
        .sensoryFeedback(.selection, trigger: draftTemp)
    }
}

#Preview {
    Color.clear.sheet(isPresented: .constant(true)) { HeaterControlView(van: Van(demo: true)) }
}
