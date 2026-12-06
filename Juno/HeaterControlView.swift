#if canImport(JunoKit)
import JunoKit
#endif
import SwiftUI

/// Sheet shown when the heater card is tapped.
struct HeaterControlView: View {
    let ble: VanBLE

    /// Target shown while the user is tapping −/+; sent after a short pause.
    @State private var draftTemp: Int?
    @State private var sendTask: Task<Void, Never>?

    private var status: Velit.Status? { ble.heaterStatus }
    private var unit: Velit.Unit { status?.unit ?? .fahrenheit }
    private var unitLabel: String { unit == .celsius ? "°C" : "°F" }
    /// Controls work when the phone has the heater, or through the hub when Juno is remote.
    private var connected: Bool { ble.heaterControllable && status != nil }

    var body: some View {
        VStack(spacing: 20) {
            header
            if !connected {
                StaleNote(updated: ble.heaterUpdated, connecting: true)
            }
            // Until the heater answers, its last-known settings are shown greyed out and can't be changed.
            let s = status ?? VanBLE.placeholderHeaterStatus
            VStack(spacing: 20) {
                powerButton(s)
                modePicker(s)
                if s.thermostatMode { tempControl(s) } else { gearControl(s) }
            }
            .disabled(!connected)
            .redacted(reason: status == nil ? .placeholder : [])
            .opacity(connected ? 1 : 0.45)
            if let f = status?.faultName {
                Label(f, systemImage: "exclamationmark.triangle.fill")
                    .font(.footnote.weight(.medium)).foregroundStyle(Theme.rust)
            }
            if let n = ble.heaterNotice {
                Label(n, systemImage: "exclamationmark.circle")
                    .font(.footnote.weight(.medium)).foregroundStyle(Theme.rust)
            }
            Spacer(minLength: 0)
        }
        .padding(20)
        .foregroundStyle(Theme.ink)
        .background(Theme.background.ignoresSafeArea())
        .presentationDetents([.medium])
        .presentationDragIndicator(.visible)
        .onChange(of: status?.setTemp) { _, new in
            if new == draftTemp { draftTemp = nil }   // heater confirmed the new target
        }
    }

    private var header: some View {
        HStack(alignment: .center) {
            Label("Heater", systemImage: "flame.fill")
                .font(.system(.title3, design: .rounded).weight(.bold))
                .foregroundStyle(Theme.apricot)
            if let label = ble.heaterStateLabel {
                Text("· \(label)").font(.subheadline.weight(.semibold))
                    .foregroundStyle(ble.heaterPending.power != nil ? Theme.apricot : Theme.muted)
            }
            if ble.heaterCommandPending {
                ProgressView().controlSize(.small).tint(Theme.apricot)
            }
            Spacer()
            if ble.heaterRemote {
                Image(systemName: "globe").font(.subheadline).foregroundStyle(Theme.dusk)
                    .accessibilityLabel("Remote")
            }
            if let t = ble.heaterSensors?.roomTemp {
                Text("\(t)\(unitLabel) inside").font(.subheadline.weight(.medium)).foregroundStyle(Theme.muted)
            }
        }
    }

    // MARK: Power

    private func powerButton(_ s: Velit.Status) -> some View {
        let running = s.isOn
        let coolingDown = s.machineState == 2 && ble.heaterPending.power == nil
        let title = coolingDown ? "Cooling down…" : (running ? "Turn off" : "Turn on")
        return Button {
            ble.heater(running ? .turnOff : .turnOn(thermostat: s.thermostatMode))
        } label: {
            HStack {
                Image(systemName: "power")
                Text(title)
            }
            .font(.system(.title3, design: .rounded).weight(.bold))
            .frame(maxWidth: .infinity, minHeight: 56)
            .foregroundStyle(running ? Theme.ink : Color.white)
            .background(
                RoundedRectangle(cornerRadius: 16, style: .continuous)
                    .fill(running ? Theme.card : Theme.apricot)
            )
            .overlay(
                RoundedRectangle(cornerRadius: 16, style: .continuous)
                    .strokeBorder(running ? Theme.cardEdge : .clear, lineWidth: 1)
            )
        }
        .buttonStyle(.plain)
        .disabled(coolingDown)
        .opacity(coolingDown ? 0.6 : 1)
        .sensoryFeedback(.impact, trigger: s.machineState)
    }

