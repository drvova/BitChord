import Combine
import UIKit
import WatchConnectivity
import WatchKit

/// The line to the phone: carries what `Remote` decides. Main thread only, but for what WatchConnectivity calls.
final class PhoneLink: NSObject, ObservableObject, WCSessionDelegate {
    @Published private(set) var remote = Remote() {
        didSet {
            if remote.coverId != oldValue.coverId || (remote.cover == nil) != (oldValue.cover == nil) { cover = remote.cover.flatMap { UIImage(data: $0) } }
            if let buzz = Buzz.between(oldValue.nowPlaying, remote.nowPlaying) { WKInterfaceDevice.current().play(buzz == .paused ? .stop : .start) }
        }
    }
    @Published private(set) var cover: UIImage?
    /// The latest search for the phone.
    private var search = 0
    private var turning = false

    static var now: Int64 { Int64(Date().timeIntervalSince1970 * 1000) }

    func open() {
        guard WCSession.isSupported() else { remote.lost(); return }
        WCSession.default.delegate = self
        WCSession.default.activate()
        look()
    }

    /// Asks the phone how things are, and gives it a moment to turn up.
    func look() {
        remote.seek()
        search += 1
        let mine = search
        if WCSession.default.isReachable { send(.sync) }
        DispatchQueue.main.asyncAfter(deadline: .now() + 6) { [weak self] in
            guard let self, self.search == mine, !WCSession.default.isReachable || self.remote.link != .connected else { return }
            self.remote.lost()
        }
    }

    /// Never sent twice: a toggle that did get there would be undone.
    private func send(_ command: Command?) {
        guard let command else { return }
        WCSession.default.sendMessage(command.message, replyHandler: { [weak self] answer in
            DispatchQueue.main.async { self?.remote.receive(answer, now: Self.now) }
        }, errorHandler: { [weak self] _ in
            // It may be busy. One that is gone isn't within reach either.
            DispatchQueue.main.async { if !WCSession.default.isReachable { self?.remote.lost() } }
        })
    }

    func toggle() { send(remote.toggle(now: Self.now)) }
    func next() { send(.next) }
    func previous() { send(.previous) }
    func like() { send(remote.like(now: Self.now)) }
    func shuffle() { send(remote.shuffle(now: Self.now)) }
    func cycleRepeat() { send(remote.cycleRepeat(now: Self.now)) }
    func seek(to ms: Int64) { send(remote.seek(to: ms, now: Self.now)) }
    func skip(to index: Int) { send(remote.skip(to: index)) }
    func askQueue() { send(.queue) }

    /// The crown, in small batches, so that a fast spin is a handful of messages rather than dozens.
    func turn(_ steps: Int) {
        remote.turn(steps, now: Self.now)
        if turning { return }
        turning = true
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.09) { [weak self] in
            guard let self else { return }
            self.turning = false
            self.send(self.remote.takeTurn())
        }
    }

    // These come on another thread.

    func session(_ session: WCSession, activationDidCompleteWith state: WCSessionActivationState, error: Error?) {
        // What the phone said last, so there is something to see at once.
        let kept = session.receivedApplicationContext, there = session.isCompanionAppInstalled
        DispatchQueue.main.async {
            if !kept.isEmpty { self.remote.receive(kept, now: Self.now, live: false) }
            if there { self.look() } else { self.remote.lost() }
        }
    }
    func sessionReachabilityDidChange(_ session: WCSession) { DispatchQueue.main.async { self.look() } }
    func session(_ session: WCSession, didReceiveApplicationContext context: [String: Any]) {
        DispatchQueue.main.async { self.remote.receive(context, now: Self.now) }
    }
    func session(_ session: WCSession, didReceiveMessage message: [String: Any]) {
        DispatchQueue.main.async { self.remote.receive(message, now: Self.now) }
    }
}
