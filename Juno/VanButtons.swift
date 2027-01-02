#if canImport(JunoKit)
import JunoKit
#endif
import SwiftUI

/// Lock, Unlock and Start on the home screen (approved mockups: "Phone", "Lock and start"): bare until one has something to say. One tap does it. Whether the van
/// is locked isn't shown: Ram doesn't say.
struct VanButtons: View {
    let link: VanLink
    let now: Date

    var body: some View {
        HStack(spacing: Theme.Size.cardGap) {
            VanButton(link: link, button: .lock, icon: Theme.Icon.lock, now: now)
            VanButton(link: link, button: .unlock, icon: Theme.Icon.unlock, now: now)
            VanButton(link: link, button: .engine, icon: Theme.Icon.power, now: now)
        }
        .fixedSize(horizontal: false, vertical: true)
    }
}

private struct VanButton: View {
    let link: VanLink
    let button: VanControl.Button
    let icon: String
    let now: Date

    var body: some View { VanTap(link: link, button: button, now: now) { label($0) } }

    private func label(_ f: VanControl.Face) -> some View {
        let failed = f.look == .failed, own = f.look == .waiting || f.look == .done
        let shape = RoundedRectangle(cornerRadius: Theme.Size.cardRadius, style: .continuous)
        return VStack(spacing: 2) {
            if f.note == nil {
                Image(systemName: f.look == .done ? Theme.Icon.done : icon).text(.sheetTitle, .bold).frame(
                    minHeight: 24
                )
                .foregroundStyle(Theme.peony)
            }
            Text(f.word).text(.title, .heavy).foregroundStyle(f.solid ? Theme.Phone.onVan : Theme.ink)
            if let note = f.note {
                Text(note).text(.age).foregroundStyle(f.solid ? Theme.Phone.onVan : Theme.rust)
            }
        }
        .oneLine()
        .padding(.horizontal, 4).padding(.vertical, 8)
        .frame(maxWidth: .infinity, minHeight: Theme.Size.touchTarget, maxHeight: .infinity)
        .background(f.solid ? Theme.peony : .clear, in: shape)
        .overlay(
            shape.strokeBorder(
                failed ? Theme.rust : own || f.solid ? Theme.peony : .clear, lineWidth: failed || own ? 2 : 1)
        )
        .contentShape(shape)
    }
}
