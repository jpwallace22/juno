import AppIntents
import SwiftUI
import WidgetKit
#if canImport(JunoKit)
import JunoKit
#endif

@main
struct JunoApp: App {
    @UIApplicationDelegateAdaptor(AppDelegate.self) private var appDelegate
    @Environment(\.scenePhase) private var scenePhase

    private var van: Van { appDelegate.van }
    private var remote: RemoteVan { appDelegate.remote }
    private var hubLink: HubLink { appDelegate.hubLink }

    var body: some Scene {
        WindowGroup {
            DashboardView(
                van: van, spaceBeam: appDelegate.spaceBeam, remote: remote, hubLink: hubLink,
                vanLink: appDelegate.vanLink
            )
            .onChange(of: scenePhase, initial: true) { _, phase in
                if phase != .active { van.sendWaiting() }  // before any way to the hub closes
                if phase == .active {
                    remote.start()
                    van.start()
                    hubLink.foreground()
                    appDelegate.vanLink.start()
                    Notifications.shared.opened()  // this phone's badge to zero
                } else if phase == .background {
                    // Keep the hub's Bluetooth link (the notification backup); everything else stops.
                    van.stop()
                    appDelegate.weather.stop()
                    hubLink.background()  // first: with Juno on screen, the server would be opened again
                    remote.stop()
                    appDelegate.vanLink.stop()
                    WidgetCenter.shared.reloadAllTimelines()  // the readings Juno just had
                }
            }
            .task(id: scenePhase) {
                guard scenePhase == .active else { return }
                while !Task.isCancelled {
                    remote.check()
                    hubLink.update(remote)
                    if !RemoteVan.useDemo { appDelegate.weather.check() }
                    try? await Task.sleep(for: .seconds(2))
                }
            }
        }
    }
}

/// What Juno is made of, wired up when it launches. iOS also launches it in the background, with nothing on screen, for a message
/// from the hub over Bluetooth (the notification backup): the link has to be there again before launching ends, or the message is lost.
final class AppDelegate: NSObject, UIApplicationDelegate {
    let van = Van()
    let spaceBeam = SpaceBeam()
    let remote = RemoteVan()
    let hubLink = HubLink()
    let vanLink = VanLink(from: "phone \(Notifications.shared.install.prefix(8))")
    private(set) lazy var weather = VanWeather(hub: hubLink.bluetooth)
    private(set) lazy var widget = WidgetFeed(link: hubLink, remote: remote)
    private(set) lazy var leveling = Leveling(hub: hubLink.bluetooth, widget: widget)

    func application(
        _ application: UIApplication,
        didFinishLaunchingWithOptions options: [UIApplication.LaunchOptionsKey: Any]? = nil
    ) -> Bool {
        Log.info("app: started")  // with no "opened" after it, by iOS in the background
        connect()
        let level = leveling, widget = widget
        level.launched()
        AppDependencyManager.shared.add(
            dependency: WidgetActions(
                level: { await level.set($0) }, refresh: { await widget.refresh() },
                fanOff: { await widget.fanOff() }))
        let siri = SiriVan(van: van, remote: remote, hubLink: hubLink, vanLink: vanLink)
        AppDependencyManager.shared.add(dependency: siri)
        if !RemoteVan.useDemo { Notifications.shared.start() }
        if RemoteVan.useDemo, ProcessInfo.processInfo.arguments.contains("-demoLeveling") {
            Task { await level.set(true) }
        }
        _ = weather  // hears the hub's first welcome
        hubLink.launched()
        return true
    }

    private func connect() {
        Notifications.shared.server = remote
        hubLink.bluetooth.install = Notifications.shared.install
        Notifications.shared.onShownLocally = { [hubLink] id, episode in
            hubLink.bluetooth.sendTold(id: id, episode: episode)
        }
        remote.onSnapshot = { [van, spaceBeam, widget, hubLink] snapshot, at, written in
            hubLink.heard(snapshot, at: at, written: written)
            van.apply(snapshot, at: at, written: written)
            widget.heard(snapshot, at: at, written: written)
            spaceBeam.apply(snapshot.usage, at: at)
            if let d = snapshot.starlink, let readAt = VanSnapshot.readingDate(at: at, age: d.age) {
                spaceBeam.apply(d.summary, readAt: readAt, freshFor: d.freshS, warning: d.warn)
            }
        }
        remote.onRefused = { [van, widget, hubLink] press in
            hubLink.refused(press)
            widget.refused(press)
            van.refused(press)
        }
        remote.onChange = { [hubLink, remote] in hubLink.update(remote) }
        hubLink.bluetooth.onChange = { [hubLink, remote] in hubLink.update(remote) }
        // Commands go through the hub: Bluetooth in the van, the server away.
        if !van.demo {
            van.remoteHeater = { [hubLink, remote] in hubLink.send($0, id: $1, made: $2, viaServer: remote) }
            van.remoteFan = { [hubLink, remote] in hubLink.send($0, id: $1, made: $2, viaServer: remote) }
        }
        // The hub over Bluetooth speaks the server's messages: same handling.
        hubLink.bluetooth.onMessage = { [remote, bluetooth = hubLink.bluetooth] message in
            remote.receive(message, over: bluetooth)
            if case .day = message { _ = bluetooth.readGlance() }  // each minute, in the background too: for the widget
        }
        // Settings are the hub's (notification switches): edits go to it.
        remote.sendSettings = { [hubLink, remote] fields in hubLink.sendSettings(fields, viaServer: remote) }
    }

    func application(_ application: UIApplication, didRegisterForRemoteNotificationsWithDeviceToken deviceToken: Data) {
        Notifications.shared.registered(token: deviceToken)
    }

    func application(_ application: UIApplication, didFailToRegisterForRemoteNotificationsWithError error: Error) {
        Notifications.shared.registrationFailed(error)
    }
}
