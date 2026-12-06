import SwiftUI
import WatchKit

@main
struct JunoWatchApp: App {
    @WKApplicationDelegateAdaptor private var delegate: WatchDelegate
    @State private var ble = VanBLE()
    @Environment(\.scenePhase) private var scenePhase

    var body: some Scene {
        WindowGroup {
            WatchRootView(ble: ble)
                .onChange(of: scenePhase, initial: true) { _, phase in
                    switch phase {
                    case .active:
                        BatteryBackground.shared.appBecameActive()
                        ble.start()
                    case .background:
                        ble.stop()
                        BatteryBackground.shared.appWentToBackground(batterySeen: ble.batteryUpdated)
                    default: break
                    }
                }
                .onAppear { PhoneLink.shared.start(ble: ble) }
                .onChange(of: ble.batteryUpdated) { _, _ in
                    if let b = ble.battery { SnapshotStore.record(percent: b.socPercent, amps: b.amps) }
                }
        }
    }
}

final class WatchDelegate: NSObject, WKApplicationDelegate {
    func applicationDidFinishLaunching() {
        _ = BatteryBackground.shared
        BatteryBackground.scheduleRefresh()
    }

    func handle(_ backgroundTasks: Set<WKRefreshBackgroundTask>) {
        for task in backgroundTasks {
            if let refresh = task as? WKApplicationRefreshBackgroundTask {
                backgroundLog.notice("background refresh")
                BatteryBackground.shared.readOnce {
                    BatteryBackground.scheduleRefresh()
                    refresh.setTaskCompletedWithSnapshot(false)
                }
            } else {
                task.setTaskCompletedWithSnapshot(false)
            }
        }
    }
}
