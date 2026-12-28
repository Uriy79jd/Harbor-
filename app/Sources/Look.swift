import SwiftUI
import UIKit

/// Harbor's own signs, drawn in a square of 24.
enum Glyph {
    case wheel, prompt, lines, check, back, home, recents

    var path: UIBezierPath {
        let p = UIBezierPath()
        func line(_ points: (CGFloat, CGFloat)...) {
            for (i, q) in points.enumerated() {
                let c = CGPoint(x: q.0, y: q.1)
                if i == 0 { p.move(to: c) } else { p.addLine(to: c) }
            }
        }
        func ring(_ r: CGFloat, from: CGFloat = 0, to: CGFloat = 2 * .pi) {
            p.move(to: CGPoint(x: 12 + r * cos(from), y: 12 + r * sin(from)))
            p.addArc(withCenter: CGPoint(x: 12, y: 12), radius: r, startAngle: from, endAngle: to, clockwise: true)
        }
        switch self {
        case .wheel:                // a ship's wheel
            ring(6.4)
            ring(1.7)
            for i in 0..<8 {
                let a = CGFloat(i) * .pi / 4
                line((12 + 1.9 * cos(a), 12 + 1.9 * sin(a)), (12 + 10 * cos(a), 12 + 10 * sin(a)))
            }
        case .prompt:
            line((5, 6.5), (11, 12), (5, 17.5))
            line((13, 17.5), (19.5, 17.5))
        case .lines:
            line((4.5, 6.5), (19.5, 6.5))
            line((4.5, 12), (13, 12))
            line((4.5, 17.5), (16.5, 17.5))
        case .check:
            ring(8.8, from: -0.55, to: 2 * .pi - 1.35)
            line((8.2, 11.6), (11.6, 15), (19.5, 5.6))
        case .back:
            line((15, 5), (8, 12), (15, 19))
        case .home:
            ring(6.8)
        case .recents:
            p.append(UIBezierPath(roundedRect: CGRect(x: 5.6, y: 5.6, width: 12.8, height: 12.8), cornerRadius: 3.4))
        }
        return p
    }
}

/// Draws a glyph at whatever size it is given.
final class GlyphView: UIView {
    override class var layerClass: AnyClass { CAShapeLayer.self }
    private var shape: CAShapeLayer { layer as! CAShapeLayer }
    private let glyph: Glyph
    private let weight: CGFloat
    var color: UIColor = .white { didSet { shape.strokeColor = color.cgColor } }

    init(_ glyph: Glyph, weight: CGFloat = 1.9) {
        self.glyph = glyph
        self.weight = weight
        super.init(frame: .zero)
        isUserInteractionEnabled = false
        shape.fillColor = nil
        shape.strokeColor = color.cgColor
        shape.lineCap = .round
        shape.lineJoin = .round
    }

    required init?(coder: NSCoder) { fatalError("not used") }

    override func layoutSubviews() {
        super.layoutSubviews()
        let s = min(bounds.width, bounds.height) / 24
        let p = glyph.path
        p.apply(CGAffineTransform(scaleX: s, y: s))
        CATransaction.begin()
        CATransaction.setDisableActions(true)
        shape.path = p.cgPath
        shape.lineWidth = weight * s
        CATransaction.commit()
    }
}

struct GlyphShape: Shape {
    let glyph: Glyph
    func path(in r: CGRect) -> Path {
        Path(glyph.path.cgPath).applying(CGAffineTransform(scaleX: r.width / 24, y: r.height / 24)).offsetBy(dx: r.minX, dy: r.minY)
    }
}

/// The apps on the home screen.
enum AppID: String, CaseIterable {
    case settings, terminal, log, tests

    var title: String {
        switch self {
        case .settings: return "Settings"
        case .terminal: return "Terminal"
        case .log: return "System log"
        case .tests: return "Tests"
        }
    }
    var glyph: Glyph {
        switch self {
        case .settings: return .wheel
        case .terminal: return .prompt
        case .log: return .lines
        case .tests: return .check
        }
    }
    /// The colour of its glass.
    var tint: SIMD4<Float> {
        switch self {
        case .settings: return [0.33, 0.44, 0.56, 0.74]
        case .terminal: return [0.05, 0.09, 0.18, 0.82]
        case .log: return [0.03, 0.45, 0.48, 0.74]
        case .tests: return [0.91, 0.42, 0.22, 0.76]
        }
    }
}

extension UIFont {
    /// Large words and numbers are set wide.
    static func wide(_ size: CGFloat, _ weight: UIFont.Weight) -> UIFont { .systemFont(ofSize: size, weight: weight, width: .expanded) }
}

extension Font {
    static func wide(_ size: CGFloat, _ weight: Font.Weight, _ style: Font.TextStyle = .title) -> Font {
        .system(size: UIFontMetrics(forTextStyle: style == .title ? .title1 : .headline).scaledValue(for: size), weight: weight).width(.expanded)
    }
}

/// Colours inside apps, for light and dark.
enum Ink {
    private static func pair(_ light: (CGFloat, CGFloat, CGFloat, CGFloat), _ dark: (CGFloat, CGFloat, CGFloat, CGFloat)) -> UIColor {
        UIColor { $0.userInterfaceStyle == .dark ? UIColor(red: dark.0, green: dark.1, blue: dark.2, alpha: dark.3)
            : UIColor(red: light.0, green: light.1, blue: light.2, alpha: light.3) }
    }
    static let page = pair((0.910, 0.937, 0.957, 1), (0.031, 0.055, 0.098, 1))
    static let card = pair((1, 1, 1, 0.86), (1, 1, 1, 0.075))
    static let text = pair((0.043, 0.102, 0.180, 1), (0.925, 0.949, 0.973, 1))
    static let quiet = pair((0.043, 0.102, 0.180, 0.62), (0.925, 0.949, 0.973, 0.62))
    static let line = pair((0.043, 0.102, 0.180, 0.10), (1, 1, 1, 0.10))
    static let accent = pair((0.020, 0.400, 0.510, 1), (0.420, 0.800, 0.890, 1))
    static let onAccent = pair((1, 1, 1, 1), (0.020, 0.090, 0.140, 1))
    static let warn = pair((0.690, 0.290, 0.060, 1), (1, 0.690, 0.440, 1))
}

extension Color {
    static let page = Color(uiColor: Ink.page), card = Color(uiColor: Ink.card), ink = Color(uiColor: Ink.text), quiet = Color(uiColor: Ink.quiet)
    static let hairline = Color(uiColor: Ink.line), accentInk = Color(uiColor: Ink.accent), onAccent = Color(uiColor: Ink.onAccent), warn = Color(uiColor: Ink.warn)
}

/// The room Harbor's own bars take inside an app's window.
@MainActor
final class Chrome: ObservableObject {
    @Published var top: CGFloat = 59
    @Published var bottom: CGFloat = 66
}
