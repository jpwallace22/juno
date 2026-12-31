import Foundation
import SwiftUI
#if canImport(JunoKit)
import JunoKit
#endif

// Shared by the iPhone and watch apps.

func fahrenheit(_ c: Int) -> Int { Int((Double(c) * 9 / 5 + 32).rounded()) }

/// When the battery runs out: an endless sign if it doesn't, a dash if the hub can't say. The words and the colour are the hub's.
struct RunsOutText: View {
    let runsOut: VanSnapshot.Battery.RunsOut?
    /// While it's further off than the hub's first warning.
    let color: Color
    let signWidth: CGFloat

    var body: some View {
        if runsOut?.never == true {
            Image(systemName: Theme.Icon.endless).resizable().scaledToFit().fontWeight(.bold).frame(width: signWidth)
                .foregroundStyle(color).accessibilityLabel("Doesn't run out")
        } else {
            Text(runsOut?.text ?? "–")
                .foregroundStyle(
                    runsOut == nil ? Theme.muted : Theme.level(runsOut?.level.flatMap(HubLevel.init), good: color))
        }
    }
}

/// "+3.9 A", "−3.9 A", "0.0 A".
func signedAmps(_ a: Double) -> String {
    let s = String(format: "%.1f A", abs(a))
    return s == "0.0 A" ? s : (a > 0 ? "+" : "−") + s
}

func wattHours(_ wh: Int) -> String { wh >= 1000 ? String(format: "%.2f kWh", Double(wh) / 1000) : "\(wh) Wh" }

/// How long something has been on, or will take, as the hub screen says it: "12m", "6h 12m", "2d 3h".
func onForText(_ t: TimeInterval) -> String {
    let m = Int(max(0, t) / 60)
    if m < 60 { return "\(m)m" }
    if m < 24 * 60 { return "\(m / 60)h \(m % 60)m" }
    return "\(m / (24 * 60))d \(m / 60 % 24)h"
}

/// "Live" (under a minute), "12 min ago", "3 h ago", "2 d ago". No seconds: a ticking count is distracting.
func ageText(_ age: TimeInterval) -> String {
    if age < 60 { return "Live" }
    if age < 3600 { return "\(Int(age / 60)) min ago" }
    if age < 86_400 { return "\(Int(age / 3600)) h ago" }
    return "\(Int(age / 86_400)) d ago"
}

/// A stale reading's age on a card (docs/DESIGN.md): "1m" at least, then "2h", "1d". Never seconds.
func shortAge(_ age: TimeInterval) -> String {
    if age < 3600 { return "\(max(1, Int(age / 60)))m" }
    if age < 86_400 { return "\(Int(age / 3600))h" }
    return "\(Int(age / 86_400))d"
}

/// Until the hub has sent a reading's schedule: older than this, it's shown dimmed with its age.
let staleAfterSeconds: TimeInterval = 60

extension Mopeka.Quality {
    /// Mopeka's 0–3 "stars": how confident the sensor is in its echo and how well it's seated.
    var stars: String { String(repeating: "★", count: rawValue) + String(repeating: "☆", count: 3 - rawValue) }
}

/// "45 min", "2 h", "2 h 15 min", "1 d 4 h".
func durationText(_ t: TimeInterval) -> String {
    let m = Int(t / 60)
    if m < 60 { return "\(m) min" }
    let h = m / 60
    if h < 24 { return m % 60 == 0 ? "\(h) h" : "\(h) h \(m % 60) min" }
    return h % 24 == 0 ? "\(h / 24) d" : "\(h / 24) d \(h % 24) h"
}
