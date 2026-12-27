import AppIntents
import SwiftUI
import WidgetKit

// The van at a glance and the Level button, for CarPlay and the Home Screen (approved mockup: "CarPlay", "Widget").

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
        if let settles = state.settles { times.append(settles) }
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
        .description("Battery, inside and solar, and leveling")
        .supportedFamilies([.systemSmall])
    }
}

struct VanWidgetView: View {
    let state: WidgetState
    let now: Date

    /// A widget's readings are rarely under a minute old: the age says so from then, and they fade when it's an hour.
    private static let fadesAfter: TimeInterval = 3600
    private var fresh: Freshness { Freshness(updated: state.oldest, staleAfter: 60, now: now) }
    private var fade: Double { !fresh.known || fresh.age >= Self.fadesAfter ? 0.6 : 1 }

    var body: some View {
        VStack(spacing: 0) {
            Button(intent: RefreshReadings()) { readings }.buttonStyle(.plain)
            Spacer(minLength: 0)
            LevelButton(leveling: state.leveling)
        }
        .foregroundStyle(Theme.ink)
        .dynamicTypeSize(.large)  // it's a fixed size
    }

    private var readings: some View {
        VStack(spacing: 7) {
            HStack(alignment: .center, spacing: 6) {
                Image(systemName: Theme.Icon.battery).text(.lead).foregroundStyle(Theme.forest)
                number(state.battery, unit: "%", .value, .black, unitSize: .sheetTitle)
                Spacer(minLength: 0)
            }
            .padding(.bottom, -9)  // the room under the digits, so the age fits above them
            .frame(height: 44, alignment: .bottom)
            .overlay(alignment: .topTrailing) { AgeDot(fresh: fresh, color: Theme.forest).offset(y: -3) }
            HStack(spacing: 0) {
                small(Theme.Icon.inside, Theme.apricot, state.inside, unit: "°", unitSize: .lead)
                Spacer(minLength: 4)
                small(Theme.Icon.solar, Theme.mustard, state.solar, unit: " W", unitSize: .age)
            }
        }
        .fixedSize(horizontal: false, vertical: true)
        .contentShape(Rectangle())
    }

    private func small(
        _ icon: String, _ color: Color, _ r: WidgetState.Reading?, unit: String, unitSize: Theme.PhoneText
    ) -> some View {
        HStack(spacing: 4) {
            Image(systemName: icon).text(.title).foregroundStyle(color)
            number(r, unit: unit, .lead, .heavy, unitSize: unitSize)
        }
    }

    private func number(
        _ r: WidgetState.Reading?, unit: String, _ size: Theme.PhoneText, _ weight: Font.Weight,
        unitSize: Theme.PhoneText
    ) -> some View {
        HStack(alignment: .firstTextBaseline, spacing: 0) {
            Text(verbatim: r.map { "\($0.value)" } ?? "—").text(size, weight)
                .foregroundStyle(Theme.level(r?.level.flatMap(HubLevel.init), good: Theme.ink))
            if r != nil {
                Text(unit).text(unitSize, .heavy).foregroundStyle(unit == "°" ? Theme.ink : Theme.muted)
            }
        }
        .oneLine()
        .opacity(fade)
    }
}

private struct LevelButton: View {
    let leveling: WidgetState.Leveling

    private var on: Bool { if case .on = leveling { true } else { false } }
    private var failed: Bool { if case .failed = leveling { true } else { false } }
    private var shape: RoundedRectangle {
        RoundedRectangle(cornerRadius: Theme.Phone.sectionRadius, style: .continuous)
    }

    var body: some View {
        Button(intent: SetLeveling(on: !on)) {
            HStack(spacing: 8) {
                LevelIcon(size: 24)
                Text(failed ? "No hub" : on ? "Stop" : "Level").text(.sheetTitle, .black).oneLine()
            }
            .frame(maxWidth: .infinity)
            .frame(height: 46)  // under the usual 64, so the readings fit
            .background(shape.fill(on ? Theme.Phone.chosen : Theme.cardEdge))
            .overlay { if failed { shape.strokeBorder(Theme.rust, lineWidth: 2) } }
            .contentShape(shape)
        }
        .buttonStyle(.plain)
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
