import Foundation
import XCTest
@testable import WatchModel

/// Messages made by the iPhone's own code, from what the app itself said: see samples.m.
private func sample(_ name: String) throws -> [String: Any] {
    let url = try XCTUnwrap(Bundle.module.url(forResource: name, withExtension: "plist", subdirectory: "samples"))
    return try XCTUnwrap(PropertyListSerialization.propertyList(from: Data(contentsOf: url), format: nil) as? [String: Any])
}
private let made: Int64 = 1_790_000_000_123

final class RemoteTests: XCTestCase {
    /// A remote that has heard the phone, and some changes to say it again with.
    private func heard() throws -> Remote {
        var r = Remote()
        r.receive(try sample("context"), now: made)
        return r
    }
    private func again(_ after: Int64, _ change: [String: Any] = [:]) throws -> [String: Any] {
        try sample("answer").merging(["position_at": made + after]) { $1 }.merging(change) { $1 }
    }

    func testReadsWhatThePhoneSends() throws {
        let r = try heard(), np = try XCTUnwrap(r.nowPlaying)
        XCTAssertEqual(r.link, .connected)
        XCTAssertEqual(np.title, "夜 🌙")
        XCTAssertEqual(np.artist, "日本")
        XCTAssertEqual(np.mediaId, "夜 🌙\n日本\n187")
        XCTAssertTrue(np.playing && np.advancing && np.hasNext && np.canLike)
        XCTAssertFalse(np.liked || np.shuffle || np.buffering)
        XCTAssertEqual(np.repeats, .all)
        XCTAssertEqual(np.speed, 1.25)
        XCTAssertEqual([np.positionMs, np.durationMs, np.positionAt], [61_000, 187_000, made])
        XCTAssertEqual(np.colors, [0xFFC80000, 0xFF0000C8, 0xFFC86400, 0xFF0064C8].map { Shade(argb: $0) })
        XCTAssertEqual(r.volume, Volume(level: 13, most: 16))
        XCTAssertEqual(r.cover?.count, 22)
        XCTAssertEqual(r.cover?.prefix(2), Data([0xFF, 0xD8]))
        XCTAssertEqual(np.position(at: made + 8_000), 71_000)
        XCTAssertEqual(np.position(at: made + 900_000), 187_000)
        XCTAssertEqual(np.position(at: made - 900_000), 61_000)
        XCTAssertEqual(np.progress(at: made), 61.0 / 187, accuracy: 1e-9)
    }

    func testReadsTheQueueAndNothing() throws {
        var r = Remote()
        r.receive(try sample("queue"), now: made)
        let q = try XCTUnwrap(r.queue)
        XCTAssertEqual(q.rows.map(\.title), ["Two b", "夜 🌙", "Four"])
        XCTAssertEqual(q.rows.map(\.artist), ["B", "日本", "D"])
        XCTAssertEqual(q.rows.map(\.index), [1, 2, 3])
        XCTAssertEqual(q.current, 2)
        // The third one's cover was too much for a message.
        XCTAssertEqual(q.rows.map { $0.art?.count }, [nil, 22, nil])
        XCTAssertFalse(r.heard)

        r.receive(try sample("nothing"), now: made)
        XCTAssertTrue(r.heard)
        XCTAssertNil(r.nowPlaying)
        XCTAssertEqual(r.volume, Volume(level: 13, most: 16))
        r.receive(try sample("empty"), now: made)
        XCTAssertEqual(r.queue?.rows, [])

        r.receive(try sample("live"), now: made)
        let live = try XCTUnwrap(r.nowPlaying)
        XCTAssertFalse(live.canLike)
        XCTAssertEqual(live.progress(at: made + 5_000), 0)
    }

    func testMessagesOfAnotherShapeDoNothing() throws {
        var r = try heard()
        let np = r.nowPlaying
        for odd: [String: Any] in [[:], ["path": 3], ["path": "watch"], ["path": "queue", "items": "no", "position_at": "x"]] { r.receive(odd, now: made) }
        XCTAssertEqual(r.nowPlaying, np)
        r.receive(["path": "now_playing", "has_track": true, "position_ms": Double.infinity, "duration_ms": 1e300, "position_at": made, "colors": ["red"], "repeat": 9], now: made)
        XCTAssertEqual(r.nowPlaying?.positionMs, 0)
        XCTAssertEqual(r.nowPlaying?.repeats, .off)
        XCTAssertEqual(r.nowPlaying?.colors, [])
        XCTAssertGreaterThan(try XCTUnwrap(r.nowPlaying).progress(at: .max / 2), -1)
    }

