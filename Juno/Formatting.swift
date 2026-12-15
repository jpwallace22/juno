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

func formatHours(_ h: Double) -> String {
    if h < 1 { return "~\(max(1, Int((h * 60).rounded()))) min" }
    if h < 10 { return String(format: "~%dh %02dm", Int(h), Int((h - h.rounded(.down)) * 60)) }
    if h < 48 { return "~\(Int(h.rounded())) h" }
    return "~\(Int((h / 24).rounded())) days"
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

/// A reading older than this is shown dimmed with its age. Matches "Live" ending at a minute.
let staleAfterSeconds: TimeInterval = 60

/// Fridge sensor broadcasts once a minute, so its reading counts as old only after a few misses.
let fridgeStaleAfterSeconds: TimeInterval = 150

/// 40 °F is the food-safety line for a fridge.
func fridgeLabel(_ f: Double) -> String { f > 40 ? "Too warm" : (f < 33 ? "Freezing" : "Cold") }

/// The propane sensor is read from its broadcasts too; allow a few missed ones before calling it old.
let propaneStaleAfterSeconds: TimeInterval = 150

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
    /// Green / amber / red by the hub's level (VanBLE.batteryLevel, propaneLevel); `good` is the card's own.
    static func level(_ l: VanBLE.HubLevel?, good: Color) -> Color {
        switch l {
        case .low: mustard
        case .critical: rust
        default: good
        }
    }
}
