#if canImport(JunoKit)
import JunoKit
#endif
import SwiftUI

/// How a van button takes a tap, on the phone and the watch: it asks for what it said when the finger went down. Each app
/// draws its own (`label`).
struct VanTap<Label: View>: View {
    let link: VanLink
    let button: VanControl.Button
    let now: Date
    @ViewBuilder let label: (VanControl.Face) -> Label
    /// What it said when the finger went down: Start may have become Stop by the time it lifts.
    @State private var down: Down?

    private enum Down { case waiting, says(VanControl.Do) }

    var body: some View {
        // Its own clock, for "Unlocked" to go after 2 s and not at the next whole second.
        let face = link.control.face(button, at: max(now, .now))
        Button {
            switch down {
            case .waiting: break
            case .says(let what): link.press(button, what)
            case nil: link.press(button, link.control.meaning(button, at: .now))  // VoiceOver: no finger
            }
        } label: {
            label(face)
        }
        .buttonStyle(
            VanButtonStyle { pressed in
                // After a quick tap this comes once the tap is over: clearing it keeps it out of the next one.
                guard pressed else { return down = nil }
                down = link.control.waiting(button) ? .waiting : .says(link.control.meaning(button, at: .now))
            }
        )
        .sensoryFeedback(.impact, trigger: face.look) { _, look in look == .waiting }
        .accessibilityLabel(spoken)
        .accessibilityValue(face.look == .idle ? face.note ?? "" : status(face))
        .onChange(of: face.look) { _, look in
            if look == .done || look == .failed { AccessibilityNotification.Announcement(status(face)).post() }
        }
    }

    private var spoken: String {
        switch link.control.meaning(button, at: max(now, .now)) {
        case .lock: "Lock van"
        case .unlock: "Unlock van"
        case .start: "Start engine"
        case .stop: "Stop engine"
        }
    }

    private func status(_ f: VanControl.Face) -> String { [f.word, f.note].compactMap { $0 }.joined(separator: ", ") }
}

extension View {
    /// The haptic when a press is over: one for done, another for failed or no answer. On each app's root view, so it comes
    /// whatever page or sheet is open by then.
    func vanHaptics(_ link: VanLink) -> some View {
        sensoryFeedback(trigger: link.control) { old, new in
            switch new.outcome(since: old) {
            case .done: .success
            case .failed: .error
            case nil: nil
            }
        }
    }
}

/// The home cards' press feedback, and word of the finger going down and up.
private struct VanButtonStyle: ButtonStyle {
    let finger: (_ down: Bool) -> Void

    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .scaleEffect(configuration.isPressed ? 0.98 : 1)
            .animation(.snappy(duration: 0.15), value: configuration.isPressed)
            .onChange(of: configuration.isPressed) { _, pressed in finger(pressed) }
    }
}
