import AppIntents
import SwiftUI
import WidgetKit

// The van at a glance, the fan off and the Level button, for CarPlay and the Home Screen (approved mockup: "CarPlay", "Widget").

struct VanEntry: TimelineEntry {
    var date: Date
    var state: WidgetState
}

struct VanProvider: TimelineProvider {
    /// iOS redraws a widget a limited number of times a day. A tap isn't counted.
    private static let reloadEvery: TimeInterval = 30 * 60

    func placeholder(in context: Context) -> VanEntry { VanEntry(date: .now, state: WidgetState()) }
    func getSnapshot(in context: Context, completion: @escaping (VanEntry) -> Void) {
        completion(VanEntry(date: .now, state: .load()))
    }
    func getTimeline(in context: Context, completion: @escaping (Timeline<VanEntry>) -> Void) {
        completion(Timeline(entries: Self.entries(.load(), now: .now), policy: .after(.now + Self.reloadEvery)))
    }

    /// One for each time the picture changes by itself: the age, by the minute and then by the hour, and the button.
    static func entries(_ state: WidgetState, now: Date) -> [VanEntry] {
        var times = [now]
        if let read = state.oldest {
            times += (1...59).map { read + 60 * Double($0) } + (1...24).map { read + 3600 * Double($0) }
        }
        times += [state.settles].compactMap(\.self) + state.fan.changes
        return Set(times).filter { $0 >= now }.sorted().map { at in
            var then = state
            if let settles = state.settles, at >= settles { then.leveling = .off }
            return VanEntry(date: at, state: then)
        }
    }
}

struct VanWidget: Widget {
    var body: some WidgetConfiguration {
        StaticConfiguration(kind: "Van", provider: VanProvider()) { entry in
            VanWidgetView(state: entry.state, now: entry.date)
                .containerBackground(Theme.card, for: .widget)  // iOS leaves it out in CarPlay
        }
        .configurationDisplayName("Juno")
        .description("Battery, inside and solar, the fan off and leveling")
        .supportedFamilies([.systemSmall])
    }
}

struct VanWidgetView: View {
    let state: WidgetState
    let now: Date
    @Environment(\.showsWidgetContainerBackground) private var onCard
    @Environment(\.colorScheme) private var scheme

    /// A widget's readings are rarely under a minute old: the age says so from then, and they fade when it's an hour.
    private static let fadesAfter: TimeInterval = 3600
    private var fresh: Freshness { Freshness(updated: state.oldest, staleAfter: 60, now: now) }
    private var fade: Double { !fresh.known || fresh.age >= Self.fadesAfter ? 0.6 : 1 }

    // CarPlay leaves the card out, so quiet things are see-through there: they have to work on any wallpaper.
    private var muted: Color { onCard ? Theme.muted : Theme.ink.opacity(0.75) }
    private var quiet: Color { onCard ? Theme.cardEdge : Theme.ink.opacity(0.16) }
    private var chosen: Color { onCard ? Theme.Phone.chosen : Theme.ink.opacity(0.32) }

    /// One grid for the readings and the buttons: two icon columns, each with its words. The Home Screen has less room.
    private struct Columns {
        var icon1, word1, icon2, word2: CGFloat
        static let car = Columns(icon1: 8, word1: 29, icon2: 80, word2: 101)
        static let home = Columns(icon1: 4, word1: 23, icon2: 68, word2: 87)
    }
    private var at: Columns { onCard ? .home : .car }

    var body: some View {
        VStack(spacing: 0) {
            Button(intent: RefreshReadings()) { readings }.buttonStyle(.plain)
            Spacer(minLength: 0)
            fanButton
            Spacer(minLength: 0)
            levelButton
        }
        // iOS's margin on the Home Screen is 16. CarPlay's is next to nothing, and it cuts off what's outside.
        .padding(onCard ? -6 : 0)
        .foregroundStyle(Theme.ink)
        .dynamicTypeSize(.large)  // it's a fixed size
        .environment(\.colorScheme, onCard ? scheme : .dark)
    }

    // MARK: Readings

    private var readings: some View {
        VStack(spacing: 0) {
            HStack(spacing: 0) {
                Text("Juno").text(.title, .black)
                Spacer(minLength: 0)
                AgeDot(fresh: fresh, color: Theme.forest, ink: muted)
            }
            .padding(.horizontal, at.icon1)
            .frame(height: 18)
            Spacer(minLength: 0)
            row(
                reading(state.battery, "%", Theme.Icon.battery, Theme.forest),
                reading(state.amps, "A", "bolt.fill", Theme.forest, format: { String(format: "%+.1f", $0) }))
            Spacer(minLength: 0)
            row(
                reading(state.solar, "W", Theme.Icon.solar, Theme.mustard),
                reading(state.inside, "°", Theme.Icon.inside, Theme.apricot))
        }
        .frame(maxHeight: onCard ? 72 : 79)  // so that the gaps in it are the same as the buttons'
        .contentShape(Rectangle())
    }

