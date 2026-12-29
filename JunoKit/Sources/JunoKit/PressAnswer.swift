import Foundation

/// How a press ended, for something that waits to be told rather than shows it: Siri. Tested in PressAnswerTests.
public struct PressAnswer: Equatable, Sendable {
    public enum Outcome: String, Sendable {
        case done
        /// The server has it, and the van's own answer is still to come (the locks and engine).
        case sent
        /// It didn't happen.
        case failed
        /// Nobody can tell whether it happened.
        case noAnswer
    }
    public var outcome: Outcome
    /// Why, in the words there are.
    public var why: String?

    public init(_ outcome: Outcome, _ why: String? = nil) {
        self.outcome = outcome
        self.why = why
    }
}

/// One press for the fan or the heater, followed on the hub's list until it ends.
public struct PressWatch: Sendable {
    public enum Device: Sendable { case fan, heater }

    public let id: String
    private let device: Device
    private var press = Presses<Bool>()
    public private(set) var answer: PressAnswer?

    public init(id: String, for device: Device, made: Int64) {
        self.id = id
        self.device = device
        press.ask(true, id: id, made: made)
    }

    /// The list in a snapshot. `written`: when, by `Ticks`; nil if that can't be told.
    public mutating func apply(_ r: PressReport?, written: Int64?, now: Int64 = Ticks.now()) {
        guard answer == nil else { return }
        let item = r?[id], failed = press.apply(r, written: written, now: now).last
        if let why = failed {
            answer = self.answer(to: why)
        } else if let item, item.ended {
            answer = item.st == "done" ? .init(.done) : .init(.failed, "Something else was asked of it since")
        }
    }

    public mutating func refused(_ r: PressRefused) {
        guard answer == nil, press.refused(r) else { return }
        answer = self.answer(to: r.why)
    }

    private func answer(to why: String) -> PressAnswer {
        let it = device == .fan ? "Fan" : "Heater"
        return switch why {
        case "nothing to do": .init(.failed, "Nothing was asked of it")
        case "van-offline": .init(.failed, "Van offline")
        case "no-connection": .init(.failed, "No way to reach the van")
        case "bad command": .init(.failed, "\(it) can't do that")
        case "no change": .init(.failed, "\(it) didn't change")
        default: .init(.failed, "\(it) didn't respond")
        }
    }
}

extension VanControl {
    /// How a press on the locks or the engine stands: nil while the server may still get it.
    public func answer(_ id: String) -> PressAnswer? {
        guard let state = state(of: id) else { return nil }
        switch state {
        case .waiting: return isTaken(id) ? .init(.sent) : nil
        case .done: return .init(.done)
        case .failed(let why): return .init(.failed, why.isEmpty ? nil : why)
        case .unsure: return .init(.noAnswer)
        }
    }
}
