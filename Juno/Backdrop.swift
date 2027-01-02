#if canImport(JunoKit)
import JunoKit
#endif
import SwiftUI

/// What's behind a card's words (docs/DESIGN.md, "A card"): its reading, as a level or a day, in one of the theme's `…Fill`
/// colours. The card cuts it to its own corners.
struct Backdrop: View {
    enum Kind {
        /// 0 to 1, from the left: the battery.
        case across(Double)
        /// 0 to 1, from the bottom: a tank.
        case up(Double)
        /// The last 24 hours, this tall. It never touches the card's foot: that would say 0.
        case day(HubDay.Series?, minSpan: Double, height: CGFloat)
        /// Today's sun, standing on the card's foot, this tall.
        case sun(HubDay.Series.Today?, height: CGFloat)
    }
    let kind: Kind
    let color: Color

    var body: some View {
        GeometryReader { g in
            let w = g.size.width, h = g.size.height
            switch kind {
            case .across(let part): color.frame(width: w * min(1, max(0, part)))
            case .up(let part): color.frame(height: h * min(1, max(0, part))).frame(height: h, alignment: .bottom)
            case .day(let series, let minSpan, let tall):
                if let s = series, let line = Skyline(s.p, minSpan: minSpan) {
                    line.area(
                        in: CGRect(x: 0, y: h - tall * 0.88, width: w, height: tall * 0.25), foot: h
                    ).fill(color)
                }
            case .sun(let today, let tall):
                if let t = today, let line = Skyline(t.p, from: 0, to: t.top) {
                    line.area(in: CGRect(x: 0, y: h - tall * 0.85, width: w, height: tall * 0.85), foot: h).fill(color)
                }
            }
        }
        .accessibilityHidden(true)
    }
}

/// The hub's points as a smooth line through each of them; unknown ones leave gaps.
struct Skyline {
    private let points: [Double?]
    private let lo, hi: Double

    init?(_ points: [Double?], from lo: Double, to hi: Double) {
        guard points.count >= 2, points.contains(where: { $0 != nil }), hi > lo else { return nil }
        (self.points, self.lo, self.hi) = (points, lo, hi)
    }
    /// From its own lowest to its highest, at least `minSpan` apart, so noise stays flat.
    init?(_ points: [Double?], minSpan: Double) {
        let known = points.compactMap { $0 }
        guard let low = known.min(), let high = known.max() else { return nil }
        let wider = max(0, minSpan - (high - low)) / 2
        self.init(points, from: low - wider, to: high + wider)
    }

    private func at(_ i: Int, _ v: Double, _ band: CGRect) -> CGPoint {
        CGPoint(
            x: band.minX + band.width * CGFloat(i) / CGFloat(points.count - 1),
            y: band.maxY - band.height * CGFloat((min(hi, max(lo, v)) - lo) / (hi - lo)))
    }
    private func runs(_ band: CGRect) -> [[CGPoint]] {
        var runs: [[CGPoint]] = [[]]
        for (i, v) in points.enumerated() {
            if let v { runs[runs.count - 1].append(at(i, v, band)) } else if !runs.last!.isEmpty { runs.append([]) }
        }
        return runs.filter { $0.count >= 2 }
    }
    private func add(_ run: [CGPoint], to path: inout Path) {
        // Each point's slope is the harmonic mean of those beside it, and flat at a peak: smooth, and never past a reading.
        let slopes = zip(run, run.dropFirst()).map { ($1.y - $0.y) / ($1.x - $0.x) }
        func slope(_ i: Int) -> CGFloat {
            guard i > 0, i < slopes.count else { return slopes[min(i, slopes.count - 1)] }
            let (a, b) = (slopes[i - 1], slopes[i])
            return a * b > 0 ? 2 * a * b / (a + b) : 0
        }
        for i in slopes.indices {
            let (a, b) = (run[i], run[i + 1]), third = (b.x - a.x) / 3
            path.addCurve(
                to: b, control1: CGPoint(x: a.x + third, y: a.y + slope(i) * third),
                control2: CGPoint(x: b.x - third, y: b.y - slope(i + 1) * third))
        }
    }

    /// `band`: where its lowest and highest readings stand.
    func line(in band: CGRect) -> Path {
        Path { p in for r in runs(band) { p.move(to: r[0]); add(r, to: &p) } }
    }
    func area(in band: CGRect, foot: CGFloat) -> Path {
        Path { p in
            for r in runs(band) {
                p.move(to: CGPoint(x: r[0].x, y: foot))
                p.addLine(to: r[0])
                add(r, to: &p)
                p.addLine(to: CGPoint(x: r.last!.x, y: foot))
                p.closeSubpath()
            }
        }
    }
    /// The latest reading's place.
    func latest(in band: CGRect) -> CGPoint? {
        points.lastIndex { $0 != nil }.map { at($0, points[$0]!, band) }
    }
}
