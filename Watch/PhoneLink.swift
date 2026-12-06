import Foundation
import WatchConnectivity

/// Receives the propane sensor ID and full mark from the phone (see the phone's WatchLink),
/// so the watch shows the tank without its own SYNC press.
final class PhoneLink: NSObject, WCSessionDelegate {
    static let shared = PhoneLink()
    private weak var ble: VanBLE?

    func start(ble: VanBLE) {
        self.ble = ble
        guard WCSession.isSupported() else { return }
        WCSession.default.delegate = self
        WCSession.default.activate()
    }

    private func apply(_ context: [String: Any]) {
        guard let id = context["propaneSensorID"] as? String else { return }
        let full = context["propaneFullMM"] as? Double
        DispatchQueue.main.async { self.ble?.adoptPropane(sensorID: id, fullMM: full) }
    }

    func session(_ session: WCSession, activationDidCompleteWith state: WCSessionActivationState, error: Error?) {
        apply(session.receivedApplicationContext)   // the latest sent while the watch app wasn't running
    }

    func session(_ session: WCSession, didReceiveApplicationContext context: [String: Any]) {
        apply(context)
    }
}
