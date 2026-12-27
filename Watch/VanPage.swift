#if canImport(JunoKit)
import JunoKit
#endif
import SwiftUI

/// The van's locks and engine (approved mockup: "Watch", page 4). The phone's buttons, with why one failed under all three.
/// They go to the server, so they work whatever way the hub is reached.
struct VanPage: View {
    let link: VanLink

    var body: some View {
        TimelineView(.periodic(from: .now, by: 1)) { ctx in
            VStack(spacing: 7) {
                button(.lock, Theme.Icon.lock, ctx.date)
                button(.unlock, Theme.Icon.unlock, ctx.date)
                button(.engine, Theme.Icon.power, ctx.date)
                // Always there, so nothing moves under a finger when it's needed.
                Text(failure(at: max(ctx.date, .now)) ?? " ")
                    .font(Theme.font(.detail, .semibold)).foregroundStyle(Theme.rust)
                    .lineLimit(1).minimumScaleFactor(0.7)
                    .padding(.top, -3)
                    .accessibilityHidden(true)  // the button says it
            }
        }
        .padding(.trailing, 8)  // clear the page dots
        .pageTitle("Van", Theme.peony)
    }

    private func button(_ b: VanControl.Button, _ icon: String, _ now: Date) -> some View {
        VanTap(link: link, button: b, now: now) { f in
            let own = f.look == .waiting || f.look == .done
            HStack(spacing: 6) {
                Image(systemName: icon)
                Text(word(f, b, at: max(now, .now))).lineLimit(1).minimumScaleFactor(0.7)
            }
            .font(.headline)
            .foregroundStyle(f.solid ? Theme.background : Theme.ink)
            .pill(f.solid ? Theme.peony : Theme.card, height: 48)
            .overlay(Capsule().strokeBorder(own || f.solid ? Theme.peony : Theme.Watch.chosen, lineWidth: 1))
        }
    }

    /// A failure is told underneath, so the button goes on saying what it does.
    private func word(_ f: VanControl.Face, _ b: VanControl.Button, at now: Date) -> String {
        switch f.look {
        case .waiting, .done: f.word
        case .failed: link.control.meaning(b, at: now).name + (b == .engine ? " engine" : "")
        case .idle: b != .engine ? f.word : f.note.map { "\(f.word), \($0)" } ?? "\(f.word) engine"
        }
    }

    /// The first, if two fail together: each button still says so to VoiceOver.
    private func failure(at now: Date) -> String? {
        VanControl.Button.allCases.map { link.control.face($0, at: now) }.first { $0.look == .failed }
            .map { f in [f.word, f.note.map(inLine)].compactMap { $0 }.joined(separator: ": ") }
    }

    /// "No internet" as the rest of a line: only Ram keeps its capital.
    private func inLine(_ s: String) -> String {
        s.hasPrefix("Ram ") ? s : s.prefix(1).lowercased() + s.dropFirst()
    }
}
