import Foundation
import os
#if canImport(JunoKit)
import JunoKit
#endif

/// Juno's log, on the phone and the watch. Commands, connections, warnings and errors go to the server with the hub's
/// lines (`task logs`), when there's internet; `note` stays on the device. Never a token, or where the van is.
/// On the device: Console.app, subsystem `com.justinwallace.juno`, category `app`.
final class Log: @unchecked Sendable {  // everything mutable is only touched on `queue`
    /// Only on the device: what's normal and repeats, like each minute without internet.
    static func note(_ text: String) { shared.device.notice("\(text, privacy: .public)") }
    static func info(_ text: String) { shared.add(.info, text) }
    static func warn(_ text: String) { shared.add(.warn, text) }
    static func add(_ level: LogQueue.Level, _ text: String) { shared.add(level, text) }
    /// The server answers again: send what's waiting.
    static func flush() { shared.queue.async { shared.send() } }

    private static let shared = Log()
    #if os(watchOS)
    private static let source = "watch"
    #else
    private static let source = "phone"
    #endif
    /// Lines close together go in one request.
    private static let sendAfter: TimeInterval = 2

    private let device = Logger(subsystem: "com.justinwallace.juno", category: "app")
    private let queue = DispatchQueue(label: "juno.log")
    private let file = URL.cachesDirectory.appending(path: "log.json")
    private var waiting: LogQueue
    private var sending = false

    private init() {
        waiting = (try? JSONDecoder().decode(LogQueue.self, from: Data(contentsOf: file))) ?? LogQueue()
    }

    private func add(_ level: LogQueue.Level, _ text: String) {
        device.log(level: level == .info ? .default : .error, "\(text, privacy: .public)")
        guard !Van.useDemo else { return }  // the demo's taps aren't the van's
        let at = Date.now
        queue.async { [self] in
            waiting.add(level, text, at: at)
            save()
            queue.asyncAfter(deadline: .now() + Self.sendAfter) { [self] in send() }
        }
    }

    private func save() { try? JSONEncoder().encode(waiting).write(to: file, options: .atomic) }

    private func send() {
        guard !Van.useDemo, !sending, let body = waiting.body(source: Self.source) else { return }
        sending = true
        var r = URLRequest(url: URL(string: Secrets.serverURL + "/logs")!)
        r.setValue("Bearer \(Secrets.serverAppToken)", forHTTPHeaderField: "Authorization")
        r.httpMethod = "POST"
        r.httpBody = body
        URLSession.shared.dataTask(with: r) { [self] data, _, _ in
            queue.async { [self] in
                sending = false
                // Not taken: they stay, for the next line or the next flush.
                guard let data, waiting.sent(data) else { return }
                save()
                send()
            }
        }.resume()
    }
}
