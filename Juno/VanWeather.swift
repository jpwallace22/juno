import CoreLocation
import Foundation
import WeatherKit
#if canImport(JunoKit)
import JunoKit
#endif

/// The weather where the van is, for the hub (docs/MESSAGES.md, "Weather"). Only with Juno on screen and signed in to the hub over Bluetooth: being
/// beside the van is what makes the phone's place the van's. `WeatherAsk` (JunoKit) says when; this only asks iOS and Apple.
/// The place goes to Apple and nowhere else, never in a log.
@MainActor
final class VanWeather: NSObject {
    private let hub: HubBLE
    private var ask = WeatherAsk()
    private var work: Task<Void, Never>?
    private var message: Data?  // the last one, until the hub has it
    private var failing = false  // logged when it starts and when it clears

    private let places = CLLocationManager()
    private var allowed: CheckedContinuation<Void, Never>?
    private var located: CheckedContinuation<CLLocation, any Error>?

    init(hub: HubBLE) {
        self.hub = hub
        super.init()
        places.delegate = self
        places.desiredAccuracy = kCLLocationAccuracyReduced  // a few kilometers, and next to no battery
        hub.onWelcome = { [weak self] in self?.ask.welcomed($0) }
        hub.onWeatherRefused = { [weak self] in self?.ask.refused(.now) }
    }

    /// Every couple of seconds with Juno on screen.
    func check() {
        if hub.state != .signedIn { ask.lost() }
        switch ask.next(.now) {
        case .nothing: break
        case .fetch: fetch()
        case .send:
            guard let message, hub.sendWeather(message) else { return }  // a press goes first
            ask.sent()
            Log.info("weather: sent to the hub")
        case .giveUp:
            cancel()
            failed("no answer in time")
        }
    }

    /// Juno left the screen.
    func stop() {
        cancel()
        ask.stopped()
    }

    private func cancel() {
        work?.cancel()
        work = nil
        allowed?.resume()
        allowed = nil
        located?.resume(throwing: CancellationError())
        located = nil
    }

    private func failed(_ why: String) {
        ask.failed(.now)
        if !failing { Log.warn("weather: \(why)") }
        failing = true
    }

    private func fetch() {
        ask.fetching(.now)
        work = Task {
            do {
                let began = ContinuousClock.now
                let place = try await whereabouts()
                let found = ContinuousClock.now
                let hour = Date(timeIntervalSince1970: (Date.now.timeIntervalSince1970 / 3600).rounded(.down) * 3600)
                let forecast = try await WeatherService.shared.weather(
                    for: place,
                    including: .hourly(
                        startDate: hour, endDate: hour + Double(WeatherMessage.most) * 3600))
                try Task.checkCancellation()
                let hours = forecast.filter { $0.date >= hour }.map {
                    WeatherMessage.Hour(at: $0.date, cloud: $0.cloudCover)
                }
                message = WeatherMessage.data(
                    hours, got: .now, latitude: place.coordinate.latitude, longitude: place.coordinate.longitude)
                guard message != nil else { return failed("Apple sent no hours") }
                ask.fetched(.now)
                failing = false
                let ms = { (d: Duration) in Int(d / .milliseconds(1)) }
                Log.info(
                    "weather: \(hours.count) hours from Apple in \(ms(.now - found)) ms, the place in \(ms(found - began)) ms"
                )
            } catch {
                if !Task.isCancelled { failed(Self.words(error)) }
            }
        }
    }

    /// Without what an error may say of the place.
    private static func words(_ error: any Error) -> String {
        if error is NotAllowed { return "Juno isn't allowed to know where it is" }
        let e = error as NSError
        return (e.domain == kCLErrorDomain ? "no place" : "nothing from Apple") + " (\(e.domain) \(e.code))"
    }

    // MARK: Where

    private struct NotAllowed: Error {}

    private func whereabouts() async throws -> CLLocation {
        if places.authorizationStatus == .notDetermined {
            await withCheckedContinuation {
                allowed = $0
                places.requestWhenInUseAuthorization()
            }
            try Task.checkCancellation()
        }
        guard [.authorizedWhenInUse, .authorizedAlways].contains(places.authorizationStatus) else { throw NotAllowed() }
        return try await withCheckedThrowingContinuation {
            located = $0
            places.requestLocation()
        }
    }
}

extension VanWeather: @preconcurrency CLLocationManagerDelegate {
    func locationManagerDidChangeAuthorization(_ manager: CLLocationManager) {
        guard manager.authorizationStatus != .notDetermined else { return }
        allowed?.resume()
        allowed = nil
    }
    func locationManager(_ manager: CLLocationManager, didUpdateLocations locations: [CLLocation]) {
        guard let place = locations.last else { return }
        located?.resume(returning: place)
        located = nil
    }
    func locationManager(_ manager: CLLocationManager, didFailWithError error: any Error) {
        located?.resume(throwing: error)
        located = nil
    }
}
