import SwiftUI

@main
struct BitChordWatchApp: App {
    @StateObject private var link = PhoneLink()
    @Environment(\.scenePhase) private var phase

    var body: some Scene {
        WindowGroup {
            Screens(link: link).onAppear { link.open() }
        }
        .onChange(of: phase) { _, now in if now == .active { link.look() } }
    }
}

enum Page: Hashable { case queue, more }

/// Player at the root, Up Next and More over it: WearApp.kt, but for its page of outputs. iOS lets nobody but the user
/// choose where an iPhone's sound goes, and this watch doesn't play.
struct Screens: View {
    @ObservedObject var link: PhoneLink
    @State private var path: [Page] = []
    /// The wrist is down.
    @Environment(\.isLuminanceReduced) private var dim

    var body: some View {
        // Under the dim one the rest stays, so waking up lands exactly where it was.
        ZStack {
            NavigationStack(path: $path) {
                root.navigationDestination(for: Page.self) { page in
                    switch page {
                    case .queue: QueueScreen(link: link) { index in link.skip(to: index); path = [] }
                    case .more: MoreScreen(link: link)
                    }
                }
            }
            if dim, let np = link.remote.nowPlaying { DimPlayer(np: np) }
        }
    }

    @ViewBuilder private var root: some View {
        let remote = link.remote
        // What the phone said last is still the best to show while it is asked again. Only "no phone at all" replaces it.
        if remote.link == .noPhone {
            Notice(title: "Phone not connected", text: "Open BitChord on your phone, and keep it near your watch.", action: "Try again", mesh: false) { link.look() }
        } else if let np = remote.nowPlaying {
            PlayerScreen(np: np, link: link) { path.append($0) }
        } else if !remote.heard {
            VStack(spacing: 10) {
                ProgressView().frame(width: 32, height: 32)
                Text("Connecting…").font(.songArtist).foregroundStyle(Color.second)
            }
        } else {
            Notice(title: "Not Playing", text: "Play something in BitChord on your phone.", action: "Resume", mesh: true) { link.toggle() }
        }
    }
}

struct Notice: View {
    let title: String
    let text: String
    let action: String
    let mesh: Bool
    let act: () -> Void

    var body: some View {
        ZStack {
            if mesh { Mesh(colors: []) }
            VStack(spacing: 4) {
                if !mesh { Image(systemName: "iphone").font(.system(size: 24)).foregroundStyle(Color.second) }
                Text(title).font(.songTitle)
                Text(text).font(.rowDetail).foregroundStyle(.white.opacity(0.7)).padding(.bottom, 8)
                // The phone app's main button: white, with black on it.
                Button(action: act) {
                    Text(action).font(.pill).foregroundStyle(.black).padding(.horizontal, 22).padding(.vertical, 9).background(.white, in: Capsule())
                }
                .buttonStyle(Dip(to: 0.95))
            }
            .multilineTextAlignment(.center)
            .padding(.horizontal, 12)
        }
    }
}

/// The player while the wrist is down: Ambient.kt. Black, the song and BitChord's mark, and nothing that moves.
struct DimPlayer: View {
    let np: NowPlaying
    var body: some View {
        GeometryReader { space in
            VStack(spacing: 2) {
                Text(np.title).font(.dimTitle).foregroundStyle(.white.opacity(0.9)).lineLimit(2)
                Text(np.artist).font(.songArtist).foregroundStyle(.white.opacity(0.55)).lineLimit(1)
            }
            .multilineTextAlignment(.center)
            .padding(.horizontal, space.size.width * 0.08)
            .frame(maxWidth: .infinity, maxHeight: .infinity)
            Mark().fill(.white.opacity(0.55))
                .frame(width: space.size.height * 0.11 * 730 / 484, height: space.size.height * 0.11)
                .position(x: space.size.width / 2, y: space.size.height * 0.92)
        }
        .background(Color.black.ignoresSafeArea())
    }
}
