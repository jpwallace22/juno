import SwiftUI
#if canImport(JunoKit)
import JunoKit
#endif

@main
struct JunoApp: App {
    @UIApplicationDelegateAdaptor(AppDelegate.self) private var appDelegate
    @State private var van = Van()
    @State private var spaceBeam = SpaceBeam()
    @State private var remote = RemoteVan()
    @State private var hubLink = HubLink()
    @Environment(\.scenePhase) private var scenePhase

    var body: some Scene {
        WindowGroup {
            DashboardView(van: van, spaceBeam: spaceBeam, remote: remote, hubLink: hubLink)
                .onChange(of: scenePhase, initial: true) { _, phase in
                    if phase == .active {
                        remote.start()
                        van.start()
                        hubLink.foreground()
                        Notifications.shared.opened()  // this phone's badge to zero
                    } else if phase == .background {
                        // Keep the hub's Bluetooth link (the notification backup); everything else stops.
                        van.stop()
                        hubLink.background()  // first: with Juno on screen, the server would be opened again
                        remote.stop()
                    }
                }
                .task(id: scenePhase) {
                    guard scenePhase == .active else { return }
                    while !Task.isCancelled {
                        remote.check()
                        hubLink.update(remote)
                        try? await Task.sleep(for: .seconds(2))
                    }
                }
                .onAppear {
                    Notifications.shared.server = remote
                    hubLink.bluetooth.install = Notifications.shared.install
                    Notifications.shared.onShownLocally = { [hubLink] episode in
                        hubLink.bluetooth.sendTold(episode: episode)
                    }
                    if !RemoteVan.useDemo { Notifications.shared.start() }
                    remote.onSnapshot = { [van, spaceBeam] snapshot, at in
                        van.apply(snapshot, at: at)
                        spaceBeam.apply(snapshot.usage, at: at)
                        if let d = snapshot.starlink, let readAt = VanSnapshot.readingDate(at: at, age: d.age) {
                            spaceBeam.apply(d.summary, readAt: readAt, freshFor: d.freshS, warning: d.warn)
                        }
                    }
                    remote.onAck = { [van, hubLink] ack in
                        hubLink.answered(ack.id)
                        van.ack(ack)
                    }
                    remote.onChange = { [hubLink, remote] in hubLink.update(remote) }
                    hubLink.bluetooth.onChange = { [hubLink, remote] in hubLink.update(remote) }
                    // Heater commands go through the hub: Bluetooth in the van, the server away.
                    if !van.demo {
                        van.remoteHeater = { [hubLink, remote] in hubLink.send($0, id: $1, viaServer: remote) }
                    }
                    if !van.demo {
                        van.remoteFan = { [hubLink, remote] in hubLink.send($0, id: $1, viaServer: remote) }
                    }
                    // The hub over Bluetooth speaks the server's messages: same handling.
                    hubLink.bluetooth.onMessage = { [remote] message in remote.receive(message) }
                    // Settings are the hub's (notification switches): edits go to it.
                    remote.sendSettings = { [hubLink, remote] fields in hubLink.sendSettings(fields, viaServer: remote)
                    }
                }
        }
    }
}
