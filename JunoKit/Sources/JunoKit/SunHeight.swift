import Foundation

/// How high the sun stands at a place (NOAA's solar calculator), for the weather Juno gives the hub (docs/MESSAGES.md, "Weather"). Well within half a
/// degree. Astronomy, not a reading: the hub can't do it without being told where the van is. Tested in WeatherTests.
enum SunHeight {
    /// The sine of its height: 1 straight up, 0 at the horizon, less at night.
    static func sine(latitude: Double, longitude: Double, at: Date) -> Double {
        let rad = Double.pi / 180
        let days = at.timeIntervalSince1970 / 86400 + 2_440_587.5 - 2_451_545
        let c = days / 36525
        let meanLongitude = (280.46646 + c * (36000.76983 + c * 0.0003032)).truncatingRemainder(dividingBy: 360)
        let anomaly = 357.52911 + c * (35999.05029 - 0.0001537 * c)
        let eccentricity = 0.016708634 - c * (0.000042037 + 0.0000001267 * c)
        let center =
            sin(anomaly * rad) * (1.914602 - c * (0.004817 + 0.000014 * c))
            + sin(2 * anomaly * rad) * (0.019993 - 0.000101 * c) + sin(3 * anomaly * rad) * 0.000289
        let node = (125.04 - 1934.136 * c) * rad
        let apparent = (meanLongitude + center - 0.00569 - 0.00478 * sin(node)) * rad
        let tilt = (23.439291 - 0.0130042 * c + 0.00256 * cos(node)) * rad
        let declination = asin(sin(tilt) * sin(apparent))
        // What a sundial is ahead of a clock, in radians.
        let y = pow(tan(tilt / 2), 2), l = meanLongitude * rad, m = anomaly * rad
        let ahead =
            y * sin(2 * l) - 2 * eccentricity * sin(m) + 4 * eccentricity * y * sin(m) * cos(2 * l)
            - 0.5 * y * y * sin(4 * l) - 1.25 * eccentricity * eccentricity * sin(2 * m)
        let ofDay = (at.timeIntervalSince1970 / 86400).truncatingRemainder(dividingBy: 1)
        let hourAngle = (ofDay * 360 - 180 + longitude) * rad + ahead
        return sin(latitude * rad) * sin(declination) + cos(latitude * rad) * cos(declination) * cos(hourAngle)
    }

    /// Averaged over the hour from then, and nothing while it's down: one moment would be wrong around sunrise and sunset.
    static func overHour(latitude: Double, longitude: Double, from: Date) -> Double {
        let at = stride(from: 5.0, to: 60, by: 10).map { from + $0 * 60 }
        return at.map { max(0, sine(latitude: latitude, longitude: longitude, at: $0)) }.reduce(0, +) / Double(at.count)
    }
}
