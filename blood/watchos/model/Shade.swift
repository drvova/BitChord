/// A colour, from 0 to 1 each.
struct Shade: Equatable {
    var red, green, blue: Double

    init(red: Double, green: Double, blue: Double) { self.red = red; self.green = green; self.blue = blue }
    init(argb: UInt32) { self.init(red: Double(argb >> 16 & 255) / 255, green: Double(argb >> 8 & 255) / 255, blue: Double(argb & 255) / 255) }
    init(hue: Double, saturation: Double, lightness: Double) {
        let c = (1 - abs(2 * lightness - 1)) * saturation, h = hue * 6, x = c * (1 - abs(h.truncatingRemainder(dividingBy: 2) - 1)), m = lightness - c / 2
        let (r, g, b) = h < 1 ? (c, x, 0) : h < 2 ? (x, c, 0) : h < 3 ? (0, c, x) : h < 4 ? (0, x, c) : h < 5 ? (x, 0, c) : (c, 0, x)
        self.init(red: r + m, green: g + m, blue: b + m)
    }
    var hsl: (hue: Double, saturation: Double, lightness: Double) {
        let top = max(red, green, blue), low = min(red, green, blue), d = top - low, l = (top + low) / 2
        guard d > 0 else { return (0, 0, l) }
        let h = top == red ? (green - blue) / d : top == green ? (blue - red) / d + 2 : (red - green) / d + 4
        return ((h < 0 ? h + 6 : h) / 6, d / (1 - abs(2 * l - 1)), l)
    }

    /// BitChord's own colours, for when there is no cover to take them from.
    static let brand = [0xFFFA2D48, 0xFF7B2FF7, 0xFFFF7A45, 0xFF2E1A8A].map { Shade(argb: $0) }
    /// The four of the player's backdrop, as MeshBackground.kt tunes them: richer, and neither muddy nor glaring.
    static func mesh(_ colors: [Shade]) -> [Shade] {
        ((colors.isEmpty ? brand : colors) + brand).prefix(4).map {
            let c = $0.hsl
            return Shade(hue: c.hue, saturation: min(c.saturation * 1.35, 1), lightness: min(max(c.lightness, 0.28), 0.58))
        }
    }
    /// What lies under them.
    var dimmed: Shade { let c = hsl; return Shade(hue: c.hue, saturation: c.saturation, lightness: 0.12) }
}
