import Foundation
import Observation
import UIKit
import UserNotifications

/// Push notifications on this phone (docs/NOTIFICATIONS.md): its registration with the server,
/// what a tap opens, and its badge. Juno knows no notification by name: the words, level and tap target
/// come from the hub; this only carries them.
///
/// Push needs the paid Apple Developer Program: until the app has the `aps-environment` entitlement,
/// registering fails (logged) and nothing else changes.
@MainActor
@Observable
final class Notifications: NSObject, UNUserNotificationCenterDelegate {
    static let shared = Notifications()

    /// What a tapped notification asked to open ("fridge", "battery", "hub"…), until the dashboard opens it.
    var opening: String?

    /// This install of Juno, stable across launches: the server keeps one badge and one ledger per phone.
    @ObservationIgnored let install: String = {
        let key = "notifications.install"
        if let id = UserDefaults.standard.string(forKey: key) { return id }
        let id = UUID().uuidString.lowercased()
        UserDefaults.standard.set(id, forKey: key)
        return id
    }()
    @ObservationIgnored weak var server: RemoteVan?
    /// Called once this phone has shown a problem itself (the Bluetooth backup): Juno tells the hub.
    @ObservationIgnored var onShownLocally: ((Int) -> Void)?
    @ObservationIgnored private var started = false

    /// Once per launch: be the notification delegate, ask permission, register with Apple.
    func start() {
        guard !started else { return }
        started = true
        let center = UNUserNotificationCenter.current()
        center.delegate = self
        Task {
            do {
                if try await !center.requestAuthorization(options: [.alert, .sound, .badge]) {
                    Log.warn("notifications: not allowed on this phone")
                }
            } catch {
                Log.warn("notifications: couldn't ask for permission (\(error.localizedDescription))")
            }
            UIApplication.shared.registerForRemoteNotifications()
        }
    }

    /// Apple's token for this phone: give it (with this install) to the server, every launch.
    func registered(token: Data) {
        let hex = token.map { String(format: "%02x", $0) }.joined()
        // Installs from Xcode are signed for development, which Apple serves from its sandbox.
        server?.post("/devices", ["install": install, "token": hex, "env": "sandbox"])
    }

    func registrationFailed(_ error: Error) {
        Log.warn("notifications: not registered with Apple (\(error.localizedDescription))")
    }

    /// The Bluetooth backup (docs/NOTIFICATIONS.md): a problem the hub sent this phone itself while
    /// Starlink was off, shown as the push would show it (same name, so either replaces the other).
    func showLocally(boot: String, _ c: ProblemNotice) {
        let content = UNMutableNotificationContent()
        content.title = c.title
        content.body = c.late.map { "\(c.text) (at \($0))" } ?? c.text
        content.threadIdentifier = c.key
        content.userInfo = ["tap": c.tap, "key": c.key]
        let isNew = c.type != "cleared"
        if isNew && c.level != "silent" { content.sound = .default }
        content.interruptionLevel =
            !isNew || c.level == "silent" ? .passive : c.level == "timeSensitive" ? .timeSensitive : .active
        if isNew {
            localBadge += 1
            content.badge = NSNumber(value: localBadge)
        }
        let request = UNNotificationRequest(identifier: c.identifier(boot: boot), content: content, trigger: nil)
        UNUserNotificationCenter.current().add(request) { [weak self] error in
            if let error { Log.warn("notifications: \(c.key) couldn't be shown (\(error.localizedDescription))") }
            guard error == nil, isNew else { return }
            Task { @MainActor in self?.onShownLocally?(c.episode) }
        }
    }

    /// The badge's count for notifications shown here (the server keeps its own for pushes).
    @ObservationIgnored private var localBadge: Int {
        get { UserDefaults.standard.integer(forKey: "notifications.localBadge") }
        set { UserDefaults.standard.set(newValue, forKey: "notifications.localBadge") }
    }

    /// Juno opened: this phone's badge back to zero, here and on the server.
    func opened() {
        localBadge = 0
        UNUserNotificationCenter.current().setBadgeCount(0)
        server?.post("/devices/seen", ["install": install])
    }

    // MARK: UNUserNotificationCenterDelegate

    // The completion-handler forms, finished on the main thread: with the async forms Swift finishes them
    // off it, and UIKit aborts the app on a tapped notification (crash 2026-12-18).

    /// While Juno is open: still show it (the card shows it too, but the notification is the record).
    nonisolated func userNotificationCenter(
        _ center: UNUserNotificationCenter, willPresent notification: UNNotification,
        withCompletionHandler completionHandler: @escaping (UNNotificationPresentationOptions) -> Void
    ) {
        DispatchQueue.main.async { completionHandler([.banner, .list, .sound]) }
    }

    nonisolated func userNotificationCenter(
        _ center: UNUserNotificationCenter, didReceive response: UNNotificationResponse,
        withCompletionHandler completionHandler: @escaping () -> Void
    ) {
        let tap = response.notification.request.content.userInfo["tap"] as? String
        DispatchQueue.main.async {
            MainActor.assumeIsolated { self.opening = tap }
            completionHandler()
        }
    }
}

/// Apple's registration callbacks arrive on the app delegate.
final class AppDelegate: NSObject, UIApplicationDelegate {
    func application(_ application: UIApplication, didRegisterForRemoteNotificationsWithDeviceToken deviceToken: Data) {
        Task { @MainActor in Notifications.shared.registered(token: deviceToken) }
    }

    func application(_ application: UIApplication, didFailToRegisterForRemoteNotificationsWithError error: Error) {
        Task { @MainActor in Notifications.shared.registrationFailed(error) }
    }
}
