import ActivityKit
#if canImport(JunoKit)
import JunoKit
#endif
import SwiftUI
import WidgetKit

// Leveling, as the hub's Level page has it (approved mockup: "CarPlay"). The hub works it out; this draws it.

struct LevelingActivity: Widget {
    var body: some WidgetConfiguration {
        ActivityConfiguration(for: LevelingAttributes.self) { c in
            let now = LevelingNow(c.state.reading, old: c.isStale)
            LevelingCard(now: now).activityBackgroundTint(now.level ? Theme.forest : Theme.card)
        } dynamicIsland: { c in
            let now = LevelingNow(c.state.reading, old: c.isStale)
            return DynamicIsland {
                DynamicIslandExpandedRegion(.bottom) {
                    LevelingView(now: now, look: .island).padding(.horizontal, 8).environment(\.colorScheme, .dark)
                }
            } compactLeading: {
                LevelIcon(size: 18).foregroundStyle(now.level ? Theme.forest : Theme.muted)
                    .environment(\.colorScheme, .dark)
            } compactTrailing: {
                Text(now.short).text(.line, .black).foregroundStyle(now.level ? Theme.forest : Theme.ink)
                    .dynamicTypeSize(.large).environment(\.colorScheme, .dark)
            } minimal: {
                LevelIcon(size: 18).foregroundStyle(now.level ? Theme.forest : Theme.muted)
                    .environment(\.colorScheme, .dark)
            }
        }
        .supplementalActivityFamilies([.small])  // CarPlay's
    }
}

/// A reading as it's shown: with none, or an old one, a dash.
struct LevelingNow {
    let reading: HubLeveling?
    let level: Bool
    let nothing: String?

    init(_ r: HubLeveling?, old: Bool) {
        reading = old ? nil : r
        level = reading?.isLevel ?? false
        nothing = reading == nil ? "–" : reading?.nothing
    }

    var short: String { nothing ?? (level ? "Level" : reading?.biggerLean ?? "–") }
}

private struct LevelingCard: View {
    let now: LevelingNow
    @Environment(\.activityFamily) private var family

    var body: some View {
        if family == .small {
            ViewThatFits {
                LevelingView(now: now, look: .car).frame(minWidth: 192).padding(.horizontal, 13)
                LevelingNumbers(now: now).padding(.horizontal, 13)
            }
            .frame(maxWidth: .infinity, maxHeight: .infinity)
            .background(now.level ? Theme.forest : Theme.card)  // CarPlay shows the tint only faintly
            .environment(\.colorScheme, .dark)
        } else {
            LevelingView(now: now, look: .phone).padding(.horizontal, 19).padding(.vertical, 14)
        }
    }
}

struct LevelingView: View {
    struct Look {
        var van: CGFloat, width: CGFloat, badge: CGFloat
        var badgeText, word, value, big: Theme.PhoneText
        var gap: CGFloat
        var tight: CGFloat = -2  // between a lean's name and its number
        var onForest = true  // a level van's card is solid green

        static let car = Look(
            van: 69, width: 104, badge: 25, badgeText: .lead, word: .label, value: .sheetTitle, big: .smallValue,
            gap: 2,
            tight: -4)
        static let phone = Look(
            van: 122, width: 166, badge: 44, badgeText: .smallValue, word: .title, value: .sheetState, big: .value,
            gap: 6)
        static let island = Look(
            van: 104, width: 140, badge: 38, badgeText: .stateLine, word: .title, value: .smallValue, big: .extreme,
            gap: 6,
            onForest: false)
    }
    let now: LevelingNow
    let look: Look

    var body: some View {
        HStack(spacing: 8) {
            if let nothing = now.nothing {
                Text(nothing).text(look.value, .black).foregroundStyle(Theme.muted).oneLine()
            } else if now.level {
                LevelWord(size: look.big, onForest: look.onForest)
            } else if let r = now.reading {
                VStack(alignment: .leading, spacing: look.gap) {
                    axis(r.ends, "Front to back")
                    axis(r.head, "Head to foot")
                }
            }
            Spacer(minLength: 0)
            VanAbove(blocks: now.reading?.blocks ?? [], level: now.level, look: look)
        }
        .dynamicTypeSize(.large)  // iOS gives it a fixed height
    }

