import SwiftUI
import WatchKit

@main
struct JunoWatchApp: App {
    @WKApplicationDelegateAdaptor private var delegate: WatchDelegate
    @State private var van = Van()  // the readings, from the hub
    @State private var hub = WatchHub()
    @State private var vanLink = VanLink(from: "watch")
    @Environment(\.scenePhase) private var scenePhase

    var body: some Scene {
        WindowGroup {
            WatchRootView(van: van, day: Van.useDemo ? .demo : hub.day, vanLink: vanLink)
                .onChange(of: scenePhase, initial: true) { _, phase in
                    if phase != .active { van.sendWaiting() }  // before any way to the hub closes
                    switch phase {
                    case .active:
                        GlanceBackground.shared.appBecameActive()
                        if Van.useDemo { van.start() } else { hub.start(van) }
                        vanLink.start()
                    case .background:
                        van.stop()
                        hub.stop()
                        vanLink.stop()
                        GlanceBackground.shared.appWentToBackground(hubHeard: hub.bluetooth.lastHeard)
                    default: break
                    }
                }
                .onChange(of: van.batteryUpdated) { _, _ in
                    if let b = van.battery {
                        SnapshotStore.record(percent: b.socPercent, amps: b.amps, level: van.batteryLevel?.rawValue)
                    }
                }
        }
    }
}

final class WatchDelegate: NSObject, WKApplicationDelegate {
    func applicationDidFinishLaunching() {
        _ = GlanceBackground.shared
        GlanceBackground.scheduleRefresh()
    }

    func handle(_ backgroundTasks: Set<WKRefreshBackgroundTask>) {
        for task in backgroundTasks {
            if let refresh = task as? WKApplicationRefreshBackgroundTask {
                Log.note("background refresh")
                refresh.expirationHandler = { DispatchQueue.main.async { GlanceBackground.shared.outOfTime() } }
                GlanceBackground.shared.readOnce {
                    GlanceBackground.scheduleRefresh()
                    refresh.setTaskCompletedWithSnapshot(false)
                }
            } else {
                task.setTaskCompletedWithSnapshot(false)
            }
        }
    }
}