    func testCoverStaysUntilAnotherSong() throws {
        var r = try heard()
        // The answer to a command names the cover and doesn't bring it.
        r.receive(try again(1_000), now: made + 1_000)
        XCTAssertNotNil(r.cover)
        r.receive(try again(2_000, ["media_id": "b", "art_id": "b"]), now: made + 2_000)
        XCTAssertNil(r.cover)
        // The context with it was written before another answer, and gets here after it.
        r.receive(try again(2_500, ["media_id": "b", "art_id": "b"]), now: made + 2_500)
        r.receive(try again(2_000, ["media_id": "b", "art_id": "b", "art": Data([1]), "playing": false]), now: made + 2_600)
        XCTAssertEqual(r.cover, Data([1]))
        XCTAssertEqual(r.nowPlaying?.playing, true)
        XCTAssertEqual(r.nowPlaying?.positionAt, made + 2_500)
        // A song without one.
        r.receive(try again(3_000).filter { !$0.key.hasPrefix("art") }, now: made + 3_000)
        XCTAssertNil(r.cover)
    }

    func testLateStateIsNotTakenButAClockSetBackIs() throws {
        var r = try heard()
        r.receive(try again(-5_000, ["liked": true]), now: made)
        XCTAssertEqual(r.nowPlaying?.liked, false)
        r.receive(try again(-3_600_000, ["liked": true]), now: made)
        XCTAssertEqual(r.nowPlaying?.liked, true)
    }

    func testTapsAreAnsweredAtOnceAndHeld() throws {
        var r = try heard()
        XCTAssertEqual(r.toggle(now: made + 4_000), Command(name: "toggle"))
        XCTAssertEqual(r.nowPlaying?.playing, false)
        XCTAssertEqual(r.nowPlaying?.position(at: made + 60_000), 66_000)
        // From before the tap.
        r.receive(try again(4_010), now: made + 4_100)
        XCTAssertEqual(r.nowPlaying?.playing, false)
        XCTAssertEqual(r.nowPlaying?.advancing, false)
        // The phone agrees, so its next word counts at once.
        r.receive(try again(4_200, ["playing": false, "advancing": false]), now: made + 4_300)
        r.receive(try again(4_400), now: made + 4_500)
        XCTAssertEqual(r.nowPlaying?.playing, true)

        // It never agrees.
        _ = r.shuffle(now: made + 5_000)
        r.receive(try again(5_100), now: made + 5_200)
        XCTAssertEqual(r.nowPlaying?.shuffle, true)
        r.receive(try again(9_000), now: made + 9_000)
        XCTAssertEqual(r.nowPlaying?.shuffle, false)

        XCTAssertEqual(r.like(now: made + 9_000)?.name, "like")
        XCTAssertEqual(r.nowPlaying?.liked, true)
        r.receive(try again(9_500, ["can_like": false]), now: made + 20_000)
        XCTAssertNil(r.like(now: made + 20_000))
        var seen: [Repeat] = []
        for _ in 0..<3 { _ = r.cycleRepeat(now: made + 20_000); seen.append(try XCTUnwrap(r.nowPlaying).repeats) }
        XCTAssertEqual(seen, [.one, .off, .all])
        XCTAssertEqual(r.seek(to: 90_500, now: made + 21_000).value, "90500")
        XCTAssertEqual(r.nowPlaying?.position(at: made + 21_000), 90_500)
        // With nothing playing a tap still reaches the phone, which may know better.
        r = Remote()
        XCTAssertEqual(r.toggle(now: made).name, "toggle")
        XCTAssertNil(r.like(now: made))
        XCTAssertNil(r.nowPlaying)
    }

