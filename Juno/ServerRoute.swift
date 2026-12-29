import Foundation
#if canImport(JunoKit)
import JunoKit
#endif

/// The hub through the server, one request at a time (docs/MESSAGES.md, "Server endpoints"): its latest snapshot, and a press by
/// `POST /cmd`. For the watch, which can't have a WebSocket, the iPhone's widget, and the phone until its live view is open.
final class ServerRoute {
    enum Failure: LocalizedError {
        case status(Int)
        var errorDescription: String? {
            switch self {
            case .status(let s): "status \(s)"
            }
        }
    }

    /// The server's clock, from its answers.
    private(set) var clock = ClockOffset()

    private let session: URLSession = {
        let c = URLSessionConfiguration.default
        c.timeoutIntervalForRequest = Waits.answer
        c.waitsForConnectivity = false
        return URLSession(configuration: c)
    }()

    /// A signed request. The app's key, unless given another.
    static func request(_ path: String, token: String = Secrets.serverAppToken) -> URLRequest {
        var r = URLRequest(url: URL(string: Secrets.serverURL + path)!)
        r.setValue("Bearer \(token)", forHTTPHeaderField: "Authorization")
        return r
    }

    /// `watching`: someone is looking, so the hub should go on speaking.
    @MainActor
    func snapshot(watching: Bool, within: TimeInterval = 10) async throws -> ServerSnapshot {
        var r = Self.request(watching ? "/snapshot" : "/snapshot?once")
        r.timeoutInterval = within
        let asked = Ticks.now()
        let (data, response) = try await session.data(for: r)
        let status = (response as? HTTPURLResponse)?.statusCode ?? 0
        guard status == 200 else { throw Failure.status(status) }
        let s = try JSONDecoder().decode(ServerSnapshot.self, from: data)
        if let now = s.now { clock.answered(asked: asked, theirs: now) }
        return s
    }

    /// The hub's answer to a press, or that there was none. `made`: by `Ticks`. The server is asked the time first if it isn't
    /// known; a press that can't be on its way within `Waits.reach` fails and was never sent.
    @MainActor
    func press(
        _ command: any HubCommand, id: String, made: Int64, answerWithin: TimeInterval = Waits.answer
    ) async -> ServerMessage.HeaterAck {
        func failed(_ why: String, _ said: String) -> ServerMessage.HeaterAck {
            Log.warn(CommandLog.line(id, said))
            return .init(id: id, ok: false, why: why, heater: nil, lastSeen: nil)
        }
        var left: TimeInterval { Waits.reach - TimeInterval(Ticks.now() - made) / 1000 }
        while clock.theirs(made) == nil, left > 0 {
            do {
                _ = try await snapshot(watching: false, within: left)
            } catch {
                return failed("no-answer", "not sent: the server can't be reached (\(error.localizedDescription))")
            }
        }
        guard left > 0, let theirs = clock.theirs(made), let body = try? command.message(id: id, made: theirs) else {
            return failed("no-answer", "not sent: too slow to reach the server")
        }
        var r = Self.request("/cmd")
        r.httpMethod = "POST"
        r.httpBody = body
        r.timeoutInterval = answerWithin
        do {
            let (data, response) = try await session.data(for: r)
            if case .ack(let a) = ServerMessage.decode(data) { return a }
            let status = (response as? HTTPURLResponse)?.statusCode ?? 0
            return failed("no-answer", "the server didn't take it: status \(status)")
        } catch {
            return failed("no-answer", "no answer from the server: \(error.localizedDescription)")
        }
    }
}
