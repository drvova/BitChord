import SwiftUI
import UIKit
import WatchKit

/// The phone's player on the wrist, as NowPlayingScreen.kt has it: the cover is the play button, with the progress round it, and
/// held it becomes a scrubber. The crown is the volume, and seeks while there is a scrubber.
struct PlayerScreen: View {
    let np: NowPlaying
    @ObservedObject var link: PhoneLink
    let open: (Page) -> Void

    @State private var scrub: Scrub?
    /// A finger is on it. This ends by itself however the finger leaves.
    @GestureState private var held = false
    @FocusState private var listening: Bool
    @State private var turned = 0.0
    @State private var crown = Crown()
    /// These change with every touch of the scrubber and every step of the volume, and begin the wait for the last one anew.
    @State private var scrubs = 0
    @State private var steps = 0
    @State private var volumeShown = false

    var body: some View {
        GeometryReader { space in
            let w = space.size.width, h = space.size.height, disc = min(w * 0.46, h * 0.44)
            VStack(spacing: 0) {
                Text(np.title).font(.songTitle).lineLimit(1).frame(maxWidth: w * 0.92)
                Text(np.artist).font(.songArtist).foregroundStyle(.white.opacity(0.66)).lineLimit(1).frame(maxWidth: w * 0.86)
                Spacer(minLength: 2)
                HStack(spacing: w * 0.015) {
                    GlyphButton(glyph: "backward.fill", label: "Previous", size: w * 0.2, glyphSize: w * 0.1) { link.previous() }
                    PlayDisc(np: np, cover: link.cover, size: disc, scrub: scrub)
                        .gesture(hold(width: w).exclusively(before: TapGesture().onEnded { if scrub == nil { link.toggle() } else { commit() } }))
                        .accessibilityElement()
                        .accessibilityLabel(np.playing ? "Pause" : "Play")
                        .accessibilityAddTraits(.isButton)
                        .accessibilityAction { link.toggle() }
                    GlyphButton(glyph: "forward.fill", label: "Next", size: w * 0.2, glyphSize: w * 0.1, enabled: np.hasNext) { link.next() }
                }
                Spacer(minLength: 2)
                HStack(spacing: w * 0.045) {
                    if np.canLike {
                        chip(np.liked ? "heart.fill" : "heart", np.liked ? "Loved" : "Love", w, np.liked ? .love : .white) { link.like() }
                    }
                    chip("list.bullet", "Up Next", w) { open(.queue) }
                    chip("ellipsis", "More", w) { open(.more) }
                }
            }
            .frame(width: w, height: h)
            if volumeShown, let volume = link.remote.volume { VolumeReadout(volume: volume, height: h).frame(width: w, height: h, alignment: .trailing) }
        }
        .background(Mesh(colors: np.colors))
        // The crown goes to whichever screen is on top, so this one takes it back whenever Up Next or More is left.
        .focusable()
        .focused($listening)
        .focusEffectDisabled()
        .onAppear { listening = true }
        .digitalCrownRotation($turned, from: 0, through: Crown.turns, by: 1, sensitivity: .low, isContinuous: true, isHapticFeedbackEnabled: true)
        .onChange(of: turned) { _, now in turn(crown.steps(to: now)) }
        // A new song makes the old place meaningless.
        .onChange(of: np.mediaId) { scrub = nil }
        .onChange(of: held) { _, now in if now { begin() }; scrubs += 1 }
        .task(id: scrubs) {
            // Let go and left alone for a moment: that is the answer.
            guard scrub != nil, !held, (try? await Task.sleep(for: .milliseconds(1_200))) != nil else { return }
            commit()
        }
        .task(id: steps) {
            guard steps > 0 else { return }
            withAnimation(.easeOut(duration: 0.12)) { volumeShown = true }
            guard (try? await Task.sleep(for: .milliseconds(1_400))) != nil else { return }
            withAnimation(.easeOut(duration: 0.4)) { volumeShown = false }
        }
    }

    private func chip(_ glyph: String, _ label: String, _ w: CGFloat, _ tint: Color = .white, action: @escaping () -> Void) -> some View {
        GlyphButton(glyph: glyph, label: label, size: w * 0.17, glyphSize: w * 0.08, tint: tint, disc: .white.opacity(0.14), action: action)
    }

