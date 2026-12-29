import SwiftUI

/// BitChord's mark: wearos' ic_logo.xml, on its 730 by 484.
struct Mark: Shape {
    func path(in rect: CGRect) -> Path {
        func at(_ x: CGFloat, _ y: CGFloat) -> CGPoint { CGPoint(x: rect.minX + x / 730 * rect.width, y: rect.minY + y / 484 * rect.height) }
        var p = Path()
        p.move(to: at(6.7, 316.9))
        p.addCurve(to: at(72.4, 300.2), control1: at(20.2, 294.2), control2: at(49.7, 286.6))
        p.addLine(to: at(72.4, 300.2))
        p.addCurve(to: at(667.8, 359.4), control1: at(237.6, 398.3), control2: at(510.1, 407.3))
        p.addCurve(to: at(727.6, 391.4), control1: at(693.1, 351.8), control2: at(719.9, 366.1))
        p.addCurve(to: at(695.6, 451.2), control1: at(735.3, 416.7), control2: at(721, 443.5))
        p.addCurve(to: at(23.5, 382.6), control1: at(514.6, 506.1), control2: at(213.7, 495.5))
        p.addCurve(to: at(6.7, 316.9), control1: at(0.7, 369.1), control2: at(-6.8, 339.7))
        p.closeSubpath()
        p.move(to: at(77.8, 154.9))
        p.addCurve(to: at(132.8, 141.7), control1: at(89.4, 136), control2: at(114, 130.1))
        p.addCurve(to: at(643.5, 201.4), control1: at(270.5, 226.4), control2: at(480.5, 250.9))
        p.addCurve(to: at(693.3, 228.1), control1: at(664.6, 195), control2: at(686.9, 207))
        p.addCurve(to: at(666.7, 277.9), control1: at(699.7, 249.2), control2: at(687.8, 271.5))
        p.addCurve(to: at(91, 209.8), control1: at(480.6, 334.4), control2: at(249.2, 307))
        p.addCurve(to: at(77.8, 154.9), control1: at(72.2, 198.2), control2: at(66.2, 173.6))
        p.closeSubpath()
        p.move(to: at(140.5, 15.3))
        p.addCurve(to: at(184.5, 4.7), control1: at(149.7, 0.2), control2: at(169.4, -4.5))
        p.addCurve(to: at(634.7, 54.1), control1: at(304.8, 78.2), control2: at(456.3, 94.9))
        p.addCurve(to: at(672.9, 78.2), control1: at(651.9, 50.2), control2: at(669, 61))
        p.addCurve(to: at(648.9, 116.4), control1: at(676.9, 95.3), control2: at(666.1, 112.5))
        p.addCurve(to: at(151.1, 59.2), control1: at(453.7, 161), control2: at(286.2, 141.8))
        p.addCurve(to: at(140.5, 15.3), control1: at(136.1, 50), control2: at(131.3, 30.4))
        p.closeSubpath()
        return p
    }
}
