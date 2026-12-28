import XCTest
@testable import JunoKit

final class HubWritesTests: XCTestCase {
    private var w = HubWrites()
    override func setUp() { w = HubWrites() }

    func testARefusedCommandFailsAtOnceAndOnlyOnce() {
        w.wrote(.command("a"), chunks: 1)
        XCTAssertEqual(w.result(refused: true), .failed("a"))
        XCTAssertEqual(w.lost(), [])
    }

    func testAnswersMatchWritesInOrder() {
        w.wrote(.live, chunks: 1); w.wrote(.command("a"), chunks: 1); w.wrote(.command("b"), chunks: 1)
        XCTAssertEqual(w.result(refused: false), .nothing)
        XCTAssertEqual(w.result(refused: false), .nothing)
        XCTAssertEqual(w.result(refused: true), .failed("b"))
        XCTAssertEqual(w.lost(), ["a"])
    }

    func testCommandsWaitingWhenTheLinkDropsAreHandedBack() {
        w.wrote(.command("a"), chunks: 1); w.wrote(.command("b"), chunks: 1); w.wrote(.command("c"), chunks: 1)
        _ = w.result(refused: false)
        w.answered("a")
        XCTAssertEqual(w.lost(), ["b", "c"])
        XCTAssertEqual(w.lost(), [])
    }

    /// The answer can overtake the write's own confirmation.
    func testAnAnswerBeforeTheConfirmation() {
        w.wrote(.command("a"), chunks: 1)
        w.answered("a")
        XCTAssertEqual(w.result(refused: false), .nothing)
        XCTAssertEqual(w.lost(), [])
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

    func testGettingThroughStartsTheCountAgain() {
        for _ in 1...3 { w.wrote(.live, chunks: 1); _ = w.result(refused: true) }
        w.wrote(.live, chunks: 1); XCTAssertEqual(w.result(refused: false), .nothing)
        w.wrote(.live, chunks: 1); XCTAssertEqual(w.result(refused: true), .again(.live))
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
        _ = w.lost()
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
