import XCTest
@testable import JunoKit

/// The van's buttons (docs/MESSAGES.md, "The van"): what they show, and that a tap never does what it didn't say.
final class VanControlTests: XCTestCase {
    typealias Face = VanControl.Face
    private let t0 = Date(timeIntervalSince1970: 1_798_000_000)
    private func t(_ s: TimeInterval) -> Date { t0 + s }

    private func van(
        _ s: TimeInterval, _ id: String? = nil, _ state: String = "", words: String? = nil, until: TimeInterval? = nil
    ) -> VanNow {
        VanNow(
            now: t(s).timeIntervalSince1970 * 1000, until: until.map { t($0).timeIntervalSince1970 },
            last: id.map { .init(id: $0, state: state, words: words) })
    }
    private func pressed(_ b: VanControl.Button, _ what: VanControl.Do, id: String = "a") -> VanControl {
        var c = VanControl()
        XCTAssertNotNil(c.press(b, what, id: id, at: t0))
        return c
    }
    private func words(_ c: VanControl, at s: TimeInterval) -> [String] {
        VanControl.Button.allCases.map { c.face($0, at: t(s)).word }
    }

    func testNothingTapped() {
        XCTAssertEqual(words(VanControl(), at: 0), ["Lock", "Unlock", "Start"])
    }

    func testUnlockShowsAtOnceThenUnlockedForTwoSeconds() {
        var c = pressed(.unlock, .unlock)
        XCTAssertEqual(c.face(.unlock, at: t0), Face(word: "Unlocking…", look: .waiting))
        c.taken("a")
        c.apply(van(9, "a", "done"), about: "a", took: 9, at: t(9))
        XCTAssertEqual(c.face(.unlock, at: t(10.9)), Face(word: "Unlocked", look: .done))
        XCTAssertEqual(c.face(.unlock, at: t(11)), Face(word: "Unlock", look: .idle))
        XCTAssertEqual(c.open, [])
    }

    func testASecondTapWhileWaitingDoesNothing() {
        var c = pressed(.lock, .lock)
        XCTAssertNil(c.press(.lock, .lock, id: "b", at: t(0.2)))
        XCTAssertEqual(c.open, ["a"])
    }

    func testLockAndUnlockBothUnderWay() {
        var c = pressed(.unlock, .unlock)
        XCTAssertNotNil(c.press(.lock, .lock, id: "b", at: t(1)))
        XCTAssertEqual(words(c, at: 1), ["Locking…", "Unlocking…", "Start"])
        c.apply(van(9, "a", "done"), about: "a", took: 9, at: t(9))
        XCTAssertEqual(words(c, at: 9), ["Locking…", "Unlocked", "Start"])
    }

    // MARK: The engine

    func testStartBecomesStopWithTheMinutesLeft() {
        var c = pressed(.engine, .start)
        XCTAssertEqual(c.face(.engine, at: t0).word, "Starting…")
        c.apply(van(9, "a", "done", until: 909), about: "a", took: 9, at: t(9))
        XCTAssertEqual(c.face(.engine, at: t(9)), Face(word: "Stop", note: "15m left", look: .idle, solid: true))
        XCTAssertEqual(c.face(.engine, at: t(200)).note, "12m left")
        XCTAssertEqual(c.face(.engine, at: t(900)).note, "1m left")
        XCTAssertEqual(c.face(.engine, at: t(910)), Face(word: "Start", look: .idle))
    }

    /// The finger went down on "Start", and by the time it lifts the button says "Stop".
    func testWhatIsSentIsWhatTheButtonSaid() {
        var c = VanControl()
        let said = c.meaning(.engine, at: t0)
        c.apply(van(0, until: 900), took: 0, at: t0)
        XCTAssertEqual(c.meaning(.engine, at: t0), .stop)
        XCTAssertNotNil(c.press(.engine, said, id: "a", at: t0))
        XCTAssertEqual(c.face(.engine, at: t0).word, "Starting…")
    }

    func testStopped() {
        var c = VanControl()
        c.apply(van(0, until: 900), took: 0, at: t0)
        _ = c.press(.engine, .stop, id: "a", at: t0)
        XCTAssertEqual(c.face(.engine, at: t0), Face(word: "Stopping…", look: .waiting))
        c.apply(van(9, "a", "done"), about: "a", took: 9, at: t(9))
        XCTAssertEqual(c.face(.engine, at: t(9)), Face(word: "Stopped", look: .done))
        XCTAssertEqual(c.face(.engine, at: t(11)).word, "Start")
    }

