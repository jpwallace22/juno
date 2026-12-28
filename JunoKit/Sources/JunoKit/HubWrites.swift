import Foundation

/// What Juno has written to the hub over Bluetooth, and what became of it. The hub can refuse a write when it's out of
/// buffers; then it never saw the message. A command is never sent again: it fails at once. Tested in HubWritesTests.
public struct HubWrites: Sendable {
    public enum Message: Hashable, Sendable {
        case hello, live, settings, leveling
        case told(id: String, episode: Int)  // the problem
        case command(String)  // its id
    }

    /// What to do about a refused message.
    public enum Next: Equatable, Sendable {
        case nothing
        case again(Message)  // in a moment; `live` and `leveling` as they're wanted by then
        case failed(String)  // a command, by its id
        case givenUp(Message)
    }

    static let tries = 3

    /// One for each chunk written, oldest first: the answers come in the same order.
    private var chunks: [(message: Message, number: Int)] = []
    private var count = 0
    private var refusedNumber: Int?
    private var refusals: [Message: Int] = [:]
    private var unanswered: [String] = []

    public init() {}

    public mutating func wrote(_ message: Message, chunks n: Int) {
        guard n > 0 else { return }
        count += 1
        chunks += Array(repeating: (message, count), count: n)
        if case .command(let id) = message { unanswered.append(id) }
    }

    /// The next chunk's outcome. refused: the hub had no room for it, so it doesn't have the message.
    public mutating func result(refused: Bool) -> Next {
        guard !chunks.isEmpty else { return .nothing }
        let (message, number) = chunks.removeFirst()
        guard refused else {
            if refusedNumber != number, chunks.first?.number != number { refusals[message] = nil }
            return .nothing
        }
        guard refusedNumber != number else { return .nothing }  // a message fails once, however many chunks
        refusedNumber = number
        switch message {
        case .command(let id): return forget(id) ? .failed(id) : .nothing
        case .settings: return .givenUp(message)
        case .hello, .live, .leveling, .told:
            refusals[message, default: 0] += 1
            if refusals[message, default: 0] <= Self.tries { return .again(message) }
            refusals[message] = nil
            return .givenUp(message)
        }
    }

    /// The hub's answer to a command arrived.
    public mutating func answered(_ id: String) { _ = forget(id) }

    /// The connection is gone, and with it any answer still to come: the commands that were waiting for one.
    public mutating func lost() -> [String] {
        defer { self = HubWrites() }
        return unanswered
    }

    private mutating func forget(_ id: String) -> Bool {
        guard let i = unanswered.firstIndex(of: id) else { return false }
        unanswered.remove(at: i)
        return true
    }
}
