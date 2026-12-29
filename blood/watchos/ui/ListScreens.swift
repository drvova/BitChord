import SwiftUI
import UIKit

/// Up Next. Asked for again whenever the song changes, so the list is never the one from two songs ago. The covers come a
/// moment after the text.
struct QueueScreen: View {
    @ObservedObject var link: PhoneLink
    let play: (Int) -> Void

    var body: some View {
        ScrollView {
            LazyVStack(spacing: 4) {
                if let queue = link.remote.queue {
                    if queue.rows.isEmpty { Hint(text: "Nothing up next") }
                    ForEach(queue.rows) { row in
                        Cell(dimmed: row.index < queue.current, action: { play(row.index) }) { QueueLine(row: row, current: row.index == queue.current) }
                    }
                } else {
                    Hint(text: "Loading…")
                }
            }
        }
        .navigationTitle("Up Next")
        .task(id: link.remote.nowPlaying?.mediaId) { link.askQueue() }
    }
}

private struct QueueLine: View {
    let row: QueueRow
    let current: Bool
    var body: some View {
        ZStack {
            Color.white.opacity(0.10)
            if let art = row.art, let image = UIImage(data: art) { Image(uiImage: image).resizable().scaledToFill() }
        }
        .frame(width: 34, height: 34)
        .clipShape(RoundedRectangle(cornerRadius: 7))
        VStack(alignment: .leading, spacing: 0) {
            if current { Text("NOW PLAYING").font(.small).foregroundStyle(Color.love) }
            Text(row.title).font(.rowTitle).foregroundStyle(.white)
            Text(row.artist).font(.rowDetail).foregroundStyle(Color.second)
        }
        .lineLimit(1)
        Spacer(minLength: 0)
    }
}

/// Shuffle, repeat and love, with the state each is in on the phone.
struct MoreScreen: View {
    @ObservedObject var link: PhoneLink

    var body: some View {
        ScrollView {
            LazyVStack(spacing: 4) {
                if let np = link.remote.nowPlaying {
                    toggle("shuffle", "Shuffle", np.shuffle ? "On" : "Off", np.shuffle) { link.shuffle() }
                    toggle(np.repeats == .one ? "repeat.1" : "repeat", "Repeat", np.repeats == .one ? "One" : np.repeats == .all ? "All" : "Off", np.repeats != .off) { link.cycleRepeat() }
                    if np.canLike { toggle(np.liked ? "heart.fill" : "heart", np.liked ? "Loved" : "Love", "", np.liked, .love) { link.like() } }
                } else {
                    Hint(text: "Not Playing")
                }
            }
        }
        .navigationTitle("More")
    }

    /// On: a filled disc, as the phone's player shows shuffle and repeat.
    private func toggle(_ glyph: String, _ label: String, _ value: String, _ on: Bool, _ tint: Color? = nil, action: @escaping () -> Void) -> some View {
        let front: Color = on ? tint ?? .black : .white, disc: Color = on ? tint?.opacity(0.20) ?? .white : .white.opacity(0.12)
        return Cell(action: action) {
            Image(systemName: glyph)
                .font(.system(size: 15, weight: .semibold))
                .foregroundStyle(front)
                .frame(width: 32, height: 32)
                .background(disc, in: Circle())
            Text(label).font(.rowTitle).foregroundStyle(.white)
            Spacer(minLength: 0)
            Text(value).font(.rowDetail).foregroundStyle(Color.second)
        }
        .accessibilityElement(children: .ignore)
        .accessibilityLabel(label)
        .accessibilityValue(value)
        .accessibilityAddTraits(.isButton)
        .accessibilityAction(.default, action)
    }
}

private struct Cell<Content: View>: View {
    var dimmed = false
    let action: () -> Void
    @ViewBuilder let content: () -> Content
    var body: some View {
        Button(action: action) {
            HStack(spacing: 10, content: content)
                .padding(.horizontal, 12)
                .padding(.vertical, 9)
                .frame(maxWidth: .infinity)
                .background(Color.cell, in: RoundedRectangle(cornerRadius: 22))
                .opacity(dimmed ? 0.5 : 1)
        }
        .buttonStyle(Dip(to: 0.97))
    }
}

private struct Hint: View {
    let text: String
    var body: some View { Text(text).font(.songArtist).foregroundStyle(Color.second).padding(.vertical, 12) }
}
