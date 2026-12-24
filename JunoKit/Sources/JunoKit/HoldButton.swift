import SwiftUI

/// A − or + button: a tap takes one step, holding it down repeats (Hold) until it's let go, the finger slides off,
/// or it stops meaning the same thing (disabled, another `kind`, off the screen).
///
/// `step` runs many times from one press, so it must read the value it changes, not capture it.
public struct HoldButton<Label: View>: View {
    private let kind: Hold.Kind
    private let step: (_ big: Bool) -> Void
    private let label: Label
    @Environment(\.isEnabled) private var isEnabled
    @State private var repeating: Task<Void, Never>?
    /// This press has already repeated: letting go adds nothing.
    @State private var repeated = false

    public init(_ kind: Hold.Kind, step: @escaping (_ big: Bool) -> Void, @ViewBuilder label: () -> Label) {
        self.kind = kind; self.step = step; self.label = label()
    }

    public var body: some View {
        Button { if !repeated { step(false) } } label: { label }
            .buttonStyle(Pressing { $0 ? press() : letGo() })
            .onChange(of: isEnabled) { letGo() }
            .onChange(of: kind) { letGo() }
            .onDisappear { letGo() }
    }

    private func press() {
        repeating?.cancel()
        repeated = false
        repeating = Task { @MainActor in
            let clock = ContinuousClock(), from = clock.now
            var hold = Hold(kind)
            while !Task.isCancelled {
                try? await Task.sleep(for: .milliseconds(20))
                guard !Task.isCancelled else { return }
                if let s = hold.held((clock.now - from) / .seconds(1)) { repeated = true; step(s.big) }
            }
        }
    }

    private func letGo() { repeating?.cancel(); repeating = nil }
}

private struct Pressing: ButtonStyle {
    let changed: (Bool) -> Void
    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .contentShape(Rectangle())
            .opacity(configuration.isPressed ? 0.6 : 1)
            .onChange(of: configuration.isPressed) { _, p in changed(p) }
    }
}
