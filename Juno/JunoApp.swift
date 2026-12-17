import SwiftUI
#if canImport(JunoKit)
import JunoKit
#endif

@main
struct JunoApp: App {
    @UIApplicationDelegateAdaptor(AppDelegate.self) private var appDelegate
    @State private var ble = VanBLE()
    @State private var spaceBeam = SpaceBeam()
    @State private var remote = RemoteVan()
    @State private var hubLink = HubLink()
    @Environment(\.scenePhase) private var scenePhase

    var body: some Scene {
        WindowGroup {
            DashboardView(ble: ble, spaceBeam: spaceBeam, remote: remote, hubLink: hubLink)
                .onChange(of: scenePhase, initial: true) { _, phase in
                    if phase == .active {
                        startAll()
                        hubLink.foreground()
                        Notifications.shared.opened()  // this phone's badge to zero
                    } else if phase == .background {
                        if hubLink.enabled {
                            // Keep the hub's Bluetooth link (the notification backup); everything else stops.
                            ble.stop()
                            spaceBeam.stop()
                            remote.stop()
                            hubLink.background()
                        } else {
                            stopAll()
                        }
                    }
                }
                .onChange(of: hubLink.enabled) { _, _ in
                    // The Hub sheet's switch: restart everything the other way.
                    guard scenePhase == .active else { return }
                    stopAll()
                    startAll()
                    routeHeater()
                }
                .task(id: scenePhase) {
                    guard scenePhase == .active else { return }
                    let opened = Date.now
                    while !Task.isCancelled {
                        if hubLink.enabled {
                            // Through the hub: Bluetooth in the van, the server's live view otherwise.
                            remote.setLive(hubLink.update())
                        } else {
                            // Remote mode: when the phone hasn't heard any van device itself for 10 s,
                            // read through the hub instead. Back to Bluetooth as soon as one is heard.
                            let quietSince = ble.lastLocalAt ?? opened
                            remote.setLive(Date.now.timeIntervalSince(quietSince) > 10)
                        }
                        try? await Task.sleep(for: .seconds(2))
                    }
                }
                .onChange(of: remote.live, initial: true) { _, _ in routeHeater() }
                .onAppear {
                    Notifications.shared.server = remote
                    hubLink.bluetooth.install = Notifications.shared.install
                    Notifications.shared.onShownLocally = { [hubLink] episode in hubLink.bluetooth.sendTold(episode: episode) }
                    if !RemoteVan.useDemo { Notifications.shared.start() }
                    remote.onSnapshot = { [ble, spaceBeam] snapshot, at in
                        ble.applyRemote(snapshot, at: at)
                        if let d = snapshot.starlink, let readAt = VanSnapshot.readingDate(at: at, age: d.age) {
                            spaceBeam.applyRemote(d.summary, readAt: readAt, freshFor: d.freshS)
                        }
                    }
                    remote.onAck = { [ble] ack in ble.remoteHeaterAck(ack) }
                    // The hub over Bluetooth speaks the server's messages: same handling.
                    hubLink.bluetooth.onMessage = { [remote] message in remote.receive(message) }
                    // Settings are the hub's (notification switches): edits go to it.
                    remote.sendSettings = { [hubLink, remote] fields in
                        if hubLink.enabled { hubLink.sendSettings(fields, viaServer: remote) } else { remote.putSettings(fields) }
                    }
                }
        }
    }

    private func startAll() {
        remote.start()
        if hubLink.enabled {
            hubLink.start()  // the hub reads the devices and the dish; the phone leaves them alone
        } else {
            ble.start()
            spaceBeam.start()
        }
    }

    private func stopAll() {
        ble.stop()
        spaceBeam.stop()
        hubLink.stop()
        remote.stop()
    }

    /// Where heater commands go: through the hub (Bluetooth or the server) when reading through it,
    /// else the server only while remote mode is live.
    private func routeHeater() {
        if hubLink.enabled {
            ble.remoteHeater = { [hubLink, remote] in hubLink.send($0, viaServer: remote) }
        } else {
            ble.remoteHeater = remote.live ? { [remote] in remote.send($0) } : nil
        }
    }
}
