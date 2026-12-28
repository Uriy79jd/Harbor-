import UIKit

/// Something on the home screen that gives under a finger. Its glass is drawn by the layer of light; this holds what is written on it.
class HomeItem: UIControl {
    var place = CGRect.zero             // its glass, at rest
    var radius: CGFloat = 20
    var press = Spring(0, response: 0.26, damping: 0.62)
    var action: (() -> Void)?
    var tint: SIMD4<Float> { .zero }
    var frost: CGFloat { 1 }
    /// How far the view reaches below its glass (an icon's name).
    var skirt: CGFloat { 0 }
    var onPress: (() -> Void)?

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
    @objc private func up() { press.aim(0, response: 0.38, damping: 0.55); onPress?() }
    @objc private func fire() { action?() }
    override func accessibilityActivate() -> Bool { action?(); return true }

    func recolor(_ ink: UIColor) { }
}

final class AppIcon: HomeItem {
    let id: AppID
    private let glyph: GlyphView
    private let name = UILabel()
    override var tint: SIMD4<Float> { id.tint }
    override var frost: CGFloat { 0.3 }
    override var skirt: CGFloat { 24 }

    init(_ id: AppID) {
        self.id = id
        glyph = GlyphView(id.glyph)
        super.init(frame: .zero)
        name.text = id.title
        name.font = .systemFont(ofSize: 12, weight: .medium)
        name.textAlignment = .center
        addSubview(glyph)
        addSubview(name)
        accessibilityLabel = id.title
        accessibilityIdentifier = "icon-" + id.rawValue
    }

    required init?(coder: NSCoder) { fatalError("not used") }

    override func layoutSubviews() {
        super.layoutSubviews()
        let side = bounds.width
        glyph.frame = CGRect(x: (side - 32) / 2, y: (side - 32) / 2, width: 32, height: 32)
        name.frame = CGRect(x: -14, y: side + 7, width: side + 28, height: 16)
    }

    override func recolor(_ ink: UIColor) { name.textColor = ink }
    /// While its window is out, only the name stays.
    var isEmpty = false { didSet { glyph.isHidden = isEmpty } }
}

/// How OpenHarmony is doing. Opens the system log.
final class SystemWidget: HomeItem {
    private let title = UILabel(), number = UILabel(), detail = UILabel()

    override init(frame: CGRect) {
        super.init(frame: frame)
        radius = 30
        title.font = .systemFont(ofSize: 14, weight: .semibold)
        title.text = "OpenHarmony"
        number.font = .wide(40, .light)
        detail.font = .systemFont(ofSize: 13, weight: .medium)
        detail.numberOfLines = 2
        for l in [title, number, detail] { l.adjustsFontSizeToFitWidth = true; l.minimumScaleFactor = 0.7; addSubview(l) }
    }

    required init?(coder: NSCoder) { fatalError("not used") }

    func show(number n: String, detail d: String) {
        guard number.text != n || detail.text != d else { return }
        number.text = n
        detail.text = d
        accessibilityLabel = "OpenHarmony: \(n) \(d)"
        setNeedsLayout()
    }

    override func layoutSubviews() {
        super.layoutSubviews()
        let w = bounds.width - 36
        title.frame = CGRect(x: 18, y: 16, width: w, height: 18)
        let h = detail.sizeThatFits(CGSize(width: w, height: 60)).height
        detail.frame = CGRect(x: 18, y: bounds.height - 16 - h, width: w, height: h)
        number.frame = CGRect(x: 18, y: detail.frame.minY - 48, width: w, height: 48)
    }

    override func recolor(_ ink: UIColor) {
        title.textColor = ink
        number.textColor = ink
        detail.textColor = ink.withAlphaComponent(0.78)
    }
}

/// How busy the system is: its calls to the kernel over the last seconds. Opens the list of services.
final class SwellWidget: HomeItem {
    private let title = UILabel(), detail = UILabel()
    private let swell = CAShapeLayer()
    private var samples = [Double](repeating: 0, count: 24)

    override init(frame: CGRect) {
        super.init(frame: frame)
        radius = 30
        title.font = .systemFont(ofSize: 14, weight: .semibold)
        title.text = "Activity"
        detail.font = .systemFont(ofSize: 13, weight: .medium)
        swell.fillColor = nil
        swell.lineWidth = 3
        swell.lineCap = .round
        layer.addSublayer(swell)
        for l in [title, detail] { l.adjustsFontSizeToFitWidth = true; l.minimumScaleFactor = 0.7; addSubview(l) }
        show(perSecond: 0)
    }

    required init?(coder: NSCoder) { fatalError("not used") }

    func show(perSecond n: Double) {
        samples.removeFirst()
        samples.append(n)
        detail.text = n < 1 ? "Quiet" : "\(Self.short(n)) calls a second"
        accessibilityLabel = "Activity: " + (detail.text ?? "")
        draw()
    }

    private static func short(_ n: Double) -> String { n >= 10_000 ? "\(Int(n / 1000))K" : n >= 1000 ? String(format: "%.1fK", n / 1000) : "\(Int(n))" }

    private func draw() {
        let w = bounds.width - 36, count = 12, step = w / CGFloat(count - 1), low = bounds.height - 48, high = CGFloat(48)
        guard w > 0 else { return }
        let top = max(log10(10_000), log10(1 + (samples.max() ?? 0)))
        let p = UIBezierPath()
        for i in 0..<count {                // bars that stand on the detail line, newest at the right
            let v = max(samples[i * 2], samples[i * 2 + 1]), h = max(1, (low - high) * CGFloat(log10(1 + v) / top))
            let x = 18 + step * CGFloat(i)
            p.move(to: CGPoint(x: x, y: low))
            p.addLine(to: CGPoint(x: x, y: low - h))
        }
        swell.lineWidth = min(6, step * 0.46)
        swell.path = p.cgPath
    }

