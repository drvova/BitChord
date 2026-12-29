import Foundation

enum Link { case connecting, noPhone, connected }
/// Playback paused or went on, for the watch's motor.
enum Buzz {
    case paused, resumed
    /// None for the first state, which is no news, nor for a new song, which starts by itself.
    static func between(_ was: NowPlaying?, _ now: NowPlaying?) -> Buzz? {
        guard let was, let now, was.mediaId == now.mediaId, was.playing != now.playing else { return nil }
        return now.playing ? .resumed : .paused
    }
}

/// The watch's whole view of the phone, as PhoneLink.kt keeps it on Wear OS. Taps are answered here at once, and the phone's
/// word is taken when it arrives: what was just changed is held for a moment, so that a state from before the tap can't flick
/// it back. Times are in milliseconds since 1970. Nothing here knows of WatchConnectivity or SwiftUI.
struct Remote {
    private(set) var link = Link.connecting
    private(set) var nowPlaying: NowPlaying?
    /// The phone has said something, so "nothing playing" can be told from "not heard".
    private(set) var heard = false
    /// The cover, a JPEG, and which one it is.
    private(set) var cover: Data?
    private(set) var coverId = ""
    private(set) var volume: Volume?
    private(set) var queue: Queue?

    private struct Hold<T: Equatable> {
        var value: T
        var until: Int64
    }
    private var holdPlaying: Hold<Bool>?
    private var holdLiked: Hold<Bool>?
    private var holdShuffle: Hold<Bool>?
    private var holdRepeat: Hold<Repeat>?
    private var holdVolumeUntil: Int64 = 0
    private var steps = 0
    /// When the phone wrote the newest state and queue. A context can arrive after an answer that is newer.
    private var stateAt: Int64 = 0
    private var queueAt: Int64 = 0

    private static let holdMs: Int64 = 2_500
    private static let volumeHoldMs: Int64 = 1_500
    /// An older message than this is no late one: the phone's clock was set back.
    private static let lateMs: Int64 = 60_000

    // The phone's side.

    /// Takes in what the phone sent, by whichever way. `live` is false for what the system kept from last time.
    mutating func receive(_ map: [String: Any], now: Int64, live: Bool = true) {
        let m = Message(map)
        if live, !map.isEmpty { link = .connected }
        switch m.string("path") {
        case "now_playing": return apply(m, now)
        case "queue":
            let at = m.long("position_at")
            if !Self.late(at, queueAt) { queueAt = at; queue = Queue(m) }
        default: break
        }
    }
    private static func late(_ at: Int64, _ last: Int64) -> Bool { at < last && last - at < lateMs }

    private mutating func apply(_ m: Message, _ now: Int64) {
        let at = m.long("position_at"), id = m.string("art_id")
        if Self.late(at, stateAt) {
            // Only the context brings the cover, so a late one still may.
            if let art = m.data("art"), let np = nowPlaying, id == np.mediaId, id != coverId { cover = art; coverId = id; nowPlaying?.colors = NowPlaying(m)?.colors ?? np.colors }
            return
        }
        stateAt = at
        heard = true
        nowPlaying = NowPlaying(m)
        if var np = nowPlaying {
            np.playing = Self.settle(&holdPlaying, np.playing, now)
            np.liked = Self.settle(&holdLiked, np.liked, now)
            np.shuffle = Self.settle(&holdShuffle, np.shuffle, now)
            np.repeats = Self.settle(&holdRepeat, np.repeats, now)
            // Held at pause, the ring isn't to run on.
            if !np.playing { np.advancing = false }
            nowPlaying = np
        }
        if now >= holdVolumeUntil, m.has("volume") { volume = Volume(level: m.int("volume"), most: m.int("volume_max")) }
        if let art = m.data("art") {
            if id != coverId || cover == nil { cover = art; coverId = id }
        } else if id != coverId || id.isEmpty {
            // An answer to a command names a cover without bringing it.
            cover = nil
            coverId = ""
        }
    }
    private static func settle<T>(_ hold: inout Hold<T>?, _ actual: T, _ now: Int64) -> T {
        guard let h = hold else { return actual }
        if now > h.until || h.value == actual { hold = nil; return actual }
        return h.value
    }

