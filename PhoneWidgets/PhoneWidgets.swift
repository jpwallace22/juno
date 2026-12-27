import ActivityKit
import SwiftUI
import WidgetKit

@main
struct PhoneWidgets: WidgetBundle {
    var body: some Widget {
        VanWidget()
        LevelingActivity()
    }
}

// A plain test of leveling in CarPlay, not the approved design (that's on the canvas's CarPlay page).

struct VanEntry: TimelineEntry {
    var date: Date
    var state: WidgetState
}

struct VanProvider: TimelineProvider {
    func placeholder(in context: Context) -> VanEntry { VanEntry(date: .now, state: WidgetState()) }
    func getSnapshot(in context: Context, completion: @escaping (VanEntry) -> Void) {
        completion(VanEntry(date: .now, state: .load()))
    }
    func getTimeline(in context: Context, completion: @escaping (Timeline<VanEntry>) -> Void) {
        let state = WidgetState.load()
        var entries = [VanEntry(date: .now, state: state)]
        if case .on(let since) = state.leveling {
            let end = since + WidgetState.levelingAtMost
            entries.append(VanEntry(date: max(end, .now + 1), state: WidgetState()))
        }
        completion(Timeline(entries: entries, policy: .never))  // Juno reloads it when leveling changes
    }
}

struct VanWidget: Widget {
    var body: some WidgetConfiguration {
        StaticConfiguration(kind: "Van", provider: VanProvider()) { entry in
            VanWidgetView(state: entry.state).containerBackground(Theme.card, for: .widget)
        }
        .configurationDisplayName("Juno")
        .description("Leveling (a test)")
        .supportedFamilies([.systemSmall])
    }
}

struct VanWidgetView: View {
    let state: WidgetState

    private var on: Bool { if case .on = state.leveling { true } else { false } }
    private var word: String {
        switch state.leveling {
        case .off: "Level"
        case .on: "Stop"
        case .failed: "No hub"
        }
    }

    var body: some View {
        VStack {
            Text("Test").font(.caption).foregroundStyle(Theme.muted)
            Button(intent: SetLeveling(on: !on)) {
                Text(word).font(.title2.bold()).frame(maxWidth: .infinity, maxHeight: .infinity)
            }
            .tint(on ? Theme.forest : Theme.ink)
        }
    }
}

struct LevelingActivity: Widget {
    var body: some WidgetConfiguration {
        ActivityConfiguration(for: LevelingAttributes.self) { c in
            LevelingTest(started: c.attributes.started, state: c.state, old: c.isStale).padding()
                .activityBackgroundTint(Theme.card)
        } dynamicIsland: { c in
            DynamicIsland {
                DynamicIslandExpandedRegion(.center) {
                    LevelingTest(started: c.attributes.started, state: c.state, old: c.isStale)
                }
            } compactLeading: {
                Text("Test")
            } compactTrailing: {
                Text(c.isStale ? "—" : c.state.reading?.head?.value ?? c.state.reading?.head?.word ?? "—")
            } minimal: {
                Text(c.isStale ? "—" : "T")
            }
        }
        .supplementalActivityFamilies([.small])
    }
}

/// The hub's words and blocks, and two clocks: the timer runs by itself, the other is when the last reading came.
struct LevelingTest: View {
    let started: Date
    let state: LevelingAttributes.ContentState
    let old: Bool

    private func line(_ a: HubLeveling.Axis?) -> String {
        guard !old, let a else { return "—" }
        return [a.word, a.value].compactMap(\.self).joined(separator: " ")
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 2) {
            Text(line(state.reading?.head)).font(.headline)
            Text(line(state.reading?.ends)).font(.headline)
            Text(old ? "—" : (state.reading?.blocks ?? []).map(String.init).joined(separator: " "))
            HStack {
                Text(started, style: .timer).frame(maxWidth: 60, alignment: .leading)
                Text(state.at, format: .dateTime.hour().minute().second())
            }
            .font(.caption.monospacedDigit()).foregroundStyle(Theme.muted)
        }
        .foregroundStyle(Theme.ink)
        .frame(maxWidth: .infinity, alignment: .leading)
    }
}
