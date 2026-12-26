#if canImport(JunoKit)
import JunoKit
#endif
import SwiftUI

// Shared by the iPhone and watch apps: when a reading counts as old, and how a state is coloured.

/// How old a reading is; the hub says when it counts as old (`freshS`).
struct Freshness {
    let updated: Date?
    let staleAfter: TimeInterval
    let now: Date

    var known: Bool { updated != nil }
    var age: TimeInterval { updated.map { now.timeIntervalSince($0) } ?? 0 }
    var old: Bool { known && age > staleAfter }
    var fade: Double { !known || old ? 0.6 : 1 }
}

/// The heater's or the fan's colours for a state. Solid only while it's running, and never for an old reading.
struct StatePaint {
    let fill, edge, ink, detail, head, dot: Color
    let solid: Bool

    init(_ state: DeviceState, old: Bool, own: Color, onOwn: Color) {
        let look = state.look
        solid = look == .running && !old
        let fault = state.fault && !old, waiting = look == .waiting && !old
        fill = solid ? own : Theme.card
        edge = fault ? Theme.rust : solid || waiting ? own : Theme.cardEdge
        ink = solid ? onOwn : !state.fault && (look == .off || look == .unknown) ? Theme.muted : Theme.ink
        detail = solid ? onOwn : state.fault ? Theme.rust : Theme.muted
        head = solid ? onOwn : fault ? Theme.rust : waiting ? own : Theme.muted
        dot = solid ? onOwn : own
    }
}