    override func layoutSubviews() {
        super.layoutSubviews()
        let w = bounds.width - 36
        title.frame = CGRect(x: 18, y: 16, width: w, height: 18)
        detail.frame = CGRect(x: 18, y: bounds.height - 34, width: w, height: 18)
        draw()
    }

    override func recolor(_ ink: UIColor) {
        title.textColor = ink
        detail.textColor = ink.withAlphaComponent(0.78)
        swell.strokeColor = ink.cgColor
    }
}

/// The home screen: the time in the sky, two tiles, and a tray of apps on the water.
@MainActor
final class HomeView: UIView {
    let system = SystemWidget(), swell = SwellWidget()
    let icons = AppID.allCases.map { AppIcon($0) }
    private let time = UILabel(), date = UILabel()
    private var timePlace = CGRect.zero, datePlace = CGRect.zero
    private(set) var tray = CGRect.zero
    var items: [HomeItem] { [system, swell] + icons }
    var onTouch: ((CGPoint) -> Void)?

    override init(frame: CGRect) {
        super.init(frame: frame)
        time.font = .wide(76, .light)
        date.font = .systemFont(ofSize: 17, weight: .medium)
        for l in [time, date] { l.adjustsFontSizeToFitWidth = true; l.minimumScaleFactor = 0.6; addSubview(l) }
        items.forEach(addSubview)
        tellTime()
    }

    required init?(coder: NSCoder) { fatalError("not used") }

    override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent?) {
        if let t = touches.first { onTouch?(t.location(in: self)) }
    }

    func tellTime() {
        let now = Date()
        let clock = now.formatted(date: .omitted, time: .shortened).components(separatedBy: CharacterSet(charactersIn: " \u{202F}\u{00A0}"))
        time.text = clock.first { $0.contains(where: \.isNumber) } ?? ""
        date.text = now.formatted(.dateTime.weekday(.wide).day().month(.wide))
        time.accessibilityLabel = now.formatted(date: .omitted, time: .shortened)
    }

    func arrange(in size: CGSize, safe: UIEdgeInsets, navTop: CGFloat) {
        let column = min(size.width - 48, 420), left = (size.width - column) / 2
        let top = safe.top + (size.height > 700 ? 22 : 4)
        timePlace = CGRect(x: left - 3, y: top, width: column, height: 84)
        datePlace = CGRect(x: left + 2, y: timePlace.maxY + 2, width: column, height: 24)
        let gap: CGFloat = 15, tile = min((column - gap) / 2, size.height * 0.21)
        let y = datePlace.maxY + (size.height > 700 ? 24 : 12)
        system.place = CGRect(x: left, y: y, width: (column - gap) / 2, height: tile)
        swell.place = CGRect(x: left + (column + gap) / 2, y: y, width: (column - gap) / 2, height: tile)
        let icon: CGFloat = 60, inside: CGFloat = 20
        tray = CGRect(x: left, y: navTop - 10 - 116, width: column, height: 116)
        let step = (column - inside * 2 - icon) / CGFloat(icons.count - 1)
        for (i, view) in icons.enumerated() {
            view.place = CGRect(x: left + inside + step * CGFloat(i), y: tray.minY + 16, width: icon, height: icon)
        }
    }

    /// away: 0 at home, 1 with an app in front. focus: where that app grew from; everything else makes room around it.
    func show(away: CGFloat, focus: CGPoint, opacity: CGFloat) -> (CGRect) -> CGRect {
        let c = CGPoint(x: bounds.midX, y: bounds.height * 0.615)
        let seen = (1 - smooth(away, 0, 0.62)) * opacity
        let move: (CGRect) -> CGRect = { r in
            let s = 1 - 0.13 * away, dx = (r.midX - focus.x) * 0.10 * away, dy = (r.midY - focus.y) * 0.10 * away
            let m = CGPoint(x: c.x + (r.midX - c.x) * s + dx, y: c.y + (r.midY - c.y) * s + dy)
            return CGRect(x: m.x - r.width * s / 2, y: m.y - r.height * s / 2, width: r.width * s, height: r.height * s)
        }
        func put(_ v: UIView, _ rest: CGRect, _ glass: CGRect, _ scale: CGFloat) {
            let now = move(glass)
            v.transform = .identity
            v.bounds = CGRect(origin: .zero, size: rest.size)
            // Its glass and the view share the top left corner; scale both around the middle of the glass.
            let s = now.width / glass.width * scale
            v.center = CGPoint(x: now.midX + (rest.midX - glass.midX) * s, y: now.midY + (rest.midY - glass.midY) * s)
            v.transform = CGAffineTransform(scaleX: s, y: s)
            v.alpha = seen
        }
        put(time, timePlace, timePlace, 1)
        put(date, datePlace, datePlace, 1)
        for i in items {
            var rest = i.place
            rest.size.height += i.skirt
            put(i, rest, i.place, 1 - 0.07 * i.press.value)
        }
        isUserInteractionEnabled = away < 0.5
        return move
    }

    func recolor(_ ink: UIColor) {
        time.textColor = .white
        date.textColor = .white
        items.forEach { $0.recolor(ink) }
    }

    func opacity(_ away: CGFloat) -> CGFloat { 1 - smooth(away, 0, 0.62) }
}
