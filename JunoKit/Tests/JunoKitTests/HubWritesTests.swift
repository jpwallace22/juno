import XCTest
@testable import JunoKit

final class HubWritesTests: XCTestCase {
    private var w = HubWrites()
    override func setUp() { w = HubWrites() }

    func testARefusedCommandFailsAtOnceAndOnlyOnce() {
        w.wrote(.command("a"), chunks: 2)
        XCTAssertEqual(w.result(refused: true), .failed("a"))
        XCTAssertEqual(w.result(refused: true), .nothing)
    }

    func testResultsMatchWritesInOrder() {
        w.wrote(.live, chunks: 1); w.wrote(.command("a"), chunks: 1); w.wrote(.command("b"), chunks: 1)
        XCTAssertEqual(w.result(refused: false), .nothing)
        XCTAssertEqual(w.result(refused: false), .nothing)
        XCTAssertEqual(w.result(refused: true), .failed("b"))
    }

    func testLiveHelloAndToldAreTriedThreeTimesMore() {
        for m in [HubWrites.Message.live, .leveling, .hello, .told(id: "a.4", episode: 4)] {
            for _ in 1...3 {
                w.wrote(m, chunks: 1)
                XCTAssertEqual(w.result(refused: true), .again(m))
            }
            w.wrote(m, chunks: 1)
            XCTAssertEqual(w.result(refused: true), .givenUp(m))
        }
    }

    func testWeatherIsLeftToItsOwnRule() {
        w.wrote(.weather, chunks: 3)
        XCTAssertFalse(w.hasCommand)
        XCTAssertEqual(w.result(refused: true), .givenUp(.weather))
        XCTAssertEqual(w.result(refused: true), .nothing)
    }

    func testGettingThroughStartsTheCountAgain() {
        for _ in 1...3 { w.wrote(.live, chunks: 1); _ = w.result(refused: true) }
        w.wrote(.live, chunks: 1); XCTAssertEqual(w.result(refused: false), .nothing)
        w.wrote(.live, chunks: 1); XCTAssertEqual(w.result(refused: true), .again(.live))
    }

    /// Closing waits for a press on its way, and for nothing else.
    func testAPressIsOnItsWayUntilItsLastChunkIsAnswered() {
        w.wrote(.live, chunks: 1)
        XCTAssertFalse(w.hasCommand)
        w.wrote(.command("a"), chunks: 2); w.wrote(.live, chunks: 1)
        _ = w.result(refused: false); _ = w.result(refused: false)
        XCTAssertTrue(w.hasCommand)
        _ = w.result(refused: false)
        XCTAssertFalse(w.hasCommand)
        w.wrote(.command("b"), chunks: 1); w.lost()
        XCTAssertFalse(w.hasCommand)
    }

    func testASettingsEditIsNotRepeated() {
        w.wrote(.settings, chunks: 2)
        XCTAssertEqual(w.result(refused: true), .givenUp(.settings))
        XCTAssertEqual(w.result(refused: true), .nothing)
    }

    /// One refused chunk loses the message; the chunks that got through don't make it whole.
    func testAMessageInChunksFailsOnce() {
        w.wrote(.hello, chunks: 3); w.wrote(.command("a"), chunks: 1)
        XCTAssertEqual(w.result(refused: false), .nothing)
        XCTAssertEqual(w.result(refused: true), .again(.hello))
        XCTAssertEqual(w.result(refused: false), .nothing)
        XCTAssertEqual(w.result(refused: true), .failed("a"))
    }

    func testAStrayConfirmationIsIgnored() {
        XCTAssertEqual(w.result(refused: true), .nothing)
        w.wrote(.command("a"), chunks: 1)
        w.lost()
        XCTAssertEqual(w.result(refused: true), .nothing)
    }

    func testLiveSentAgainIsWhatIsWantedByThen() {
        var live = HubLive()
        XCTAssertNil(live.current)
        _ = live.set(false)
        _ = live.welcomed()
        XCTAssertEqual(live.current, HubMessage.live(false))
        _ = live.set(true)
        XCTAssertEqual(live.current, HubMessage.live(true))
        live.lost()
        XCTAssertNil(live.current)
    }
}
