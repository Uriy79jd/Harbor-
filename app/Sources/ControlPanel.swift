import UIKit

/// One piece of glass in the control panel.
class PanelTile: UIControl {
    var place = CGRect.zero
    var radius: CGFloat = 30
    var press = Spring(0, response: 0.26, damping: 0.62)
    var glow = Spring(0, response: 0.5, damping: 1)
    var isOn = false { didSet { if isOn != oldValue { changed() } } }
    var tap: (() -> Void)?
    var onPress: (() -> Void)?
    var skirt: CGFloat { 0 }
    var ink = UIColor.white, sun = UIColor.white

    override init(frame: CGRect) {
        super.init(frame: frame)
        isAccessibilityElement = true
        accessibilityTraits = .button
        addTarget(self, action: #selector(down), for: [.touchDown, .touchDragEnter])
        addTarget(self, action: #selector(up), for: [.touchUpInside, .touchUpOutside, .touchCancel, .touchDragExit])
        addTarget(self, action: #selector(fire), for: .touchUpInside)
    }

    required init?(coder: NSCoder) { fatalError("not used") }

    @objc private func down() { press.aim(1, response: 0.16, damping: 1); onPress?() }
    @objc private func up() { press.aim(0, response: 0.38, damping: 0.5); onPress?() }
    @objc private func fire() { Tap.button(); tap?() }
    override func accessibilityActivate() -> Bool { tap?(); return true }

    func changed() { recolor() }
    func recolor() { }
    var isMoving: Bool { press.isMoving || glow.isMoving }
    func step(_ dt: CGFloat) { press.step(dt); glow.step(dt) }

    /// How the glass is stretched by a finger; nothing for most.
    func stretched(_ r: CGRect) -> CGRect { r }
    func pane(_ r: CGRect, opacity: CGFloat, sun: SIMD3<Float>) -> Pane {
        Pane(r, radius: min(radius, min(r.width, r.height) / 2), opacity: opacity, glow: 0.8 * press.value)
    }
}

/// Words, with a sign over them or beside them.
final class FactTile: PanelTile {
    private let icon = UIImageView(), title = UILabel(), detail = UILabel()
    private let isTall: Bool

    init(tall: Bool) {
        isTall = tall
        super.init(frame: .zero)
        icon.preferredSymbolConfiguration = UIImage.SymbolConfiguration(pointSize: tall ? 22 : 19, weight: .medium)
        icon.contentMode = tall ? .left : .center
        title.font = tall ? .wide(21, .medium) : .systemFont(ofSize: 15, weight: .semibold)
        detail.font = .systemFont(ofSize: 13, weight: .medium)
        title.numberOfLines = tall ? 2 : 1
        detail.numberOfLines = tall ? 2 : 1
        for l in [title, detail] { l.adjustsFontSizeToFitWidth = true; l.minimumScaleFactor = 0.7; addSubview(l) }
        addSubview(icon)
    }

    required init?(coder: NSCoder) { fatalError("not used") }

    func show(_ symbol: String, _ t: String, _ d: String) {
        icon.image = UIImage(systemName: symbol)
        title.text = t
        detail.text = d
        accessibilityLabel = "\(t), \(d)"
        setNeedsLayout()
    }

    override func layoutSubviews() {
        super.layoutSubviews()
        if isTall {
            let w = bounds.width - 36
            icon.frame = CGRect(x: 18, y: 18, width: 34, height: 28)
            let d = detail.sizeThatFits(CGSize(width: w, height: 60)).height, t = title.sizeThatFits(CGSize(width: w, height: 80)).height
            detail.frame = CGRect(x: 18, y: bounds.height - 16 - d, width: w, height: d)
            title.frame = CGRect(x: 18, y: detail.frame.minY - 4 - t, width: w, height: t)
        } else {
            icon.frame = CGRect(x: 14, y: (bounds.height - 28) / 2, width: 34, height: 28)
            title.frame = CGRect(x: 56, y: bounds.height / 2 - 20, width: bounds.width - 70, height: 20)
            detail.frame = CGRect(x: 56, y: bounds.height / 2 + 1, width: bounds.width - 70, height: 18)
        }
    }

    override func recolor() {
        icon.tintColor = ink
        title.textColor = ink
        detail.textColor = ink.withAlphaComponent(0.78)
    }
}

/// A round switch with its name under it. Switched on, it fills with sunlight.
final class RoundTile: PanelTile {
    private let icon = UIImageView(), name = UILabel()
    override var skirt: CGFloat { 26 }

    init(_ symbol: String, _ title: String) {
        super.init(frame: .zero)
        icon.image = UIImage(systemName: symbol)
        icon.preferredSymbolConfiguration = UIImage.SymbolConfiguration(pointSize: 23, weight: .medium)
        icon.contentMode = .center
        name.text = title
        name.font = .systemFont(ofSize: 12, weight: .medium)
        name.textAlignment = .center
        name.adjustsFontSizeToFitWidth = true
        name.minimumScaleFactor = 0.75
        addSubview(icon)
        addSubview(name)
        accessibilityLabel = title
        accessibilityTraits = [.button]
    }

    required init?(coder: NSCoder) { fatalError("not used") }

    override func layoutSubviews() {
        super.layoutSubviews()
        let side = bounds.width
        icon.frame = CGRect(x: 0, y: 0, width: side, height: side)
        name.frame = CGRect(x: -6, y: side + 7, width: side + 12, height: 16)
    }

    override func changed() {
        glow.aim(isOn ? 1 : 0)
        accessibilityValue = isOn ? "On" : "Off"
        recolor()
        onPress?()
    }

    override func recolor() {
        icon.tintColor = isOn ? UIColor(red: 0.04, green: 0.12, blue: 0.22, alpha: 1) : ink
        name.textColor = ink
        icon.alpha = isEnabled ? 1 : 0.4
    }

    override func pane(_ r: CGRect, opacity: CGFloat, sun: SIMD3<Float>) -> Pane {
        // On sunlight a white sun shows best a little warmer than it is.
        Pane(r, radius: r.width / 2, opacity: opacity, tint: SIMD4(sun, 0.92 * Float(glow.value)), glow: 0.8 * press.value + 0.25 * glow.value)
    }
}

/// A level that is pulled up and down. Pulled past its end, the glass gives.
final class LevelTile: PanelTile {
    private let icon = UIImageView(), clip = UIView(), fill = UIView()
    var level = Spring(0.5, response: 0.22, damping: 1)
    private var give = Spring(0, response: 0.4, damping: 0.55, precision: 0.05)
    private var start: CGFloat = 0
    private(set) var isHeld = false
    var onLevel: ((CGFloat) -> Void)?

    init(_ symbol: String, _ title: String) {
        super.init(frame: .zero)
        clip.isUserInteractionEnabled = false
        clip.clipsToBounds = true
        clip.layer.cornerCurve = .continuous
        clip.layer.cornerRadius = radius
        clip.addSubview(fill)
        addSubview(clip)
        icon.image = UIImage(systemName: symbol)
        icon.preferredSymbolConfiguration = UIImage.SymbolConfiguration(pointSize: 21, weight: .medium)
        icon.contentMode = .center
        addSubview(icon)
        accessibilityLabel = title
        accessibilityTraits = .adjustable
        let pan = UIPanGestureRecognizer(target: self, action: #selector(pull))
        pan.name = "level"
        addGestureRecognizer(pan)
    }

    required init?(coder: NSCoder) { fatalError("not used") }

    func show(_ v: CGFloat) {
        guard !isHeld, abs(level.target - v) > 0.004 else { return }
        level.aim(v)
        accessibilityValue = "\(Int(v * 100))%"
        onPress?()
    }

    override func accessibilityIncrement() { move(level.target + 0.1) }
    override func accessibilityDecrement() { move(level.target - 0.1) }
    private func move(_ v: CGFloat) { level.aim(max(0, min(1, v))); onLevel?(level.target); accessibilityValue = "\(Int(level.target * 100))%"; onPress?() }

    @objc private func pull(_ g: UIPanGestureRecognizer) {
        switch g.state {
        case .began:
            isHeld = true
            start = level.target
        case .changed:
            let raw = start - g.translation(in: superview).y / max(place.height, 1)
            level.snap(max(0, min(1, raw)))
            give.snap(raw > 1 ? rubber((raw - 1) * place.height, 26) : raw < 0 ? -rubber(-raw * place.height, 26) : 0)
            onLevel?(level.value)
        default:
            isHeld = false
            give.aim(0)
            accessibilityValue = "\(Int(level.target * 100))%"
        }
        onPress?()
    }

    override var isMoving: Bool { super.isMoving || level.isMoving || give.isMoving }
    override func step(_ dt: CGFloat) { super.step(dt); level.step(dt); give.step(dt) }

    override func stretched(_ r: CGRect) -> CGRect {
        let g = give.value, thin = min(abs(g) * 0.22, 6)
        return CGRect(x: r.minX + thin / 2, y: g > 0 ? r.minY - g : r.minY, width: r.width - thin, height: r.height + abs(g))
    }

    override func layoutSubviews() {
        super.layoutSubviews()
        update()
    }

    func update() {
        clip.frame = bounds
        let h = bounds.height * level.value
        fill.frame = CGRect(x: 0, y: bounds.height - h, width: bounds.width, height: h)
        icon.frame = CGRect(x: 0, y: bounds.height - 52, width: bounds.width, height: 36)
        icon.tintColor = level.value > 0.2 ? UIColor(red: 0.04, green: 0.12, blue: 0.22, alpha: 1) : ink
    }

    override func recolor() {
        fill.backgroundColor = sun.withAlphaComponent(0.88)
        update()
    }
}

/// The four times of day, and the clock. Each is a drop of its own sky.
final class LightTile: PanelTile {
    private var drops: [(LightChoice, UIControl, CAGradientLayer, UILabel)] = []
    private let ring = CAShapeLayer()
    var choose: ((LightChoice) -> Void)?
    var choice = LightChoice.auto { didSet { if choice != oldValue { setNeedsLayout() } } }

    override init(frame: CGRect) {
        super.init(frame: frame)
        isAccessibilityElement = false
        for c in LightChoice.allCases {
            let button = UIControl(), sky = CAGradientLayer(), name = UILabel()
            sky.cornerRadius = 19
            button.layer.addSublayer(sky)
            name.text = c.short
            name.font = .systemFont(ofSize: 12, weight: .medium)
            name.textAlignment = .center
            button.addSubview(name)
            if c == .auto {
                let clock = UIImageView(image: UIImage(systemName: "clock", withConfiguration: UIImage.SymbolConfiguration(pointSize: 17, weight: .semibold)))
                clock.tintColor = .white
                clock.contentMode = .center
                clock.tag = 1
                button.addSubview(clock)
            }
            button.isAccessibilityElement = true
            button.accessibilityLabel = c.title
            button.accessibilityTraits = .button
            button.addAction(UIAction { [weak self] _ in Tap.button(); self?.choose?(c) }, for: .touchUpInside)
            addSubview(button)
            drops.append((c, button, sky, name))
        }
        ring.fillColor = nil
        ring.lineWidth = 2
        layer.addSublayer(ring)
    }

    required init?(coder: NSCoder) { fatalError("not used") }

    override func layoutSubviews() {
        super.layoutSubviews()
        CATransaction.begin()
        CATransaction.setDisableActions(true)
        let w = (bounds.width - 20) / CGFloat(drops.count)
        for (i, (c, button, sky, name)) in drops.enumerated() {
            button.frame = CGRect(x: 10 + w * CGFloat(i), y: 0, width: w, height: bounds.height)
            sky.frame = CGRect(x: (w - 38) / 2, y: 14, width: 38, height: 38)
            func color(_ v: SIMD3<Float>) -> CGColor { UIColor(red: CGFloat(v.x), green: CGFloat(v.y), blue: CGFloat(v.z), alpha: 1).cgColor }
            let p = c.palette
            sky.colors = [color(p.top), color(p.mid), color(p.low), color(p.deep)]
            sky.locations = [0, 0.4, 0.66, 0.72]
            name.frame = CGRect(x: 0, y: 59, width: w, height: 16)
            button.viewWithTag(1)?.frame = sky.frame
            if c == choice { ring.path = UIBezierPath(ovalIn: sky.frame.insetBy(dx: -4, dy: -4).offsetBy(dx: button.frame.minX, dy: 0)).cgPath }
            button.accessibilityTraits = c == choice ? [.button, .selected] : .button
        }
        CATransaction.commit()
    }

    override func recolor() {
        drops.forEach { $0.3.textColor = ink }
        ring.strokeColor = ink.cgColor
    }
}

/// The control panel: comes down from the top right corner, or in from the right side.
@MainActor
final class ControlPanel: UIView {
    enum Side { case top, right }
    var side = Side.top
    var open = Spring(0, response: 0.42, damping: 0.86)

    let system = FactTile(tall: true)
    let brightness = LevelTile("sun.max.fill", "Brightness"), volume = LevelTile("speaker.wave.2.fill", "Volume")
    let network = FactTile(tall: false), battery = FactTile(tall: false)
    let torch = RoundTile("flashlight.on.fill", "Flashlight"), dark = RoundTile("moon.fill", "Dark mode")
    let awake = RoundTile("cup.and.saucer.fill", "Stay awake"), effects = RoundTile("drop.fill", "Light effects")
    let light = LightTile()
    private let title = UILabel(), wheel = UIButton(type: .custom), wheelGlyph = GlyphView(.wheel)
    private var titlePlace = CGRect.zero, wheelPlace = CGRect.zero
    var openSettings: (() -> Void)?, onEmptyTap: (() -> Void)?
    var tiles: [PanelTile] { [system, brightness, volume, network, battery, torch, dark, awake, effects, light] }

    override init(frame: CGRect) {
        super.init(frame: frame)
        title.font = .wide(24, .medium)
        title.textColor = .white
        title.text = "Controls"
        title.accessibilityTraits = .header
        addSubview(title)
        wheel.addSubview(wheelGlyph)
        wheel.accessibilityLabel = "Settings"
        wheel.addAction(UIAction { [weak self] _ in Tap.button(); self?.openSettings?() }, for: .touchUpInside)
        addSubview(wheel)
        tiles.forEach(addSubview)
        isHidden = true
        accessibilityViewIsModal = true
    }

    required init?(coder: NSCoder) { fatalError("not used") }

    override func touchesEnded(_ touches: Set<UITouch>, with event: UIEvent?) { onEmptyTap?() }

    func arrange(in size: CGSize, safe: UIEdgeInsets) {
        let column = min(size.width - 48, 400), left = size.width > 600 ? size.width - column - 24 : (size.width - column) / 2
        let gap: CGFloat = 14, one = (column - gap * 3) / 4, two = one * 2 + gap, tight = size.height < 700
        var y = safe.top + (tight ? 0 : 8)
        titlePlace = CGRect(x: left + 2, y: y, width: column - 60, height: 40)
        wheelPlace = CGRect(x: left + column - 44, y: y - 2, width: 44, height: 44)
        y += tight ? 44 : 54
        system.place = CGRect(x: left, y: y, width: two, height: two)
        brightness.place = CGRect(x: left + two + gap, y: y, width: one, height: two)
        volume.place = CGRect(x: left + two + gap * 2 + one, y: y, width: one, height: two)
        y += two + gap
        network.place = CGRect(x: left, y: y, width: two, height: one)
        battery.place = CGRect(x: left + two + gap, y: y, width: two, height: one)
        y += one + gap
        for (i, t) in [torch, dark, awake, effects].enumerated() { t.place = CGRect(x: left + (one + gap) * CGFloat(i), y: y, width: one, height: one) }
        y += one + 26 + gap
        light.place = CGRect(x: left, y: y, width: column, height: 88)
    }

    var isMoving: Bool { open.isMoving || tiles.contains { $0.isMoving } }

    func step(_ dt: CGFloat) {
        open.step(dt)
        tiles.forEach { $0.step(dt) }
    }

    /// Where a piece is while the panel is on its way. Pieces close to the corner it comes from lead; the rest follow.
    private func travel(_ r: CGRect) -> (rect: CGRect, seen: CGFloat) {
        let p = open.value
        if UIAccessibility.isReduceMotionEnabled { return (r, smooth(p, 0, 1)) }
        let distance = side == .top ? r.midY / max(bounds.height, 1) : (bounds.width - r.midX) / max(bounds.width, 1) * 0.5 + r.midY / max(bounds.height, 1) * 0.25
        let late = min(0.6, distance * 1.1)
        let q = max(0, p - late * (1 - p)), off = max(0, 1 - q), past = max(0, p - 1)
        let s = 1 - 0.12 * off
        var m = r.middle
        // Pulled further than it goes, the rows move apart.
        if side == .top { m.y += past * (r.midY - 60) * 0.9 - off * 44 } else { m.x += off * 60 - past * 90 }
        return (CGRect(x: m.x - r.width * s / 2, y: m.y - r.height * s / 2, width: r.width * s, height: r.height * s), smooth(q, 0.10, 0.70))
    }

    /// Puts the pieces in place and returns their glass.
    func show(_ palette: Palette) -> [Pane] {
        func put(_ v: UIView, _ rest: CGRect, _ glass: CGRect, _ scale: CGFloat) -> CGRect {
            let (now, seen) = travel(glass)
            let s = now.width / max(glass.width, 1) * scale
            v.transform = .identity
            v.bounds = CGRect(origin: .zero, size: rest.size)
            v.center = CGPoint(x: now.midX + (rest.midX - glass.midX) * s, y: now.midY + (rest.midY - glass.midY) * s)
            v.transform = CGAffineTransform(scaleX: s, y: s)
            v.alpha = seen
            return now.scaled(scale)
        }
        _ = put(title, titlePlace, titlePlace, 1)
        _ = put(wheel, wheelPlace, wheelPlace, 1)
        wheelGlyph.frame = CGRect(x: 9, y: 9, width: 26, height: 26)
        return tiles.map { t in
            let glass = t.stretched(t.place)
            var rest = glass
            rest.size.height += t.skirt
            let now = put(t, rest, glass, 1 - 0.05 * t.press.value)
            if let l = t as? LevelTile { l.update() }
            return t.pane(now, opacity: t.alpha, sun: palette.sun)
        }
    }

    func recolor(_ palette: Palette) {
        for t in tiles {
            t.ink = palette.ink
            t.sun = palette.sunColor
            t.recolor()
        }
    }
}
