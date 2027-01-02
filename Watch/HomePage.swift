#if canImport(JunoKit)
import JunoKit
#endif
import SwiftUI

/// The first page (approved mockup: "Watch"): the van at a glance. It shows what the hub sends and works nothing out.
struct HomePage: View {
    let van: Van
    let day: HubDay?
    /// The heater's and the fan's tiles open their pages.
    let open: (WatchPage) -> Void

    var body: some View {
        TimelineView(.periodic(from: .now, by: 1)) { ctx in
            let fresh = { (d: Date?, device: Van.Device) in
                Freshness(updated: d, staleAfter: van.staleAfter(device), now: ctx.date)
            }
            VStack(spacing: 6) {
                HStack(spacing: 5) {
                    inside(fresh(van.heaterUpdated, .heater))
                    battery(fresh(van.batteryUpdated, .battery))
                }
                HStack(spacing: 5) {
                    tile(
                        "Heater", Theme.Icon.heater, van.heaterState, Theme.apricot, fresh(van.heaterUpdated, .heater),
                        page: .heater)
                    tile("Fan", Theme.Icon.fan, van.fanState, Theme.teal, fresh(van.fanUpdated, .fan), page: .fan)
                }
                VStack(spacing: 5) {
                    HStack(spacing: 5) {
                        reading(
                            "Solar", Theme.Icon.solar, Theme.mustard, van.solar?.pvWatts.map { "\($0) W" },
                            fresh(van.solarUpdated, .solar),
                            backdrop: van.solar.map { _ in
                                .init(kind: .sun(day?.solar?.today, height: 26), color: Theme.Watch.solarFill)
                            })
                        reading(
                            "Fridge", Theme.Icon.fridge, Theme.glacier,
                            van.fridge?.temperatureF.map { String(format: "%.0f°", $0) },
                            color: van.fridgeState.map { $0 == "cold" ? Theme.ink : Theme.fridge(state: $0) },
                            fresh(van.fridgeUpdated, .fridge),
                            backdrop: van.fridge.map { _ in
                                .init(kind: .day(day?.fridge, minSpan: 4, height: 15), color: Theme.Watch.fridgeFill)
                            })
                    }
                    HStack(spacing: 5) {
                        reading(
                            "Propane", Theme.Icon.propane, Theme.teak,
                            van.propaneFraction.map { String(format: "%.0f%%", $0 * 100) },
                            color: Theme.level(van.propaneLevel, good: Theme.ink), fresh(van.propaneUpdated, .propane),
                            backdrop: van.propaneFraction.map {
                                .init(
                                    kind: .up($0),
                                    color: Theme.levelFill(
                                        van.propaneLevel, good: Theme.Watch.propaneFill, low: Theme.Watch.lowFill))
                            })
                        reading(
                            "Air", Theme.Icon.air, Theme.muted, van.air.map { $0.word ?? "\($0.co2)" },
                            color: Theme.level(van.airLevel, good: Theme.ink), fresh(van.airUpdated, .air))
                    }
                }
            }
        }
        .padding(.trailing, 8)  // clear the page dots
        .pageTitle("Juno", Theme.ink)
    }

    // MARK: Inside and the battery

    private func inside(_ fresh: Freshness) -> some View {
        big(van.heaterSensors?.roomTemp.map { "\($0)°" }, Theme.ink, fresh) {
            Text(fresh.old ? "Inside \(shortAge(fresh.age))" : "Inside")
        }
    }

    private func battery(_ fresh: Freshness) -> some View {
        big(van.battery.map { "\($0.socPercent)%" }, Theme.level(van.batteryLevel, good: Theme.ink), fresh) {
            Image(systemName: Theme.Icon.battery).foregroundStyle(Theme.forest).accessibilityLabel("Battery")
            if fresh.old {
                Text(shortAge(fresh.age))
            } else if van.battery != nil {
                RunsOutText(runsOut: van.batteryRunsOut, color: Theme.muted, signWidth: 18)
            }
        }
    }

