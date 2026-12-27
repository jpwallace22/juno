import ActivityKit
import Foundation
import WidgetKit
#if canImport(JunoKit)
import JunoKit
#endif

/// Leveling on the phone: started from the widget (in CarPlay, with the phone locked), shown by a Live Activity that draws what
/// the hub sends. The hub's messages wake Juno in the background. The Live Activity is the record that it's on: it outlives Juno.
/// Over Bluetooth only (docs/MESSAGES.md, "Leveling").
@MainActor
final class Leveling {
    private typealias Live = Activity<LevelingAttributes>

    private let hub: HubBLE
    private let widget: WidgetFeed
    private var ask = LevelingAsk()
    private var live: Live?
    private var watching: Task<Void, Never>?
    // For the log
    private var readings = 0
    private var lastAt = Date.now
    private var longestGap: TimeInterval = 0

    /// A press fails if the hub hasn't answered by then.
    private static let answerWithin: Duration = .seconds(5)
    private static let gapWorthLogging: TimeInterval = 3

    init(hub: HubBLE, widget: WidgetFeed) {
        self.hub = hub
        self.widget = widget
        hub.onLeveling = { [weak self] m in MainActor.assumeIsolated { self?.heard(m) } }
        hub.levelingNow = { [weak self] in MainActor.assumeIsolated { self?.ask.now ?? LevelingAsk().now } }
    }

    /// Before Bluetooth starts. If iOS started Juno again while leveling was on, carry on with it.
    func launched() {
        guard let left = Live.activities.first(where: { $0.activityState == .active || $0.activityState == .stale })
        else {
            if case .on = WidgetState.load().leveling { show(.off) }
            return
        }
        ask.pickUp(id: left.attributes.id)
        follow(left)
        Log.info("leveling: picked up again after Juno was started")
    }

    func set(_ on: Bool) async {
        if on { await start() } else { stop("stopped") }
        // iOS draws the widget again after a tap: with new readings, if the hub is there.
        if !Van.useDemo, hub.state == .signedIn { _ = await widget.askHub() }
    }

    private func start() async {
        guard ask.id == nil else { return }  // a second tap on Level
        let id = String(UUID().uuidString.prefix(8)).lowercased()
        do {
            let new = try Live.request(
                attributes: LevelingAttributes(id: id), content: .init(state: .init(reading: nil), staleDate: nil))
            ask.start(id: id)
            follow(new)
        } catch {
            Log.warn("leveling: iOS didn't start the Live Activity (\(error.localizedDescription))")
            return show(.failed(at: .now))
        }
        if Van.useDemo {
            demo(id)
        } else {
            hub.start()
            hub.sendLeveling(ask.now)  // or, if it isn't signed in yet, when it is
        }
        let deadline = ContinuousClock.now + Self.answerWithin
        while ask.id == id, !ask.answered, ContinuousClock.now < deadline {
            try? await Task.sleep(for: .milliseconds(50))
        }
        guard ask.id == id else { return }  // stopped meanwhile
        if ask.answered {
            Log.info("leveling: started")
            show(.on(since: .now))
        } else {
            Log.warn("leveling: no answer from the hub in 5 s (Bluetooth: \(hub.state)), not started")
            end()
            show(.failed(at: .now))
        }
    }

    private func stop(_ why: String) {
        if ask.id != nil { Log.info("leveling: \(why), \(summary)") }
        end()
        show(.off)
    }

    /// Takes it off the screens, and tells the hub: now, or at the next sign-in.
    private func end() {
        hub.sendLeveling(ask.stop())
        takeDown()
    }

    private func takeDown() {
        watching?.cancel()
        watching = nil
        guard let old = live else { return }
        live = nil
        Task { await old.end(nil, dismissalPolicy: .immediate) }
    }

    private func heard(_ m: HubLeveling) {
        switch ask.heard(m) {
        case .nothing: break
        case .over(let why):
            Log.info("leveling: over (\(why)), \(summary)")
            takeDown()
            show(.off)
        case .reading(let reading):
            let now = Date.now, gap = now.timeIntervalSince(lastAt)
            if readings > 0, gap > Self.gapWorthLogging {
                Log.info(String(format: "leveling: %.1f s without a reading", gap))
            }
            if readings > 0 { longestGap = max(longestGap, gap) }
            readings += 1
            lastAt = now
            let content = ActivityContent(
                state: LevelingAttributes.ContentState(reading: reading),
                staleDate: reading.freshS.map { now + $0 })
            Task { [live] in await live?.update(content) }
        }
    }

    /// Notices when it's swiped away.
    private func follow(_ activity: Live) {
        live = activity
        readings = 0
        longestGap = 0
        watching = Task { [weak self] in
            for await state in activity.activityStateUpdates where state == .dismissed || state == .ended {
                guard !Task.isCancelled, let self, self.ask.id == activity.attributes.id else { return }
                return self.stop("taken off the screen")
            }
        }
    }

    private func show(_ leveling: WidgetState.Leveling) {
        guard WidgetState.load().leveling != leveling else { return }
        WidgetState.update { $0.leveling = leveling }
        WidgetCenter.shared.reloadAllTimelines()
    }

    private var summary: String { String(format: "%d readings, at most %.1f s apart", readings, longestGap) }

    /// The Simulator has no hub: made-up readings, so nothing reaches the van.
    private func demo(_ id: String) {
        Task {
            for i in 0..<120 where ask.id == id {
                let lean = max(0, 0.9 - Double(i) / 20), level = lean < 0.2
                heard(
                    HubLeveling(
                        id: id, on: true, why: nil,
                        head: .init(
                            word: level ? "Level" : "Head up", value: level ? nil : String(format: "%.1f°", lean),
                            level: level),
                        ends: .init(word: "Level", value: nil, level: true),
                        blocks: level ? [0, 0, 0, 0] : [0, 0, 1, 1], freshS: 5))
                try? await Task.sleep(for: .seconds(1))
            }
        }
    }
}
