#if canImport(JunoKit)
import JunoKit
#endif
import SwiftUI

// What the home screen and the sheets are drawn with (docs/DESIGN.md; mockups: "Phone").

// MARK: - Heater and fan state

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
    /// What a finger on it reads; nil: it can't be touched.
    var reads: Reads? = nil
    @Environment(\.graphTouch) private var touch

    struct Reads {
        let graph: String
        /// When its last point was.
        let end: Date
        let value: (Double) -> String
    }

    /// Where a point is drawn.
    private struct Place {
        let lo, hi: Double
        let count: Int
        let size: CGSize
        func x(_ i: Int) -> CGFloat { CGFloat(i) * size.width / CGFloat(max(1, count - 1)) }
        func y(_ v: Double) -> CGFloat { 1.5 + (size.height - 3) * CGFloat(1 - (v - lo) / (hi - lo)) }
    }
    private func place(_ s: HubDay.Series, _ size: CGSize) -> Place {
        let known = s.p.compactMap { $0 }
        var lo = known.min()!, hi = known.max()!
        if fromZero { lo = min(lo, 0) }
        if hi - lo < minSpan {
            if !fromZero { lo -= (minSpan - (hi - lo)) / 2 }
            hi = lo + minSpan
        }
        return Place(lo: lo, hi: hi, count: s.p.count, size: size)
    }

    var body: some View {
        if let reads, let s = series, s.drawable {
            graph
                .overlay { mark(s, reads) }
                .touchable(reads.graph) { HubDay.point(at: $0, of: s.p.count) }
                .frame(height: height)
        } else {
            graph
        }
    }

    private func mark(_ s: HubDay.Series, _ reads: Reads) -> some View {
        GeometryReader { g in
            if let t = touch.wrappedValue, t.graph == reads.graph, t.point < s.p.count {
                let at = place(s, g.size), v = s.p[t.point]
                GraphMark(
                    x: at.x(t.point), foot: g.size.height, dot: v.map(at.y), color: color,
                    value: v.map(reads.value) ?? "—",
                    when: HubDay.time(of: t.point, of: s.p.count, endingAt: reads.end)
                        .formatted(date: .omitted, time: .shortened),
                    width: g.size.width)
            }
        }
    }

    private var graph: some View {
        Canvas { ctx, size in
            guard let s = series, s.drawable else { return }
            let n = s.p.count, at = place(s, size)
            let x = at.x, y = at.y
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

/// A day's graph as the sheets show it: its title, the line, and its times under it. A finger on it swaps the title for the reading.
struct DayGraph: View {
    /// Also what tells the sheet's graphs apart.
    let title: String
    var trailing: String? = nil
    let series: HubDay.Series?
    let color: Color
    let minSpan: Double
    var fromZero = false
    var steps = false
    var height: CGFloat = 56
    let fresh: Freshness
    let value: (Double) -> String

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            SectionTitle(title: title, trailing: trailing).givesWay(to: title)
            if series?.drawable == true {
                Sparkline(
                    series: series, color: color, minSpan: minSpan, fromZero: fromZero, steps: steps, height: height,
                    reads: .init(graph: title, end: fresh.graphEnd, value: value))
                DayAxis(fresh: fresh)
            }
        }
    }
}

/// The data used each day of the billing month: a bar a day, with room for the days still to come.
struct DayBars: View {
    static let graph = "data"
    let usage: HubDay.Usage
    let color: Color
    @Environment(\.graphTouch) private var touch

    private var day: Int? {
        touch.wrappedValue.flatMap { $0.graph == Self.graph && $0.point < usage.days.count ? $0.point : nil }
    }

    var body: some View {
        bars
            .overlay {
                GeometryReader { g in
                    if let day, usage.length > 0 {
                        let gb = usage.days[day], slot = g.size.width / CGFloat(usage.length)
                        GraphMark(
                            x: slot * CGFloat(day) + 1 + (slot - 3) / 2,
                            foot: g.size.height - barHeight(gb, g.size.height),
                            color: color, value: String(format: "%.1f GB", gb), when: usage.name(of: day),
                            width: g.size.width)
                    }
                }
            }
            .touchable(Self.graph) { usage.day(at: $0) }
            .frame(height: 56)
    }

    private func barHeight(_ gb: Double, _ full: CGFloat) -> CGFloat {
        gb > 0 && usage.hi > 0 ? max(1.5, full * CGFloat(gb / usage.hi)) : 0
    }

    private var bars: some View {
        Canvas { ctx, size in
            guard usage.hi > 0, usage.length > 0 else { return }
            let slot = size.width / CGFloat(usage.length)
            for (i, gb) in usage.days.prefix(usage.length).enumerated() where gb > 0 {
                let h = barHeight(gb, size.height)
                let bar = CGRect(x: slot * CGFloat(i) + 1, y: size.height - h, width: slot - 3, height: h)
                let shade = day == nil || day == i ? color : color.opacity(0.4)
                ctx.fill(Path(roundedRect: bar, cornerRadius: 1.5), with: .color(shade))
            }
        }
        .frame(maxWidth: .infinity).frame(height: 56)
        .accessibilityHidden(true)
    }
}

extension Freshness {
    /// When a 24-hour chart ends: now, or its latest reading.
    var graphEnd: Date { old ? updated ?? now : now }
}

/// The times under a 24-hour chart, ending with its latest reading: "Now", or when that was.
struct DayAxis: View {
    let fresh: Freshness

    var body: some View {
        HStack {
            ForEach([24, 18, 12, 6, 0], id: \.self) { ago in
                Text(ago == 0 && !fresh.old ? "Now" : (fresh.graphEnd - Double(ago) * 3600).formatted(.dateTime.hour()))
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