    private func big(
        _ value: String?, _ color: Color, _ fresh: Freshness, @ViewBuilder _ under: () -> some View
    ) -> some View {
        VStack(alignment: .leading, spacing: 2) {
            Text(value ?? "—")
                .font(Theme.font(.big, .black).monospacedDigit())
                .lineLimit(1).minimumScaleFactor(0.7)  // 100% is a little smaller
                .foregroundStyle(value == nil ? Theme.muted : color)
                .opacity(fresh.fade)
                .frame(height: 34)
            HStack(spacing: 4) { under() }
                .font(Theme.font(.detail)).foregroundStyle(Theme.muted).lineLimit(1).minimumScaleFactor(0.8)
                .frame(height: 14)
        }
        .padding(.leading, 8)
        .frame(maxWidth: .infinity, alignment: .leading)
        .accessibilityElement(children: .combine)
    }

    // MARK: The heater and the fan

    /// Its state first. Solid colour means it's running, as on the phone and the hub.
    private func tile(
        _ name: String, _ icon: String, _ state: DeviceState, _ own: Color, _ fresh: Freshness, page: WatchPage
    ) -> some View {
        let paint = StatePaint(state, old: fresh.old, own: own, onOwn: Theme.background)
        let shape = RoundedRectangle(cornerRadius: 15, style: .continuous)
        return Button {
            open(page)
        } label: {
            VStack(alignment: .leading, spacing: 0) {
                HStack(spacing: 4) {
                    Image(systemName: icon)
                    Text(name)
                    Spacer(minLength: 0)
                    if fresh.old { Text(shortAge(fresh.age)).foregroundStyle(paint.detail) }
                }
                .font(Theme.font(.detail)).foregroundStyle(paint.head)
                .frame(height: 14)
                Text(state.word).font(Theme.font(.state, .black)).foregroundStyle(paint.ink)
                    .minimumScaleFactor(0.7).opacity(fresh.fade)
                    .frame(height: 20)
                // Only the start of a fault fits, "Fault 14": its page has the rest.
                Text(state.line ?? state.note.map { String($0.prefix { $0 != ":" }) } ?? "")
                    .font(Theme.font(.detail)).foregroundStyle(paint.detail)
                    .minimumScaleFactor(0.7).opacity(fresh.fade)
                    .frame(height: 14)
            }
            .lineLimit(1)
            .padding(.horizontal, 10)
            .frame(maxWidth: .infinity, minHeight: 59, maxHeight: 59, alignment: .leading)
            .background(paint.fill, in: shape)
            .overlay(shape.strokeBorder(paint.edge, lineWidth: 2))
            .contentShape(shape)
        }
        .buttonStyle(.plain)
        .accessibilityElement(children: .combine)
    }

    // MARK: The rest

    private func reading(
        _ name: String, _ icon: String, _ tint: Color, _ value: String?, color: Color? = nil, _ fresh: Freshness,
        backdrop: Backdrop? = nil
    ) -> some View {
        let shape = RoundedRectangle(cornerRadius: 12, style: .continuous)
        return HStack(spacing: 3) {
            Image(systemName: icon).foregroundStyle(tint).accessibilityLabel(name)
            Spacer(minLength: 0)
            if fresh.old { Text(shortAge(fresh.age)).font(Theme.font(.detail)).foregroundStyle(Theme.muted) }
            Text(value ?? "—")
                .foregroundStyle(value == nil ? Theme.muted : color ?? Theme.ink)
                .minimumScaleFactor(0.7).opacity(fresh.fade)
        }
        .font(Theme.font(.reading).monospacedDigit())
        .lineLimit(1)
        .padding(.horizontal, 10)
        .frame(maxWidth: .infinity, minHeight: 31, maxHeight: 31)
        .background { backdrop.opacity(fresh.fade).clipShape(shape) }
        .background(Theme.card, in: shape)
        .accessibilityElement(children: .combine)
    }
}
