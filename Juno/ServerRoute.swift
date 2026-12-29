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

    /// When the hub wrote this list of presses, by `Ticks`.
    func written(_ r: PressReport?) -> Int64? { r?.at.flatMap { clock.ours($0) } }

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

    /// Something else the server keeps, as it has it.
    @MainActor
    func get<Answer: Decodable>(_ path: String, as: Answer.Type = Answer.self) async throws -> Answer {
        var r = Self.request(path)
        r.timeoutInterval = 10
        let (data, response) = try await session.data(for: r)
        let status = (response as? HTTPURLResponse)?.statusCode ?? 0
        guard status == 200 else { throw Failure.status(status) }
        return try JSONDecoder().decode(Answer.self, from: data)
    }

    /// Nil if it's on its way, or may be: the hub's list will say how it went. `made`: by `Ticks`. The server is asked the time first if it isn't
    /// known; a press that can't be on its way within `Waits.reach` fails and was never sent.
    @MainActor
    func press(
        _ command: any HubCommand, id: String, made: Int64, answerWithin: TimeInterval = Waits.answer
    ) async -> PressRefused? {
        func notSent(_ said: String) -> PressRefused {
            Log.warn(CommandLog.line(id, "not sent: " + said))
            return .init(id: id, why: "no-connection")
        }
        var left: TimeInterval { Waits.reach - TimeInterval(Ticks.now() - made) / 1000 }
        while clock.theirs(made) == nil, left > 0 {
            do {
                _ = try await snapshot(watching: false, within: left)
            } catch {
                return notSent("the server can't be reached (\(error.localizedDescription))")
            }
        }
        guard left > 0, let theirs = clock.theirs(made),
            let body = try? command.message(id: id, made: theirs)
        else {
            return notSent("too slow to reach the server")
        }
        var r = Self.request("/cmd")
        r.httpMethod = "POST"
        r.httpBody = body
        r.timeoutInterval = answerWithin
        do {
            let (data, response) = try await session.data(for: r)
            if case .refused(let r) = ServerMessage.decode(data) { return r }
            if HubMessage.type(of: data) == "sent" { return nil }
            let status = (response as? HTTPURLResponse)?.statusCode ?? 0
            Log.warn(CommandLog.line(id, "the server didn't take it: status \(status)"))
        } catch {
            Log.warn(CommandLog.line(id, "no answer from the server: \(error.localizedDescription)"))
        }
        return nil
    }
}
