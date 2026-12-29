import SwiftUI

extension Color {
    init(_ shade: Shade) { self.init(red: shade.red, green: shade.green, blue: shade.blue) }
    /// The phone's red: Love, and nothing much else.
    static let love = Color(red: 0.980, green: 0.176, blue: 0.282)
    /// Text in second place.
    static let second = Color(red: 0.557, green: 0.557, blue: 0.576)
    static let cell = Color(red: 0.110, green: 0.110, blue: 0.118)
}

/// Theme.kt's sizes, under names that SwiftUI hasn't taken. The typeface is San Francisco, which is the watch's own.
extension Font {
    static let songTitle = Font.system(size: 15, weight: .semibold)
    static let songArtist = Font.system(size: 13)
    static let dimTitle = Font.system(size: 17, weight: .bold)
    static let rowTitle = Font.system(size: 14, weight: .medium)
    static let rowDetail = Font.system(size: 12)
    static let pill = Font.system(size: 14, weight: .semibold)
    static let small = Font.system(size: 11, weight: .medium)
}

/// Dips when it is pressed.
struct Dip: ButtonStyle {
    var to: CGFloat = 0.88
    func makeBody(configuration: Configuration) -> some View {
        configuration.label.scaleEffect(configuration.isPressed ? to : 1).animation(.easeOut(duration: 0.12), value: configuration.isPressed)
    }
}

struct GlyphButton: View {
    let glyph: String
    let label: String
    let size: CGFloat
    let glyphSize: CGFloat
    var tint = Color.white
    var disc = Color.clear
    var enabled = true
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            Image(systemName: glyph)
                .font(.system(size: glyphSize, weight: .semibold))
                .foregroundStyle(tint.opacity(enabled ? 1 : 0.35))
                .frame(width: size, height: size)
                .background(disc, in: Circle())
                .contentShape(Circle())
        }
        .buttonStyle(Dip())
        .disabled(!enabled)
        .accessibilityLabel(label)
    }
}

/// The phone player's backdrop, as MeshBackground.kt draws it: four colours from the cover, one towards each corner.
struct Mesh: View {
    let colors: [Shade]
    private static let anchors = [UnitPoint(x: 0.20, y: 0.25), UnitPoint(x: 0.80, y: 0.20), UnitPoint(x: 0.25, y: 0.75), UnitPoint(x: 0.75, y: 0.80)]

    var body: some View {
        let mesh = Shade.mesh(colors)
        GeometryReader { space in
            let radius = max(space.size.width, space.size.height) * 0.62
            ZStack {
                Color(mesh[0].dimmed)
                ForEach(0..<4, id: \.self) { i in
                    RadialGradient(colors: [Color(mesh[i]).opacity(0.85), Color(mesh[i]).opacity(0)], center: Self.anchors[i], startRadius: 0, endRadius: radius)
                }
                // White text has to hold at a glance.
                LinearGradient(colors: [.black.opacity(0.30), .black.opacity(0.18), .black.opacity(0.55)], startPoint: .top, endPoint: .bottom)
            }
        }
        .animation(.easeInOut(duration: 0.9), value: colors)
        .ignoresSafeArea()
    }
}