    private func axis(_ a: HubLeveling.Axis?, _ name: String) -> some View {
        VStack(alignment: .leading, spacing: look.tight) {
            Text(a?.level == true ? name : a?.word ?? "").text(look.word).foregroundStyle(Theme.muted)
            Text(a?.value ?? a?.word ?? "").text(look.value, .black)
                .foregroundStyle(a?.level == true ? Theme.forest : Theme.ink)
        }
        .oneLine()
    }
}

private struct LevelWord: View {
    let size: Theme.PhoneText
    var onForest = true

    var body: some View {
        HStack(spacing: 6) {
            Image(systemName: Theme.Icon.done)
            Text("Level")
        }
        .text(size, .black).oneLine().foregroundStyle(onForest ? Theme.background : Theme.forest)
    }
}

/// CarPlay's smallest size: the numbers only.
struct LevelingNumbers: View {
    let now: LevelingNow

    var body: some View {
        Group {
            if let nothing = now.nothing {
                Text(nothing).text(.smallValue, .black).foregroundStyle(Theme.muted)
            } else if now.level {
                LevelWord(size: .state)
            } else if let r = now.reading {
                VStack(spacing: 0) {
                    row(r.ends, "Front to back")
                    row(r.head, "Head to foot")
                }
            }
        }
        .oneLine().dynamicTypeSize(.large)
    }

    private func row(_ a: HubLeveling.Axis?, _ name: String) -> some View {
        HStack(alignment: .firstTextBaseline) {
            Text(a?.level == true ? name : a?.word ?? "").text(.age).foregroundStyle(Theme.muted)
            Spacer(minLength: 6)
            Text(a?.value ?? a?.word ?? "").text(.smallValue, .black)
                .foregroundStyle(a?.level == true ? Theme.forest : Theme.ink)
        }
    }
}

/// The hub's picture of the van from above, turned round: the front at the top and the driver on the left, as you sit.
private struct VanAbove: View {
    let blocks: [Int]
    let level: Bool
    let look: LevelingView.Look

    /// The hub's order (docs/MESSAGES.md, "Leveling").
    private static let tires: [(name: String, left: Bool, front: Bool)] = [
        ("Driver front", true, true), ("Driver rear", true, false),
        ("Passenger front", false, true), ("Passenger rear", false, false),
    ]

    var body: some View {
        // The picture is 202 x 376; everything on it is placed in those.
        let u = look.van / 376
        ZStack {
            ForEach(0..<4, id: \.self) { i in
                let n = high(i), t = Self.tires[i]
                RoundedRectangle(cornerRadius: 11 * u)
                    .fill(n > 0 ? Theme.teak : Theme.Phone.rubber)
                    .strokeBorder(n > 0 || level ? Theme.Phone.outline : Theme.Phone.tireEdge, lineWidth: 4 * u)
                    .frame(width: 34 * u, height: 70 * u)
                    .offset(x: (t.left ? -76 : 76) * u, y: (t.front ? -89 : 107) * u)
            }
            Image("vanTop").resizable().frame(width: 202 * u, height: 376 * u).rotationEffect(.degrees(180))
            if level {
                Image("lampTop").resizable().frame(width: 142 * u, height: 34 * u).rotationEffect(.degrees(180))
                    .offset(y: -149 * u)
            }
            ForEach(0..<4, id: \.self) { i in
                let n = high(i), t = Self.tires[i]
                if n > 0 {
                    Text("\(n)").text(look.badgeText, .black).foregroundStyle(Theme.background)
                        .frame(width: look.badge, height: look.badge)
                        .background(Theme.teak, in: RoundedRectangle(cornerRadius: look.badge * 0.3))
                        .offset(x: (t.left ? -1 : 1) * (look.width - look.badge) / 2, y: (t.front ? -89 : 107) * u)
                        .accessibilityLabel("\(t.name): \(n) high")
                }
            }
        }
        .frame(width: look.width, height: look.van)
        .padding(.leading, level ? -(look.width - 202 * u) / 2 : 0)  // no blocks to leave room for
    }

    private func high(_ i: Int) -> Int { i < blocks.count ? blocks[i] : 0 }
}