    func testCrown() throws {
        var r = try heard()
        r.turn(2, now: made)
        r.turn(5, now: made)
        XCTAssertEqual(r.volume?.level, 16)
        r.turn(-1, now: made + 10)
        XCTAssertEqual(r.volume?.fraction, 15.0 / 16)
        // The phone's word of before.
        r.receive(try again(100), now: made + 100)
        XCTAssertEqual(r.volume?.level, 15)
        XCTAssertEqual(r.takeTurn()?.value, "6")
        XCTAssertNil(r.takeTurn())
        r.receive(try again(2_000), now: made + 2_000)
        XCTAssertEqual(r.volume?.level, 13)

        var c = Crown()
        XCTAssertEqual([0.4, 0.6, 3, 2.4, 0, 999, 998, 1].map { c.steps(to: $0) }, [0, 1, 2, -1, -2, -1, -1, 3])
    }

    func testScrub() {
        var s = Scrub(from: 60_000, duration: 200_000)
        s.drag(to: 50, width: 200)
        XCTAssertEqual(s.at, 85_000)
        s.drag(to: -500, width: 200)
        XCTAssertEqual(s.at, 0)
        s.move(Scrub.crownMs)
        XCTAssertEqual(s.fraction, 0.025)
        s.move(.max / 4)
        XCTAssertEqual(s.at, 200_000)
        XCTAssertEqual([clock(0), clock(61_999), clock(-5), clock(3_605_000)], ["0:00", "1:01", "0:00", "60:05"])
        XCTAssertEqual([difference(5_000), difference(-65_000)], ["+0:05", "\u{2212}1:05"])
    }

    func testLinkAndBuzz() throws {
        var r = Remote()
        // What the system kept from last time is shown, but is no sign of the phone.
        r.receive(try sample("context"), now: made, live: false)
        XCTAssertEqual(r.link, .connecting)
        XCTAssertNotNil(r.nowPlaying)
        r.lost()
        XCTAssertEqual(r.link, .noPhone)
        r.seek()
        XCTAssertEqual(r.link, .connecting)
        r.receive(try sample("nothing"), now: made)
        XCTAssertEqual(r.link, .connected)
        r.seek()
        XCTAssertEqual(r.link, .connected)

        var a = try heard()
        let was = a.nowPlaying
        XCTAssertNil(Buzz.between(nil, was))
        _ = a.toggle(now: made)
        XCTAssertEqual(Buzz.between(was, a.nowPlaying), .paused)
        XCTAssertEqual(Buzz.between(a.nowPlaying, was), .resumed)
        a.receive(try again(5_000, ["media_id": "b", "playing": true]), now: made + 5_000)
        XCTAssertNil(Buzz.between(was, a.nowPlaying))
    }

    /// samples.m reads the same file with the phone's code.
    func testCommandsAreWhatThePhoneReads() throws {
        var r = try heard()
        r.turn(-2, now: made)
        let all = [.sync, r.toggle(now: made), try XCTUnwrap(r.like(now: made)), r.shuffle(now: made), r.cycleRepeat(now: made), r.seek(to: 90_500, now: made), r.skip(to: 3), try XCTUnwrap(r.takeTurn()), .next, .previous, .queue]
        let url = try XCTUnwrap(Bundle.module.url(forResource: "commands", withExtension: "plist", subdirectory: "samples"))
        let want = try XCTUnwrap(PropertyListSerialization.propertyList(from: Data(contentsOf: url), format: nil) as? [[String: String]])
        XCTAssertEqual(all.map { $0.message as? [String: String] }, want)
    }

    func testShades() {
        for argb: UInt32 in [0xFFFA2D48, 0xFF7B2FF7, 0xFF000000, 0xFFFFFFFF, 0xFF336699, 0xFF00FF00] {
            let c = Shade(argb: argb), h = c.hsl, back = Shade(hue: h.hue, saturation: h.saturation, lightness: h.lightness)
            XCTAssertEqual(back.red, c.red, accuracy: 1e-9)
            XCTAssertEqual(back.green, c.green, accuracy: 1e-9)
            XCTAssertEqual(back.blue, c.blue, accuracy: 1e-9)
        }
        let mesh = Shade.mesh([Shade(argb: 0xFF101010), Shade(argb: 0xFFFFFFFF)])
        XCTAssertEqual(mesh.count, 4)
        XCTAssertEqual(mesh[0].hsl.lightness, 0.28, accuracy: 1e-9)
        XCTAssertEqual(mesh[1].hsl.lightness, 0.58, accuracy: 1e-9)
        XCTAssertEqual(mesh[2], Shade.mesh([])[0])
        XCTAssertEqual(mesh[2].dimmed.hsl.lightness, 0.12, accuracy: 1e-9)
    }
}