    /// Looking for the phone. What it said last stays on show.
    mutating func seek() { if link == .noPhone { link = .connecting } }
    /// It can't be reached.
    mutating func lost() { link = .noPhone }

    // The user's side. Each gives what the phone is to be told.

    mutating func toggle(now: Int64) -> Command {
        if var np = nowPlaying {
            // Freeze the ring where it is rather than let it run on to the phone's answer.
            if np.playing { np.positionMs = np.position(at: now); np.positionAt = now; np.advancing = false }
            np.playing.toggle()
            holdPlaying = Hold(value: np.playing, until: now + Self.holdMs)
            nowPlaying = np
        }
        return Command(name: "toggle")
    }
    mutating func like(now: Int64) -> Command? {
        guard let np = nowPlaying, np.canLike else { return nil }
        nowPlaying?.liked = !np.liked
        holdLiked = Hold(value: !np.liked, until: now + Self.holdMs)
        return Command(name: "like")
    }
    mutating func shuffle(now: Int64) -> Command {
        if let np = nowPlaying { nowPlaying?.shuffle = !np.shuffle; holdShuffle = Hold(value: !np.shuffle, until: now + Self.holdMs) }
        return Command(name: "shuffle")
    }
    /// The phone's cycle: off, all, one, off.
    mutating func cycleRepeat(now: Int64) -> Command {
        if let np = nowPlaying {
            let next: Repeat = np.repeats == .off ? .all : np.repeats == .all ? .one : .off
            nowPlaying?.repeats = next
            holdRepeat = Hold(value: next, until: now + Self.holdMs)
        }
        return Command(name: "repeat")
    }
    mutating func seek(to ms: Int64, now: Int64) -> Command {
        nowPlaying?.positionMs = ms
        nowPlaying?.positionAt = now
        return Command(name: "seek", value: String(ms))
    }
    func skip(to index: Int) -> Command { Command(name: "skip_to", value: String(index)) }

    /// The crown moves the readout at once. The steps go in small batches: `takeTurn`, a moment later.
    mutating func turn(_ by: Int, now: Int64) {
        guard by != 0 else { return }
        holdVolumeUntil = now + Self.volumeHoldMs
        if let v = volume { volume?.level = min(max(v.level + by, 0), v.most) }
        steps += by
    }
    mutating func takeTurn() -> Command? {
        guard steps != 0 else { return nil }
        defer { steps = 0 }
        return Command(name: "volume", value: String(steps))
    }
}

/// Hold-to-seek: the cover becomes a scrubber, for a finger that moves sideways or for the crown.
struct Scrub: Equatable {
    var from: Int64
    var at: Int64
    let duration: Int64
    static let crownMs: Int64 = 5_000

    init(from: Int64, duration: Int64) { self.from = from; at = from; self.duration = duration }
    mutating func move(_ by: Int64) { at = min(max(at + by, 0), max(duration, 0)) }
    /// A screen's width covers half the song, but never less than a minute, so that a short one stays controllable.
    mutating func drag(to x: Double, width: Double) {
        let span = Double(max(duration / 2, 60_000))
        at = from
        if width > 0 { move(whole(x / width * span)) }
    }
    var fraction: Double { duration <= 0 ? 0 : Double(at) / Double(duration) }
}

/// Whole steps from where the crown stands. It goes round from `turns` to 0.
struct Crown {
    static let turns = 1_000.0
    private var last = 0
    mutating func steps(to value: Double) -> Int {
        let at = Int(whole(value.rounded())), all = Int(Self.turns)
        var by = at - last
        if by > all / 2 { by -= all } else if by < -all / 2 { by += all }
        last = at
        return by
    }
}

func clock(_ ms: Int64) -> String {
    let s = max(ms / 1000, 0)
    return "\(s / 60):\(s % 60 < 10 ? "0" : "")\(s % 60)"
}
func difference(_ ms: Int64) -> String { (ms < 0 ? "\u{2212}" : "+") + clock(abs(ms)) }