    func testAFailedStopStaysSolid() {
        var c = VanControl()
        c.apply(van(0, until: 900), took: 0, at: t0)
        _ = c.press(.engine, .stop, id: "a", at: t0)
        c.failed("a", "No internet", at: t0)
        XCTAssertEqual(
            c.face(.engine, at: t0), Face(word: "Didn’t stop", note: "No internet", look: .failed, solid: true))
        XCTAssertEqual(c.meaning(.engine, at: t0), .stop)
    }

    /// Started from the other phone.
    func testAStartFromElsewhere() {
        var c = VanControl()
        c.apply(van(0, until: 600), took: 0, at: t0)
        XCTAssertEqual(c.face(.engine, at: t0).note, "10m left")
        c.apply(van(60), took: 0, at: t(60))  // and stopped there
        XCTAssertEqual(c.face(.engine, at: t(60)).word, "Start")
    }

    // MARK: Failures

    func testAFailureClearsAfterTwoSecondsToo() {
        var c = pressed(.unlock, .unlock)
        c.apply(van(3, "a", "failed", words: "Ram is down"), about: "a", took: 3, at: t(3))
        XCTAssertEqual(c.face(.unlock, at: t(4.9)), Face(word: "Didn’t unlock", note: "Ram is down", look: .failed))
        XCTAssertEqual(c.face(.unlock, at: t(5)).word, "Unlock")
        XCTAssertNotNil(c.press(.unlock, .unlock, id: "b", at: t(6)))
        XCTAssertEqual(c.face(.unlock, at: t(6)).word, "Unlocking…")
    }

    func testNoWordFromTheServerIsNoAnswerNotAFailure() {
        var c = pressed(.unlock, .unlock)
        c.lost("a", at: t(10))
        XCTAssertEqual(c.face(.unlock, at: t(10)), Face(word: "No answer", note: "Unlock was sent", look: .failed))
        XCTAssertEqual(c.open, ["a"])  // still worth asking
        // It had got there after all.
        c.apply(van(11, "a", "pending"), about: "a", took: 0.3, at: t(11))
        XCTAssertEqual(c.face(.unlock, at: t(11)).word, "Unlocking…")
        c.apply(van(13, "a", "done"), about: "a", took: 0.3, at: t(13))
        XCTAssertEqual(c.face(.unlock, at: t(13)).word, "Unlocked")
    }

    func testAPressTheServerNeverHadDidntHappen() {
        var c = pressed(.unlock, .unlock)
        c.lost("a", at: t(1))
        c.apply(van(2), about: "a", took: 0.3, at: t(2))  // too soon to say: it could still arrive
        XCTAssertEqual(c.face(.unlock, at: t(2)).word, "No answer")
        c.apply(van(7), about: "a", took: 0.3, at: t(7))
        XCTAssertEqual(c.face(.unlock, at: t(7)), Face(word: "Didn’t unlock", note: "No server", look: .failed))
        XCTAssertEqual(c.open, [])
    }

    func testALostConnectionOnceTakenIsStillUnderWay() {
        var c = pressed(.lock, .lock)
        c.taken("a")
        c.lost("a", at: t(4))
        XCTAssertEqual(c.face(.lock, at: t(4)).word, "Locking…")
        c.cannotAsk("a", at: t(5))
        XCTAssertEqual(c.face(.lock, at: t(5)).word, "No answer")
    }

    func testTheVansOwnSilence() {
        var c = pressed(.lock, .lock)
        c.apply(van(62, "a", "no-answer"), about: "a", took: 62, at: t(62))
        XCTAssertEqual(c.face(.lock, at: t(62)), Face(word: "No answer", note: "Lock was sent", look: .failed))
        XCTAssertEqual(c.open, [])
    }

    /// The phone went in a pocket: what happened shows on return.
    func testBackTwoMinutesLater() {
        var c = pressed(.lock, .lock)
        c.taken("a")
        XCTAssertEqual(c.open, ["a"])
        var worked = c
        worked.apply(van(120, "a", "done"), about: "a", took: 0.3, at: t(120))
        XCTAssertEqual(worked.face(.lock, at: t(121)).word, "Locked")
        c.apply(van(120, "a", "failed", words: "The van refused"), about: "a", took: 0.3, at: t(120))
        XCTAssertEqual(c.face(.lock, at: t(121)).note, "The van refused")
    }