    // MARK: Mode

    private func modePicker(_ s: Velit.Status) -> some View {
        Picker("Mode", selection: Binding(
            get: { s.thermostatMode },
            set: { ble.heater(.setMode(thermostat: $0)) }
        )) {
            Text("Thermostat").tag(true)
            Text("Manual").tag(false)
        }
        .pickerStyle(.segmented)
    }

    // MARK: Thermostat target

    private func tempControl(_ s: Velit.Status) -> some View {
        let range = Velit.Command.tempRange(unit)
        let shown = draftTemp ?? s.setTemp
        return HStack {
            stepButton("minus", enabled: shown > range.lowerBound) { adjust(by: -1, from: shown) }
            Spacer()
            VStack(spacing: 0) {
                HStack(alignment: .firstTextBaseline, spacing: 2) {
                    Text("\(shown)").font(.system(size: 56, weight: .bold, design: .rounded).monospacedDigit())
                    Text(unitLabel).font(.system(.title2, design: .rounded).weight(.semibold)).foregroundStyle(Theme.muted)
                }
                Text("Target").font(.caption.weight(.medium)).foregroundStyle(Theme.muted)
            }
            .contentTransition(.numericText())
            .animation(.snappy, value: shown)
            Spacer()
            stepButton("plus", enabled: shown < range.upperBound) { adjust(by: 1, from: shown) }
        }
    }

    private func adjust(by delta: Int, from current: Int) {
        let range = Velit.Command.tempRange(unit)
        let next = min(max(current + delta, range.lowerBound), range.upperBound)
        draftTemp = next
        sendTask?.cancel()
        sendTask = Task {
            try? await Task.sleep(for: .milliseconds(900))
            guard !Task.isCancelled else { return }
            ble.heater(.setTemp(next, unit))
        }
    }

    // MARK: Manual fan level

    private func gearControl(_ s: Velit.Status) -> some View {
        VStack(alignment: .leading, spacing: 8) {
            Text("Fan level").font(.caption.weight(.medium)).foregroundStyle(Theme.muted)
            HStack(spacing: 8) {
                ForEach(1...5, id: \.self) { g in
                    Button { ble.heater(.setGear(g)) } label: {
                        Text("\(g)")
                            .font(.system(.title3, design: .rounded).weight(.bold))
                            .frame(maxWidth: .infinity, minHeight: 48)
                            .foregroundStyle(g == s.gear ? Color.white : Theme.ink)
                            .background(
                                RoundedRectangle(cornerRadius: 12, style: .continuous)
                                    .fill(g == s.gear ? Theme.apricot : Theme.card)
                            )
                            .overlay(
                                RoundedRectangle(cornerRadius: 12, style: .continuous)
                                    .strokeBorder(g == s.gear ? .clear : Theme.cardEdge, lineWidth: 1)
                            )
                    }
                    .buttonStyle(.plain)
                }
            }
        }
    }

    private func stepButton(_ icon: String, enabled: Bool, action: @escaping () -> Void) -> some View {
        Button(action: action) {
            Image(systemName: icon)
                .font(.title2.weight(.bold))
                .frame(width: 64, height: 64)
                .foregroundStyle(Theme.apricot)
                .background(Circle().fill(Theme.card))
                .overlay(Circle().strokeBorder(Theme.cardEdge, lineWidth: 1))
        }
        .buttonStyle(.plain)
        .disabled(!enabled)
        .opacity(enabled ? 1 : 0.4)
        .sensoryFeedback(.selection, trigger: draftTemp)
    }
}

#Preview {
    Color.clear.sheet(isPresented: .constant(true)) { HeaterControlView(ble: VanBLE(demo: true)) }
}