    private func row(_ first: some View, _ second: some View) -> some View {
        HStack(spacing: 0) {
            first.frame(width: at.icon2 - at.icon1, alignment: .leading)
            second.frame(maxWidth: .infinity, alignment: .leading)
        }
        .padding(.leading, at.icon1)
        .frame(height: 18)
    }

    private func reading(
        _ r: WidgetState.Reading?, _ unit: String, _ icon: String, _ color: Color,
        format: (Double) -> String = { String(format: "%.0f", $0) }
    ) -> some View {
        HStack(spacing: at.word1 - at.icon1 - 16) {
            Image(systemName: icon).text(.label).foregroundStyle(color).frame(width: 16)
            HStack(alignment: .firstTextBaseline, spacing: 0) {
                Text(verbatim: r.map { format($0.value) } ?? "—").text(.title, .heavy)
                    .foregroundStyle(Theme.level(r?.level.flatMap(HubLevel.init), good: Theme.ink))
                if r != nil {
                    Text(unit).text(unit == "°" ? .title : .age, unit == "°" ? .heavy : .bold)
                        .foregroundStyle(unit == "°" ? Theme.ink : muted)
                }
            }
            .oneLine()
            .opacity(fade)
        }
    }

    // MARK: Buttons

    @ViewBuilder private var fanButton: some View {
        let look = state.fan.look(at: now), solid = look == .on || look == .didntStop
        Button(intent: TurnFanOff()) {
            label(fanWord(look), fill: solid ? Theme.teal : quiet, edge: fanEdge(look)) {
                Image(systemName: Theme.Icon.fan).text(.age)
            }
            .foregroundStyle(solid ? Theme.background : look == .turningOff ? Theme.ink : muted)
        }
        .buttonStyle(.plain)
    }

    private func fanWord(_ look: FanOffButton.Look) -> String {
        switch look {
        case .unknown: "Fan —"
        case .on: "Turn fan off"
        case .off: "Fan off"
        case .turningOff: "Turning off…"
        case .didntStop: "Didn’t stop"
        }
    }

    private func fanEdge(_ look: FanOffButton.Look) -> Color? {
        switch look {
        case .turningOff: Theme.teal
        case .didntStop: Theme.rust
        default: nil
        }
    }

    @ViewBuilder private var levelButton: some View {
        let on = if case .on = state.leveling { true } else { false }
        let failed = if case .failed = state.leveling { true } else { false }
        Button(intent: SetLeveling(on: !on)) {
            label(failed ? "No hub" : on ? "Stop" : "Level", fill: on ? chosen : quiet, edge: failed ? Theme.rust : nil)
            {
                LevelIcon(size: 14)
            }
        }
        .buttonStyle(.plain)
    }

    /// 24 high, under the usual 64: CarPlay shows the widget at more than twice its size.
    private func label(_ word: String, fill: Color, edge: Color?, @ViewBuilder icon: () -> some View) -> some View {
        let shape = RoundedRectangle(cornerRadius: 8, style: .continuous)
        return HStack(spacing: at.word1 - at.icon1 - 16) {
            icon().frame(width: 16)
            Text(word).text(.age, .heavy).oneLine()
            Spacer(minLength: 0)
        }
        .padding(.horizontal, at.icon1)
        .frame(height: 24)
        .background(shape.fill(fill))
        .overlay { if let edge { shape.strokeBorder(edge, lineWidth: 2) } }
        .contentShape(Rectangle().inset(by: -3))
    }
}

/// A spirit level, as on the hub's dashboard. SF Symbols' own is another shape.
struct LevelIcon: View {
    let size: CGFloat

    var body: some View {
        let u = size / 24
        Path { p in
            p.addRoundedRect(in: CGRect(x: 2, y: 8, width: 20, height: 8), cornerSize: CGSize(width: 2, height: 2))
            p.addEllipse(in: CGRect(x: 10.4, y: 10.4, width: 3.2, height: 3.2))
            for x in [8.5, 15.5] {
                p.move(to: CGPoint(x: x, y: 8))
                p.addLine(to: CGPoint(x: x, y: 16))
            }
        }
        .applying(CGAffineTransform(scaleX: u, y: u))
        .stroke(style: StrokeStyle(lineWidth: 2 * u, lineCap: .round, lineJoin: .round))
        .frame(width: size, height: size)
    }
}
