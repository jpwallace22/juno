import Foundation
import Observation
import UIKit
import UserNotifications

/// Push notifications on this phone (docs/NOTIFICATIONS-PLAN.md §4): its registration with the server,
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
    @ObservationIgnored private var started = false

    /// Once per launch: be the notification delegate, ask permission, register with Apple.
    func start() {
        guard !started else { return }
        started = true
        let center = UNUserNotificationCenter.current()
        center.delegate = self
        Task {
            _ = try? await center.requestAuthorization(options: [.alert, .sound, .badge])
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
        print("notifications: not registered (\(error.localizedDescription))")
    }

    /// Juno opened: this phone's badge back to zero, here and on the server.
    func opened() {
        UNUserNotificationCenter.current().setBadgeCount(0)
        server?.post("/devices/seen", ["install": install])
    }

    // MARK: UNUserNotificationCenterDelegate

    /// While Juno is open: still show it (the card shows it too, but the notification is the record).
    nonisolated func userNotificationCenter(_ center: UNUserNotificationCenter, willPresent notification: UNNotification)
        async -> UNNotificationPresentationOptions {
        [.banner, .list, .sound]
    }

    nonisolated func userNotificationCenter(_ center: UNUserNotificationCenter, didReceive response: UNNotificationResponse) async {
        let tap = response.notification.request.content.userInfo["tap"] as? String
        await MainActor.run { self.opening = tap }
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
