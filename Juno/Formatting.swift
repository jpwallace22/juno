import Foundation
import SwiftUI
#if canImport(JunoKit)
import JunoKit
#endif

// Shared by the iPhone and watch apps.

func fahrenheit(_ c: Int) -> Int { Int((Double(c) * 9 / 5 + 32).rounded()) }

extension Redodo.Reading.Estimate {
    var label: String {
        switch self {
        case .full: "Full"
        case .steady: "Holding steady"
        case .toFull(let h): "Full in \(formatHours(h))"
        case .toEmpty(let h): "\(formatHours(h)) left"
        }
    }
}

extension Redodo.Reading.Estimate {
    /// For a card: "Full", "Steady", "7h to full", "3 days".
    var short: String {
        let time = { (h: Double) in
            h < 1
                ? "\(max(1, Int((h * 60).rounded())))m"
                : h < 48 ? "\(Int(h.rounded()))h" : "\(Int((h / 24).rounded())) days"
        }
        switch self {
        case .full: return "Full"
        case .steady: return "Steady"
        case .toFull(let h): return "\(time(h)) to full"
        case .toEmpty(let h): return time(h)
        }
    }
}

/// "+3.9 A", "−3.9 A", "0.0 A".
func signedAmps(_ a: Double) -> String {
    let s = String(format: "%.1f A", abs(a))
    return s == "0.0 A" ? s : (a > 0 ? "+" : "−") + s
}

func wattHours(_ wh: Int) -> String { wh >= 1000 ? String(format: "%.2f kWh", Double(wh) / 1000) : "\(wh) Wh" }

func formatHours(_ h: Double) -> String {
    if h < 1 { return "~\(max(1, Int((h * 60).rounded()))) min" }
    if h < 10 { return String(format: "~%dh %02dm", Int(h), Int((h - h.rounded(.down)) * 60)) }
    if h < 48 { return "~\(Int(h.rounded())) h" }
    return "~\(Int((h / 24).rounded())) days"
}

/// How long something has been on, as the hub screen says it: "12m", "6h 12m", "2d 3h".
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

extension Theme {
    /// Green / amber / red by the hub's level (Van.batteryLevel, propaneLevel); `good` is the card's own.
    static func level(_ l: Van.HubLevel?, good: Color) -> Color {
        switch l {
        case .low: mustard
        case .critical: rust
        default: good
        }
    }
}