    private func turn(_ by: Int) {
        guard by != 0 else { return }
        if scrub != nil { scrub?.move(Int64(by) * Scrub.crownMs); scrubs += 1 } else { link.turn(by); steps += 1 }
    }
    private func commit() {
        if let to = scrub?.at { link.seek(to: to) }
        scrub = nil
    }
    private func begin() {
        guard np.durationMs > 0 else { return }
        scrub = Scrub(from: scrub?.at ?? np.position(at: PhoneLink.now), duration: np.durationMs)
        WKInterfaceDevice.current().play(.click)
    }
    private func hold(width: CGFloat) -> some Gesture {
        LongPressGesture(minimumDuration: 0.4).sequenced(before: DragGesture(minimumDistance: 0))
            .updating($held) { value, state, _ in if case .second(true, _) = value { state = true } }
            .onChanged { value in if case .second(true, let drag?) = value { scrub?.drag(to: drag.translation.width, width: width) } }
    }
}

/// The cover, round, with the progress round it and the glyph on top. While the phone is still finding a song the ring turns
/// instead, so a slow one reads as "working" and not as a tap that didn't land.
struct PlayDisc: View {
    let np: NowPlaying
    let cover: UIImage?
    let size: CGFloat
    let scrub: Scrub?

    var body: some View {
        let turning = np.buffering && scrub == nil, stroke: CGFloat = scrub == nil ? 3.5 : 5
        ZStack {
            TimelineView(.animation(minimumInterval: turning ? nil : 0.5, paused: !np.playing)) { time in
                let ms = Int64(time.date.timeIntervalSince1970 * 1000)
                ZStack {
                    Circle().strokeBorder(.white.opacity(0.22), lineWidth: stroke)
                    Circle().inset(by: stroke / 2)
                        .trim(from: 0, to: turning ? 70.0 / 360 : scrub?.fraction ?? np.progress(at: ms))
                        .stroke(scrub == nil ? Color.white : Color.love, style: StrokeStyle(lineWidth: stroke, lineCap: .round))
                        .rotationEffect(.degrees((turning ? Double(ms % 1_100) / 1_100 * 360 : 0) - 90))
                }
            }
            ZStack {
                Color.white.opacity(0.12)
                if let cover { Image(uiImage: cover).resizable().scaledToFill() }
                Color.black.opacity(scrub != nil ? 0.62 : cover != nil ? 0.30 : 0)
                if let scrub {
                    VStack(spacing: 0) {
                        Text(clock(scrub.at)).font(.songTitle)
                        Text(difference(scrub.at - scrub.from)).font(.small).foregroundStyle(.white.opacity(0.7))
                    }
                    .monospacedDigit()
                } else {
                    Image(systemName: np.playing ? "pause.fill" : "play.fill").font(.system(size: size * 0.32))
                }
            }
            .frame(width: size * 0.87, height: size * 0.87)
            .clipShape(Circle())
        }
        .frame(width: size, height: size)
        .contentShape(Circle())
        .scaleEffect(scrub == nil ? 1 : 1.04)
        .animation(.easeOut(duration: 0.12), value: scrub == nil)
    }
}

/// The volume beside the crown, while that turns and a moment after. Wear OS draws it along the round edge.
struct VolumeReadout: View {
    let volume: Volume
    let height: CGFloat
    var body: some View {
        HStack(spacing: 5) {
            HStack(spacing: 3) {
                Image(systemName: "speaker.wave.2.fill").font(.system(size: 11))
                Text("\(Int((volume.fraction * 100).rounded()))").font(.small)
            }
            .padding(.horizontal, 7)
            .padding(.vertical, 4)
            .background(.black.opacity(0.55), in: Capsule())
            ZStack(alignment: .bottom) {
                Capsule().fill(.white.opacity(0.25))
                Capsule().fill(.white).frame(height: height * 0.4 * volume.fraction)
            }
            .frame(width: 6, height: height * 0.4)
        }
        .accessibilityElement(children: .ignore)
        .accessibilityLabel("Volume")
        .allowsHitTesting(false)
    }
}
