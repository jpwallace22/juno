#if canImport(JunoKit)
import JunoKit
#endif
import SwiftUI
import UIKit

// A finger on a sheet's graph: a line at the nearest reading, with its value and time in a pill above it (docs/DESIGN.md, "A finger on
// a graph"). It stays when the finger lifts, until a tap anywhere else.

/// The reading a finger picked: one for the whole sheet.
struct GraphTouch: Equatable {
    let graph: String
    let point: Int
}

extension EnvironmentValues {
    @Entry var graphTouch: Binding<GraphTouch?> = .constant(nil)
}

private struct GraphTouches: ViewModifier {
    @State private var touch: GraphTouch?
    func body(content: Content) -> some View {
        content.environment(\.graphTouch, $touch).onTapGesture { touch = nil }
    }
}

/// Hidden while its graph is touched: the pill takes its place.
private struct GivesWay: ViewModifier {
    let graph: String?
    @Environment(\.graphTouch) private var touch
    func body(content: Content) -> some View {
        content.opacity(graph != nil && touch.wrappedValue?.graph == graph ? 0 : 1)
    }
}

/// Picks a point with a tap or a sideways drag.
private struct Touchable: ViewModifier {
    let graph: String
    let pick: (Double) -> Int?
    @Environment(\.graphTouch) private var touch

    func body(content: Content) -> some View {
        GeometryReader { g in
            let at = { (x: CGFloat) in
                guard let p = pick(x / max(1, g.size.width)) else { return }
                let new = GraphTouch(graph: graph, point: p)
                if touch.wrappedValue != new { touch.wrappedValue = new }
            }
            content.contentShape(Rectangle())
                .gesture(SidewaysPan(at: at))
                .gesture(SpatialTapGesture().onEnded { at($0.location.x) })
        }
    }
}

extension View {
    /// On a sheet with graphs.
    func graphTouches() -> some View { contentShape(Rectangle()).modifier(GraphTouches()) }
    func givesWay(to graph: String?) -> some View { modifier(GivesWay(graph: graph)) }
    /// `pick`: the point at 0 (the left edge) to 1.
    func touchable(_ graph: String, pick: @escaping (Double) -> Int?) -> some View {
        modifier(Touchable(graph: graph, pick: pick))
    }
}

/// A drag that starts sideways. SwiftUI's own stops the sheet from scrolling when a swipe starts on the graph, and Swift Charts'
/// `chartXSelection` ignores a tap and clears when the finger lifts.
private struct SidewaysPan: UIGestureRecognizerRepresentable {
    let at: (CGFloat) -> Void

    final class Coordinator: NSObject, UIGestureRecognizerDelegate {
        func gestureRecognizerShouldBegin(_ g: UIGestureRecognizer) -> Bool {
            guard let pan = g as? UIPanGestureRecognizer else { return true }
            let v = pan.velocity(in: pan.view)
            return abs(v.x) > abs(v.y)
        }
    }
    func makeCoordinator(converter: CoordinateSpaceConverter) -> Coordinator { Coordinator() }
    func makeUIGestureRecognizer(context: Context) -> UIPanGestureRecognizer {
        let pan = UIPanGestureRecognizer()
        pan.delegate = context.coordinator
        return pan
    }
    func handleUIGestureRecognizerAction(_ pan: UIPanGestureRecognizer, context: Context) {
        if pan.state == .began || pan.state == .changed { at(context.converter.localLocation.x) }
    }
}

/// The line, its dot and its pill, over a graph.
struct GraphMark: View {
    let x: CGFloat
    /// Where the line ends: the graph's foot, or the top of a bar.
    let foot: CGFloat
    /// Where it meets the graph; nil: no reading there.
    var dot: CGFloat? = nil
    let color: Color
    let value: String
    let when: String?
    let width: CGFloat

    /// Between the pill and the graph.
    private let gap: CGFloat = 6

    var body: some View {
        ZStack(alignment: .topLeading) {
            Path { p in
                p.move(to: CGPoint(x: x, y: -gap))
                p.addLine(to: CGPoint(x: x, y: foot))
            }
            .stroke(Theme.ink, style: StrokeStyle(lineWidth: 1.5, lineCap: .round))
            if let dot {
                Circle().fill(color).stroke(Theme.ink, lineWidth: 2)
                    .frame(width: Theme.Phone.dot, height: Theme.Phone.dot)
                    .position(x: x, y: dot)
            }
        }
        // Over the graph's own frame: beside the line in the stack, it would push the line down.
        .overlay(alignment: .topLeading) {
            HStack(alignment: .firstTextBaseline, spacing: 6) {
                Text(value).text(.title).foregroundStyle(Theme.ink)
                if let when { Text(when).text(.label).foregroundStyle(Theme.muted) }
            }
            .lineLimit(1).fixedSize()
            .padding(.horizontal, 10).padding(.vertical, 3)
            .background(Theme.cardEdge, in: Capsule())
            .alignmentGuide(.leading) { d in -max(0, min(width - d.width, x - d.width / 2)) }
            .alignmentGuide(.top) { d in d.height + gap }
        }
        .allowsHitTesting(false)
    }
}
