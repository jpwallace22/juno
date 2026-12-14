import SwiftUI
import WatchKit

@main
struct JunoWatchApp: App {
    @WKApplicationDelegateAdaptor private var delegate: WatchDelegate
    @State private var ble = VanBLE()  // holds the readings; filled from the hub, never from the devices
    @State private var hub = WatchHub()
    @Environment(\.scenePhase) private var scenePhase

    var body: some Scene {
        WindowGroup {
            WatchRootView(ble: ble)
                .onChange(of: scenePhase, initial: true) { _, phase in
                    switch phase {
                    case .active:
                        GlanceBackground.shared.appBecameActive()
                        hub.start(ble)
                    case .background:
                        hub.stop()
                        GlanceBackground.shared.appWentToBackground(hubHeard: hub.bluetooth.lastHeard)
                    default: break
                    }
                }
                .onChange(of: ble.batteryUpdated) { _, _ in
                    if let b = ble.battery { SnapshotStore.record(percent: b.socPercent, amps: b.amps) }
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
                backgroundLog.notice("background refresh")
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
