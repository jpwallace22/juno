#if canImport(JunoKit)
import JunoKit
#endif
import SwiftUI

/// Lock, Unlock and Start on the home screen (approved mockups: "Phone", "Lock and start"). One tap does it. Whether the van
/// is locked isn't shown: Ram doesn't say.
struct VanButtons: View {
    let link: VanLink
    let now: Date

    var body: some View {
        HStack(spacing: Theme.Size.cardGap) {
            VanButton(link: link, button: .lock, icon: Theme.Icon.lock, spoken: "Lock van", now: now)
            VanButton(link: link, button: .unlock, icon: Theme.Icon.unlock, spoken: "Unlock van", now: now)
            VanButton(
                link: link, button: .engine, icon: Theme.Icon.power,
                spoken: link.control.meaning(.engine, at: now) == .stop ? "Stop engine" : "Start engine", now: now)
        }
        .fixedSize(horizontal: false, vertical: true)
    }
}

private struct VanButton: View {
    let link: VanLink
    let button: VanControl.Button
    let icon: String
    let spoken: String
    let now: Date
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
            case nil: link.press(button, link.control.meaning(button, at: .now))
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
        .accessibilityElement(children: .ignore)
        .accessibilityLabel(spoken)
        .accessibilityValue(face.look == .idle ? face.note ?? "" : status(face))
        .accessibilityAddTraits(.isButton)
        .accessibilityAction {
            link.press(button, link.control.meaning(button, at: .now))
        }
        .onChange(of: face.look) { _, look in
            if look == .done || look == .failed { AccessibilityNotification.Announcement(status(face)).post() }
        }
    }

    private func status(_ f: VanControl.Face) -> String { [f.word, f.note].compactMap { $0 }.joined(separator: ", ") }

    private func label(_ f: VanControl.Face) -> some View {
        let failed = f.look == .failed, own = f.look == .waiting || f.look == .done
        let shape = RoundedRectangle(cornerRadius: Theme.Size.cardRadius, style: .continuous)
        return VStack(spacing: 2) {
            if f.note == nil {
                Image(systemName: f.look == .done ? Theme.Icon.done : icon).text(.title, .bold).frame(minHeight: 18)
                    .foregroundStyle(Theme.peony)
            }
            Text(f.word).text(.title, .heavy).foregroundStyle(f.solid ? Theme.Phone.onVan : Theme.ink)
            if let note = f.note {
                Text(note).text(.age).foregroundStyle(f.solid ? Theme.Phone.onVan : Theme.rust)
            }
        }
        .oneLine()
        .padding(.horizontal, 4).padding(.vertical, 8)
        .frame(maxWidth: .infinity, minHeight: Theme.Size.touchTarget, maxHeight: .infinity)
        .background(f.solid ? Theme.peony : Theme.card, in: shape)
        .overlay(
            shape.strokeBorder(
                failed ? Theme.rust : own || f.solid ? Theme.peony : Theme.cardEdge, lineWidth: failed || own ? 2 : 1)
        )
        .contentShape(shape)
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
