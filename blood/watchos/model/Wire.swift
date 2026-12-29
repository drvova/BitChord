import Foundation

// What the iPhone and the watch say to each other, by the names of WearProtocol.kt. ../ios/wire.m is the phone's end.

/// A number from a message. The phone's are `NSNumber`s, and Swift's own where the tests read a file.
private func double(_ x: Any?) -> Double? {
    switch x {
    case let n as NSNumber: return n.doubleValue
    case let n as Double: return n
    case let n as Int: return Double(n)
    case let n as Bool: return n ? 1 : 0
    default: return nil
    }
}
/// Nothing the phone says is as large as this, and converting something larger would end the app.
private let most = 9e15
func whole(_ x: Double) -> Int64 { x.isFinite ? Int64(min(max(x, -most), most)) : 0 }

/// One message, or the application context.
struct Message {
    let map: [String: Any]
    init(_ map: [String: Any]) { self.map = map }

    func has(_ key: String) -> Bool { map[key] != nil }
    func string(_ key: String) -> String { map[key] as? String ?? "" }
    func data(_ key: String) -> Data? { (map[key] as? Data).flatMap { $0.isEmpty ? nil : $0 } }
    func bool(_ key: String, _ otherwise: Bool = false) -> Bool { double(map[key]).map { $0 != 0 } ?? otherwise }
    func long(_ key: String) -> Int64 { whole(double(map[key]) ?? 0) }
    /// An `Int` has 32 bits on most watches.
    func int(_ key: String) -> Int { Int(clamping: long(key)) }
    func real(_ key: String, _ otherwise: Double) -> Double { double(map[key]) ?? otherwise }
    func list(_ key: String) -> [Any] { map[key] as? [Any] ?? [] }
}

/// What the watch asks of the phone.
struct Command: Equatable {
    let name: String
    var value = ""
    var message: [String: Any] { ["command": name, "value": value] }

    static let sync = Command(name: "sync")
    static let next = Command(name: "next")
    static let previous = Command(name: "previous")
    static let queue = Command(name: "queue")
}

/// Media3's numbers, which the phone sends for any system.
enum Repeat: Int { case off = 0, one = 1, all = 2 }

/// What the phone says is playing.
struct NowPlaying: Equatable {
    var mediaId: String
    var title: String
    var artist: String
    var playing: Bool
    var advancing: Bool
    var positionMs: Int64
    var positionAt: Int64
    var durationMs: Int64
    var speed: Double
    var hasNext: Bool
    var liked: Bool
    var canLike: Bool
    var shuffle: Bool
    var repeats: Repeat
    var colors: [Shade]

    /// Nil for "connected, but nothing queued on the phone".
    init?(_ m: Message) {
        guard m.bool("has_track") else { return nil }
        mediaId = m.string("media_id")
        title = m.string("title")
        artist = m.string("artist")
        playing = m.bool("playing")
        advancing = m.bool("advancing")
        positionMs = m.long("position_ms")
        positionAt = m.long("position_at")
        durationMs = m.long("duration_ms")
        speed = m.real("speed", 1)
        hasNext = m.bool("has_next")
        liked = m.bool("liked")
        canLike = m.bool("can_like")
        shuffle = m.bool("shuffle")
        repeats = Repeat(rawValue: m.int("repeat")) ?? .off
        colors = m.list("colors").compactMap { double($0) }.map { Shade(argb: UInt32(truncatingIfNeeded: whole($0))) }
    }

    /// Where the playhead is now, run on from the phone's last reading while it is moving.
    func position(at wallMs: Int64) -> Int64 {
        guard advancing, durationMs > 0 else { return positionMs }
        return min(positionMs + whole(Double(max(wallMs - positionAt, 0)) * speed), durationMs)
    }
    func progress(at wallMs: Int64) -> Double {
        durationMs <= 0 ? 0 : min(max(Double(position(at: wallMs)) / Double(durationMs), 0), 1)
    }
    /// Play was pressed, and nothing is heard yet.
    var buffering: Bool { playing && !advancing }
}

/// The volume, in the phone's steps.
struct Volume: Equatable {
    var level: Int
    var most: Int
    var fraction: Double { most <= 0 ? 0 : Double(level) / Double(most) }
}

struct QueueRow: Equatable, Identifiable {
    let index: Int
    let title: String
    let artist: String
    let art: Data?
    var id: Int { index }
}

struct Queue: Equatable {
    let rows: [QueueRow]
    let current: Int

    init(_ m: Message) {
        rows = m.list("items").compactMap { $0 as? [String: Any] }.map { row in
            let r = Message(row)
            return QueueRow(index: r.int("index"), title: r.string("title"), artist: r.string("artist"), art: r.data("art"))
        }
        current = m.int("current_index")
    }
}
