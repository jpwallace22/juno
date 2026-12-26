#if canImport(JunoKit)
import JunoKit
#endif
import SwiftUI

// What the home screen and the sheets are drawn with (docs/DESIGN.md; mockups: "Phone redesign").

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

// MARK: - Heater and fan state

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

/// The fan's speed or the heater's level: higher is more.
struct LevelBar: View {
    let value: Int
    let of: Int
    let paint: StatePaint

    var body: some View {
        GeometryReader { g in
            Capsule().fill(paint.solid ? paint.ink.opacity(0.22) : Theme.track)
                .overlay(alignment: .bottom) {
                    Rectangle().fill(paint.ink).frame(height: g.size.height * CGFloat(value) / CGFloat(of))
                        .animation(.snappy, value: value)
                }
                .clipShape(Capsule())
        }
        .frame(width: Theme.Phone.barWidth)
        .accessibilityElement()
        .accessibilityLabel("Level")
        .accessibilityValue("\(value) of \(of)")
    }
}

/// The state at the top of the heater's and fan's sheets, with the inside temperature beside it.
struct StateBox: View {
    let state: DeviceState
    let own: Color
    let onOwn: Color
    let fresh: Freshness
    let inside: Int?
    let insideFresh: Freshness

    var body: some View {
        let paint = StatePaint(state, old: fresh.old, own: own, onOwn: onOwn)
        HStack {
            VStack(alignment: .leading, spacing: 4) {
                Text(state.word).text(.sheetState, .black).foregroundStyle(paint.ink).oneLine()
                let detail = [
                    state.line,
                    state.line == nil ? state.note : state.note.map { $0.prefix(1).lowercased() + $0.dropFirst() },
                ]
                .compactMap { $0 }.joined(separator: ", ")
                if !detail.isEmpty {
                    Text(detail).text(.line).foregroundStyle(paint.detail).lineLimit(2).minimumScaleFactor(0.7)
                }
            }
            .opacity(fresh.fade)
            Spacer(minLength: 8)
            VStack(alignment: .trailing, spacing: 4) {
                Text(inside.map { "\($0)°" } ?? "—").text(.sheetInside, .black)
                    .foregroundStyle(paint.solid ? paint.ink : Theme.ink)
                Text("inside").text(.line).foregroundStyle(paint.solid ? paint.ink : Theme.muted)
            }
            .opacity(insideFresh.fade)
            .accessibilityElement(children: .combine)
        }
        .padding(.horizontal, 18).padding(.vertical, 14)
        .frame(maxWidth: .infinity, minHeight: Theme.Phone.stateBoxHeight)
        .background(paint.fill, in: RoundedRectangle(cornerRadius: Theme.Size.cardRadius, style: .continuous))
        .overlay(
            RoundedRectangle(cornerRadius: Theme.Size.cardRadius, style: .continuous).strokeBorder(
                paint.edge, lineWidth: 2))
    }
}

// MARK: - Meters and charts

struct Meter: View {
    let fraction: Double
    let color: Color
    var body: some View {
        GeometryReader { g in
            ZStack(alignment: .leading) {
                Capsule().fill(Theme.track)
                Capsule().fill(color).frame(width: g.size.width * max(0, min(1, fraction)))
            }
        }
        .frame(height: Theme.Size.meterHeight)
        .accessibilityHidden(true)
    }
}

/// The hub's 24 hours as a line with a faint area under it (docs/DESIGN.md); unknown points leave gaps.
/// The y range is at least `minSpan` wide so noise stays flat; `fromZero` starts it at 0 (solar).
struct Sparkline: View {
    let series: HubDay.Series?
    let color: Color
    var minSpan: Double = 1
    var fromZero = false
    /// Holds each value until the next (a speed), instead of sloping between them.
    var steps = false
    /// nil: as tall as its container.
    var height: CGFloat? = 52

