import Foundation

/// The Starlink dish's summary, as the hub works it out from the dish's local API and sends it
/// (firmware dish.cpp). Juno only shows it.
public enum Starlink {
    public struct Summary: Codable, Equatable, Sendable {
        public enum State: String, Codable, Sendable { case online, obstructed, noSignal, offline, accountIssue }

        public var state: State
        /// Average over the last 15 seconds of successful pings.
        public var latencyMs: Double?
        /// Share of time connected since the dish started (start-up itself not counted).
        public var upFraction: Double?
        public var dishUptimeS: Double
        /// Share of time obstructed since the dish started; nil until the dish's map is ready.
        public var obstructedFraction: Double?
        /// Average ping loss over the last 15 minutes.
        public var packetLoss: Double?
        public var downlinkBps: Double?
        public var powerNowW: Double?
        public var powerAvgW: Double?
        public var powerMinW: Double?
        public var powerMaxW: Double?
        public var dropouts: [Dropout]
        public var alert: String?

        public struct Dropout: Codable, Equatable, Sendable {
            public var cause: String
            public var count: Int
            public var seconds: Double
        }

        public var stateName: String {
            switch state {
            case .online: "Online"
            case .obstructed: "Obstructed"
            case .noSignal: "No signal"
            case .offline: "Offline"
            case .accountIssue: "Account issue"
            }
        }
    }
}
