import SwiftUI
import WidgetKit

/// Watch-face complication showing the battery charge from the last reading the watch app made.
/// Dims as soon as a background check finds the battery out of range. The timeline also contains
/// the moments the reading turns stale (1 h) and expires (12 h),
/// so it ages correctly without needing a reload.
struct BatteryEntry: TimelineEntry {
    let date: Date
    let snapshot: BatterySnapshot?

    var freshness: BatterySnapshot.Freshness { snapshot?.freshness(at: date) ?? .expired }
}

struct BatteryProvider: TimelineProvider {
    func placeholder(in context: Context) -> BatteryEntry {
        BatteryEntry(date: .now, snapshot: BatterySnapshot(percent: 86, amps: 4.2, date: .now))
    }

    func getSnapshot(in context: Context, completion: @escaping (BatteryEntry) -> Void) {
        completion(
            context.isPreview ? placeholder(in: context) : BatteryEntry(date: .now, snapshot: SnapshotStore.load()))
    }

    func getTimeline(in context: Context, completion: @escaping (Timeline<BatteryEntry>) -> Void) {
        let snap = SnapshotStore.load()
        var entries = [BatteryEntry(date: .now, snapshot: snap)]
        if let snap {
            for change in [snap.date + BatterySnapshot.staleAfter, snap.date + BatterySnapshot.expiredAfter]
            where change > .now {
                entries.append(BatteryEntry(date: change, snapshot: snap))
            }
        }
        completion(Timeline(entries: entries, policy: .never))  // the watch app reloads on new readings
    }
}

struct BatteryComplicationView: View {
    @Environment(\.widgetFamily) private var family
    let entry: BatteryEntry

    /// Grey once the reading can't be trusted (out of range, or over an hour old).
    private var tint: Color {
        guard let s = entry.snapshot else { return Theme.forest }
        if entry.freshness != .fresh { return Theme.muted }
        return Theme.level(s.level.flatMap(HubLevel.init), good: Theme.forest)
    }

    var body: some View {
        switch (family, entry.snapshot, entry.freshness) {
        case (_, nil, _), (_, _, .expired):
            away
        case (.accessoryRectangular, let s?, let f):
            rectangular(s, stale: f == .stale)
        case (.accessoryInline, let s?, _):
            Label("\(s.percent)% van", systemImage: "battery.100")
        case (.accessoryCorner, let s?, let f):
            Text("\(s.percent)%")
                .font(.system(.title3, design: .rounded).weight(.bold))
                .widgetCurvesContent()
                .widgetLabel {
                    Gauge(value: Double(s.percent), in: 0...100) { Text("Van") }
                        .tint(tint)
                }
                .opacity(f == .stale ? 0.5 : 1)
        case (_, let s?, let f):
            Gauge(value: Double(s.percent), in: 0...100) {
                Image(systemName: "battery.100")
            } currentValueLabel: {
                Text("\(s.percent)").font(.system(.body, design: .rounded).weight(.bold))
            }
            .gaugeStyle(.accessoryCircularCapacity)
            .tint(tint)
            .widgetAccentable()
            .opacity(f == .stale ? 0.5 : 1)
        }
    }

    /// No usable reading: out of range for 12+ hours, or never connected.
    @ViewBuilder private var away: some View {
        switch family {
        case .accessoryInline:
            Label("Van –", systemImage: "box.truck.fill")
        case .accessoryRectangular:
            VStack(alignment: .leading) {
                Label("Van", systemImage: "box.truck.fill").font(.headline).foregroundStyle(Theme.forest)
                Text(entry.snapshot.map { "Last seen \($0.percent)%" } ?? "Open Juno at the van")
                    .foregroundStyle(.secondary)
                if let s = entry.snapshot { Text(s.date, style: .relative).foregroundStyle(.secondary) }
            }
        default:
            ZStack {
                AccessoryWidgetBackground()
                VStack(spacing: 0) {
                    Image(systemName: "box.truck.fill").font(.body)
                    Text("–").font(.caption.weight(.bold))
                }
                .foregroundStyle(.secondary)
            }
        }
    }

    private func rectangular(_ s: BatterySnapshot, stale: Bool) -> some View {
        VStack(alignment: .leading, spacing: 1) {
            HStack(spacing: 4) {
                Image(systemName: "box.truck.fill")
                Text("Van battery")
            }
            .font(.headline).foregroundStyle(tint).widgetAccentable()
            Text("\(s.percent)%  \(abs(s.amps) < 0.05 ? "idle" : String(format: "%+.1f A", s.amps))")
                .font(.system(.body, design: .rounded).weight(.semibold).monospacedDigit())
            (Text(s.date, style: .relative) + Text(" ago"))
                .font(.caption).foregroundStyle(stale ? Theme.mustard : .secondary)
        }
        .frame(maxWidth: .infinity, alignment: .leading)
    }
}

@main
struct BatteryComplication: Widget {
    var body: some WidgetConfiguration {
        StaticConfiguration(kind: "VanBattery", provider: BatteryProvider()) { entry in
            BatteryComplicationView(entry: entry)
                .containerBackground(.clear, for: .widget)
        }
        .configurationDisplayName("Van battery")
        .description("Charge of the van battery.")
        .supportedFamilies([.accessoryCircular, .accessoryCorner, .accessoryRectangular, .accessoryInline])
    }
}

#Preview(as: .accessoryCircular) {
    BatteryComplication()
} timeline: {
    BatteryEntry(date: .now, snapshot: BatterySnapshot(percent: 86, amps: 4.2, date: .now))
    BatteryEntry(date: .now, snapshot: BatterySnapshot(percent: 86, amps: 4.2, date: .now - 2 * 3600))
    BatteryEntry(date: .now, snapshot: nil)
}