    var body: some View {
        Canvas { ctx, size in
            guard let s = series, s.drawable else { return }
            let known = s.p.compactMap { $0 }
            var lo = known.min()!, hi = known.max()!
            if fromZero { lo = min(lo, 0) }
            if hi - lo < minSpan {
                if !fromZero { lo -= (minSpan - (hi - lo)) / 2 }
                hi = lo + minSpan
            }
            let n = s.p.count
            let x = { (i: Int) in CGFloat(i) * size.width / CGFloat(max(1, n - 1)) }
            let y = { (v: Double) in 1.5 + (size.height - 3) * CGFloat(1 - (v - lo) / (hi - lo)) }
            var line = Path(), area = Path()
            var i = 0
            while i < n {
                guard let v0 = s.p[i] else { i += 1; continue }
                var run = [CGPoint(x: x(i), y: y(v0))]
                i += 1
                while i < n, let v = s.p[i] {
                    if steps { run.append(CGPoint(x: x(i), y: run.last!.y)) }
                    run.append(CGPoint(x: x(i), y: y(v)))
                    i += 1
                }
                guard run.count >= 2 else { continue }
                line.addLines(run)
                area.addLines([CGPoint(x: run[0].x, y: size.height)] + run + [CGPoint(x: run.last!.x, y: size.height)])
                area.closeSubpath()
            }
            ctx.fill(area, with: .color(color.opacity(0.18)))
            ctx.stroke(line, with: .color(color), style: StrokeStyle(lineWidth: 2.5, lineCap: .round, lineJoin: .round))
        }
        .frame(maxWidth: .infinity)
        .frame(height: height)
        .accessibilityHidden(true)
    }
}

/// The data used each day of the billing month: a bar a day, with room for the days still to come.
struct DayBars: View {
    let usage: HubDay.Usage
    let color: Color

    var body: some View {
        Canvas { ctx, size in
            guard usage.hi > 0, usage.length > 0 else { return }
            let slot = size.width / CGFloat(usage.length)
            for (i, gb) in usage.days.prefix(usage.length).enumerated() where gb > 0 {
                let h = max(1.5, size.height * CGFloat(gb / usage.hi))
                let bar = CGRect(x: slot * CGFloat(i) + 1, y: size.height - h, width: slot - 3, height: h)
                ctx.fill(Path(roundedRect: bar, cornerRadius: 1.5), with: .color(color))
            }
        }
        .frame(maxWidth: .infinity).frame(height: 56)
        .accessibilityHidden(true)
    }
}

/// The times under a 24-hour chart, ending with its latest reading: "Now", or when that was.
struct DayAxis: View {
    let fresh: Freshness

    var body: some View {
        let end = fresh.old ? fresh.updated ?? fresh.now : fresh.now
        HStack {
            ForEach([24, 18, 12, 6, 0], id: \.self) { ago in
                Text(ago == 0 && !fresh.old ? "Now" : (end - Double(ago) * 3600).formatted(.dateTime.hour()))
                if ago > 0 { Spacer(minLength: 0) }
            }
        }
        .text(.label).foregroundStyle(Theme.muted).lineLimit(1)
        .accessibilityHidden(true)
    }
}

/// "low 58°, high 71°" from the hub's day series; nil if it has none.
func lowHigh(_ s: HubDay.Series?, unit: String = "°") -> String? {
    guard let lo = s?.lo, let hi = s?.hi else { return nil }
    return "low \(Int(lo.rounded()))\(unit), high \(Int(hi.rounded()))\(unit)"
}

// MARK: - Small things

struct Warning: View {
    let text: String
    var body: some View {
        Label(text, systemImage: Theme.Icon.warning).text(.age).foregroundStyle(Theme.rust)
            .frame(maxWidth: .infinity, alignment: .leading)
    }
}

struct StatRow: View {
    let items: [(String, String)]
    var body: some View {
        HStack(alignment: .top) {
            ForEach(items.indices, id: \.self) { i in
                VStack(alignment: .leading, spacing: 2) {
                    Text(items[i].0).text(.label).foregroundStyle(Theme.muted)
                    Text(items[i].1).text(.title)
                }
                .accessibilityElement(children: .combine)
                if i < items.count - 1 { Spacer() }
            }
        }
    }
}

/// StatRow in two columns.
struct StatGrid: View {
    let items: [(String, String)]
    var body: some View {
        LazyVGrid(columns: [GridItem(.flexible(), spacing: 8), GridItem(.flexible(), spacing: 8)], spacing: 10) {
            ForEach(items.indices, id: \.self) { i in
                VStack(alignment: .leading, spacing: 3) {
                    Text(items[i].0).text(.label).foregroundStyle(Theme.muted)
                    Text(items[i].1).text(.title)
                }
                .frame(maxWidth: .infinity, alignment: .leading)
                .accessibilityElement(children: .combine)
            }
        }
    }
}
