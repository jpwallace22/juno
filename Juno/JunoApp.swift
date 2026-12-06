import SwiftUI
#if canImport(JunoKit)
import JunoKit
#endif

@main
struct JunoApp: App {
    @State private var ble = VanBLE()
    @State private var spaceBeam = SpaceBeam()
    @State private var remote = RemoteVan()
    @Environment(\.scenePhase) private var scenePhase

    var body: some Scene {
        WindowGroup {
            DashboardView(ble: ble, spaceBeam: spaceBeam, remote: remote)
                .onChange(of: scenePhase, initial: true) { _, phase in
                    if phase == .active { ble.start(); spaceBeam.start(); remote.start() }
                    else if phase == .background { ble.stop(); spaceBeam.stop(); remote.stop() }
                }
                .task(id: scenePhase) {
                    // Remote mode: when the phone hasn't heard any van device itself for 10 s, read
                    // through the hub instead. Back to Bluetooth as soon as a device is heard again.
                    guard scenePhase == .active else { return }
                    let opened = Date.now
                    while !Task.isCancelled {
                        let quietSince = ble.lastLocalAt ?? opened
                        remote.setLive(Date.now.timeIntervalSince(quietSince) > 10)
                        try? await Task.sleep(for: .seconds(2))
                    }
                }
                .onChange(of: remote.live, initial: true) { _, live in
                    ble.remoteHeater = live ? { [remote] in remote.send($0) } : nil
                }
                .onAppear {
                    remote.onSnapshot = { [ble, spaceBeam] snapshot, at in
                        ble.applyRemote(snapshot, at: at)
                        if let d = snapshot.starlink, let readAt = VanSnapshot.readingDate(at: at, age: d.age) {
                            spaceBeam.applyRemote(d.summary, readAt: readAt)
                        }
                    }
                    remote.onAck = { [ble] ack in ble.remoteHeaterAck(ack) }
                    ble.onHeard = { [remote] device in
                        if device == .battery || device == .heater { remote.alerts.presence.heard(device) }
                    }
                    // Tell the watch which propane sensor is ours (and the full mark) whenever they change.
                    let ble = ble
                    let share = { WatchLink.shared.sendPropane(sensorID: ble.propaneSensorID, fullMM: ble.propaneMeasuredFullMM) }
                    ble.onPropaneSettingsChanged = share
                    WatchLink.shared.start()
                    share()
                }
        }
    }
}