    func testALateAnswerAboutAnOldPressChangesNothing() {
        var c = pressed(.lock, .lock)
        c.failed("a", "No internet", at: t0)
        _ = c.press(.lock, .lock, id: "b", at: t(1))
        c.apply(van(2, "a", "done"), about: "a", took: 0, at: t(2))
        XCTAssertEqual(c.face(.lock, at: t(2)).word, "Locking…")
    }

    // MARK: The haptic when it's over

    func testEachPressEndsOnce() {
        for (b, what) in [(VanControl.Button.lock, VanControl.Do.lock), (.unlock, .unlock), (.engine, .start)] {
            let tapped = pressed(b, what)
            XCTAssertNil(tapped.outcome(since: VanControl()))
            var taken = tapped
            taken.taken("a")
            XCTAssertNil(taken.outcome(since: tapped))
            var done = taken
            done.apply(van(9, "a", "done", until: 909), about: "a", took: 9, at: t(9))
            XCTAssertEqual(done.outcome(since: taken), .done)
            var later = done
            later.apply(van(60, until: 909), took: 0, at: t(60))  // the minute's look at the van
            XCTAssertNil(later.outcome(since: done))
        }
    }

    func testNoAnswerThenHowItWent() {
        let tapped = pressed(.engine, .start)
        var lost = tapped
        lost.lost("a", at: t(10))
        XCTAssertEqual(lost.outcome(since: tapped), .failed)
        var failed = lost
        failed.apply(van(13, "a", "failed"), about: "a", took: 0, at: t(13))
        XCTAssertNil(failed.outcome(since: lost))
        var done = lost
        done.apply(van(13, "a", "done", until: 913), about: "a", took: 0, at: t(13))
        XCTAssertEqual(done.outcome(since: lost), .done)
    }

    func testTheSameFailureTwiceIsToldTwice() {
        var first = pressed(.lock, .lock)
        first.failed("a", "No internet", at: t0)
        var second = first
        _ = second.press(.lock, .lock, id: "b", at: t(1))
        second.failed("b", "No internet", at: t(1))
        XCTAssertEqual(second.outcome(since: first), .failed)
    }

    // MARK: Clocks

    func testATapIsSentByTheServersClock() {
        for off in [-300.0, 300.0] {
            var c = VanControl()
            c.apply(van(0, until: 600), took: 0.2, at: t(off))  // this phone's clock is off by that much
            XCTAssertEqual(c.press(.lock, .lock, id: "a", at: t(off + 1)), Int(t(1).timeIntervalSince1970 * 1000))
            XCTAssertEqual(c.face(.engine, at: t(off)).note, "10m left")
        }
    }

    func testAnAnswerReadLongAfterItCameDoesntTellTheTime() {
        var c = VanControl()
        c.apply(van(0), took: 0.2, at: t0)
        c.apply(van(9), took: 120, at: t(120))
        XCTAssertEqual(c.press(.lock, .lock, id: "a", at: t(120)), Int(t(120).timeIntervalSince1970 * 1000))
    }

    // MARK: From the network

    func testTheServersLines() {
        XCTAssertEqual(VanLine(#"{"t":"vanTaken","id":"a"}"#), .taken)
        XCTAssertEqual(
            VanLine(
                #"{"t":"vanAck","id":"a","ok":false,"van":{"now":1798000000000,"last":{"id":"a","do":"lock","at":1,"state":"failed","why":"late","words":"Too late"}}}"#
            ),
            .ack(VanNow(now: 1_798_000_000_000, last: .init(id: "a", state: "failed", words: "Too late"))))
        for bad in ["", "unauthorized", #"{"t":"vanAck","id":"a"}"#, #"{"t":"ack","id":"a"}"#] {
            XCTAssertNil(VanLine(bad))
        }
    }

    func testOnlyWhatNeverLeftIsAFailure() {
        XCTAssertEqual(VanFailure(URLError(.notConnectedToInternet)), .notSent("No internet"))
        XCTAssertEqual(VanFailure(URLError(.cannotFindHost)), .notSent("No internet"))
        XCTAssertEqual(VanFailure(URLError(.cannotConnectToHost)), .notSent("No server"))
        for code in [URLError.Code.timedOut, .networkConnectionLost, .badServerResponse, .cancelled, .unknown] {
            XCTAssertEqual(VanFailure(URLError(code)), .unsure)
        }
        XCTAssertEqual(VanFailure(status: 401), .notSent("No server"))
        XCTAssertEqual(VanFailure(status: 503), .unsure)
    }
}
