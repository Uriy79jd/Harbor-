import SwiftUI
import UIKit

/// An app's window. It is a pane of glass that carries the app's screen: small, it is the icon; large, it is the app.
@MainActor
final class AppWindow {
    let id: AppID
    let host: UIViewController
    let view = UIView()                         // clips to the window's shape
    private let content = UIView()              // always as large as the screen, only scaled
    private let glyph: GlyphView
    private let name = UILabel()
    private let nameGlyph: GlyphView
    let header = UIView()                       // its name, over the card in the overview

    var frame = SpringRect(.zero)
    var corner = Spring(20, response: 0.4, damping: 1, precision: 0.05)
    var fade = Spring(1, response: 0.28, damping: 1)
    var lift = Spring(0, response: 0.34, damping: 0.86, precision: 0.05)        // while a card is thrown away
    /// It came out of its icon or is on its way back there, so the icon's place is empty.
    var ownsIcon = false
    /// It grew from a tile, so its icon stays where it is.
    var fromTile = false
    /// Hide once it has arrived.
    var leaving = false
    /// The icon or tile it grew from.
    var origin = CGRect.zero

    init(id: AppID, host: UIViewController, screen: CGRect) {
        self.id = id
        self.host = host
        glyph = GlyphView(id.glyph)
        nameGlyph = GlyphView(id.glyph, weight: 2.2)
        view.clipsToBounds = true
        view.layer.cornerCurve = .continuous
        content.layer.anchorPoint = CGPoint(x: 0.5, y: 0)
        host.view.backgroundColor = .clear
        content.addSubview(host.view)
        view.addSubview(content)
        view.addSubview(glyph)
        name.text = id.title
        name.font = .systemFont(ofSize: 15, weight: .semibold)
        name.textColor = .white
        header.addSubview(nameGlyph)
        header.addSubview(name)
        header.isUserInteractionEnabled = false
        header.alpha = 0
        view.isAccessibilityElement = false
        resize(screen)
    }

    func resize(_ screen: CGRect) {
        content.transform = .identity
        content.bounds = CGRect(origin: .zero, size: screen.size)
        host.view.frame = content.bounds
        name.sizeToFit()
        header.bounds = CGRect(x: 0, y: 0, width: name.bounds.width + 28, height: 24)
        nameGlyph.frame = CGRect(x: 0, y: 2, width: 20, height: 20)
        name.center = CGPoint(x: 28 + name.bounds.width / 2, y: 12)
    }

    var isMoving: Bool { frame.isMoving || corner.isMoving || fade.isMoving || lift.isMoving }

    func step(_ dt: CGFloat) {
        frame.step(dt)
        corner.step(dt)
        fade.step(dt)
        lift.step(dt)
    }

    /// 0 while it is an icon, 1 once it is a screen or a card.
    func openness(_ card: CGFloat) -> CGFloat {
        ownsIcon ? max(0, min(1, (frame.width.value - origin.width) / max(card - origin.width, 1))) : 1
    }

    /// Puts the views where the springs are.
    func show(at rect: CGRect, screen: CGRect, open: CGFloat, overview: CGFloat) {
        let seen = smooth(open, 0.10, 0.46)
        view.bounds = CGRect(origin: .zero, size: rect.size)
        view.center = rect.middle
        view.layer.cornerRadius = min(corner.value, min(rect.width, rect.height) / 2)
        view.alpha = fade.value
        let s = max(rect.width / screen.width, rect.height / screen.height)
        content.layer.position = CGPoint(x: rect.width / 2, y: 0)
        content.transform = CGAffineTransform(scaleX: s, y: s)
        content.alpha = seen
        let g = min(32 + (min(rect.width, rect.height) - 60) * 0.42, 120)
        glyph.bounds = CGRect(x: 0, y: 0, width: max(g, 8), height: max(g, 8))
        glyph.center = CGPoint(x: rect.width / 2, y: rect.height / 2)
        glyph.alpha = ownsIcon ? 1 - smooth(open, 0.04, 0.34) : 0
        header.center = CGPoint(x: rect.minX + 6 + header.bounds.width / 2, y: rect.minY - 22)
        header.alpha = overview * fade.value * (1 - min(1, abs(lift.value) / 160))
    }

    /// The glass it is made of.
    func pane(at rect: CGRect, open: CGFloat, page: SIMD4<Float>) -> Pane {
        let t = Float(smooth(open, 0.05, 0.55))
        let tint = id.tint + (SIMD4(page.x, page.y, page.z, 0.96) - id.tint) * t
        return Pane(rect.insetBy(dx: -1.4 * CGFloat(t), dy: -1.4 * CGFloat(t)), radius: min(corner.value + 1.4 * CGFloat(t), min(rect.width, rect.height) / 2),
                    frost: lerp(0.3, 1, open), strength: 1.1 + 0.5 * sin(.pi * open), opacity: fade.value, tint: tint, glow: 0.7 * sin(.pi * min(1, open * 1.4)))
    }
}
