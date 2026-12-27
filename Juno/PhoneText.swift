#if canImport(JunoKit)
import JunoKit
#endif
import SwiftUI

// Text and ages as the iPhone writes them, in Juno and its widgets.

// MARK: - Text

/// SF Rounded at a size from the tokens. It follows the phone's text setting, except numbers already as big as fits.
private struct PhoneFont: ViewModifier {
    let size: Theme.PhoneText
    let weight: Font.Weight
    @ScaledMetric(relativeTo: .body) private var scale: CGFloat = 1

    func body(content: Content) -> some View {
        content.font(
            .system(
                size: size.rawValue * (size.rawValue >= Theme.PhoneText.state.rawValue ? 1 : scale),
                weight: weight, design: .rounded
            ).monospacedDigit())
    }
}

extension View {
    func text(_ size: Theme.PhoneText, _ weight: Font.Weight = .bold) -> some View {
        modifier(PhoneFont(size: size, weight: weight))
    }
    /// One line that shrinks before it's cut.
    func oneLine() -> some View { lineLimit(1).minimumScaleFactor(0.6) }
}

// MARK: - Age

/// Filled: current. Outlined, with its age: old. Nothing if never heard.
struct AgeDot: View {
    let fresh: Freshness
    let color: Color
    var ink = Theme.muted

    var body: some View {
        if fresh.known {
            HStack(spacing: 6) {
                Circle().strokeBorder(color, lineWidth: 2)
                    .background(Circle().fill(fresh.old ? .clear : color))
                    .frame(width: Theme.Phone.dot, height: Theme.Phone.dot)
                if fresh.old { Text(shortAge(fresh.age)).text(.age).foregroundStyle(ink).lineLimit(1).fixedSize() }
            }
            .accessibilityElement(children: .ignore)
            .accessibilityLabel(fresh.old ? "Old reading, \(ageText(fresh.age))" : "Current")
        }
    }
}
