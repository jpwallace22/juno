import Foundation
import WatchConnectivity

/// Sends the watch what it can't work out alone: which propane sensor is ours and the tank's
/// measured full mark. Uses the application context, so only the latest values are kept and
/// they arrive whenever the watch app next runs.
final class WatchLink: NSObject, WCSessionDelegate {
    static let shared = WatchLink()
    private var pending: [String: Any]?

    func start() {
        guard WCSession.isSupported() else { return }
        WCSession.default.delegate = self
        WCSession.default.activate()
    }

    func sendPropane(sensorID: String?, fullMM: Double?) {
        guard let sensorID else { return }
        var context: [String: Any] = ["propaneSensorID": sensorID]
        if let fullMM { context["propaneFullMM"] = fullMM }
        pending = context
        flush()
    }

    private func flush() {
        let s = WCSession.default
        guard let context = pending, s.activationState == .activated, s.isPaired, s.isWatchAppInstalled else { return }
        do {
            try s.updateApplicationContext(context)
            pending = nil
        } catch {}
    }

    func session(_ session: WCSession, activationDidCompleteWith state: WCSessionActivationState, error: Error?) {
        DispatchQueue.main.async { self.flush() }
    }

    func sessionDidBecomeInactive(_ session: WCSession) {}
    func sessionDidDeactivate(_ session: WCSession) { session.activate() }   // switched watches
}
