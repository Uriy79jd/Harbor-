import QuartzCore
import UIKit

/// A value on a spring. It can be given a new target at any moment and carries on with the speed it has, so every movement can be interrupted.
struct Spring {
    var value: CGFloat
    var target: CGFloat
    var velocity: CGFloat = 0
    var response: CGFloat           // seconds, about how long it takes
    var damping: CGFloat            // 1: no bounce
    var precision: CGFloat

    init(_ value: CGFloat, response: CGFloat = 0.4, damping: CGFloat = 0.9, precision: CGFloat = 0.002) {
        self.value = value
        target = value
        self.response = response
        self.damping = damping
        self.precision = precision
    }

    var isMoving: Bool { value != target || velocity != 0 }

    mutating func snap(_ to: CGFloat) { value = to; target = to; velocity = 0 }

    mutating func aim(_ to: CGFloat, response: CGFloat? = nil, damping: CGFloat? = nil) {
        target = to
        if let response { self.response = response }
        if let damping { self.damping = damping }
    }

    mutating func step(_ dt: CGFloat) {
        guard isMoving, dt > 0 else { return }
        let w = 2 * CGFloat.pi / max(response, 0.02), x = value - target, v = velocity
        let next: CGFloat, speed: CGFloat
        if damping < 0.999 {
            let d = w * sqrt(1 - damping * damping), e = exp(-damping * w * dt), c = cos(d * dt), s = sin(d * dt)
            next = e * (x * c + (v + damping * w * x) / d * s)
            speed = e * (v * c - (damping * w * v + w * w * x) / d * s)
        } else {
            let e = exp(-w * dt)
            next = e * (x + (v + w * x) * dt)
            speed = e * (v - w * (v + w * x) * dt)
        }
        if abs(next) < precision, abs(speed) < precision * 12 { snap(target) } else { value = target + next; velocity = speed }
    }
}

/// A rectangle whose sides move on springs of their own, which is what makes a window stretch a little as it goes.
struct SpringRect {
    var x, y, width, height: Spring

    init(_ r: CGRect) {
        x = Spring(r.midX, precision: 0.05)
        y = Spring(r.midY, precision: 0.05)
        width = Spring(r.width, precision: 0.05)
        height = Spring(r.height, precision: 0.05)
    }

    var rect: CGRect {
        let w = max(1, width.value), h = max(1, height.value)
        return CGRect(x: x.value - w / 2, y: y.value - h / 2, width: w, height: h)
    }
    var isMoving: Bool { x.isMoving || y.isMoving || width.isMoving || height.isMoving }

    mutating func snap(_ r: CGRect) { x.snap(r.midX); y.snap(r.midY); width.snap(r.width); height.snap(r.height) }

    mutating func aim(_ r: CGRect, _ pace: Pace) {
        x.aim(r.midX, response: pace.x.0, damping: pace.x.1)
        y.aim(r.midY, response: pace.y.0, damping: pace.y.1)
        width.aim(r.width, response: pace.width.0, damping: pace.width.1)
        height.aim(r.height, response: pace.height.0, damping: pace.height.1)
    }

    mutating func step(_ dt: CGFloat) { x.step(dt); y.step(dt); width.step(dt); height.step(dt) }
}

/// How the four sides of a window move: (response, damping) of each.
struct Pace {
    var x, y, width, height: (CGFloat, CGFloat)

    /// An app grows out of its icon: it widens first, then drops to full height.
    static let open = Pace(x: (0.40, 0.90), y: (0.44, 0.88), width: (0.38, 0.90), height: (0.46, 0.86))
    /// And falls back into it, sinking a little below its place before it settles.
    static let close = Pace(x: (0.40, 0.86), y: (0.46, 0.74), width: (0.38, 0.94), height: (0.36, 0.94))
    static let cards = Pace(x: (0.42, 0.92), y: (0.42, 0.90), width: (0.42, 0.92), height: (0.42, 0.92))

    func at(_ speed: CGFloat) -> Pace {
        func f(_ p: (CGFloat, CGFloat)) -> (CGFloat, CGFloat) { (p.0 * speed, p.1) }
        return Pace(x: f(x), y: f(y), width: f(width), height: f(height))
    }
}

/// 0 below a, 1 above b, smooth between.
func smooth(_ x: CGFloat, _ a: CGFloat, _ b: CGFloat) -> CGFloat {
    let t = max(0, min(1, (x - a) / (b - a)))
    return t * t * (3 - 2 * t)
}

func lerp(_ a: CGFloat, _ b: CGFloat, _ t: CGFloat) -> CGFloat { a + (b - a) * t }

/// How far something gives when it is pulled past its end.
func rubber(_ x: CGFloat, _ limit: CGFloat) -> CGFloat { x <= 0 ? 0 : limit * (1 - 1 / (x * 0.55 / limit + 1)) }

extension CGRect {
    var middle: CGPoint { CGPoint(x: midX, y: midY) }
    func scaled(_ s: CGFloat) -> CGRect { insetBy(dx: width * (1 - s) / 2, dy: height * (1 - s) / 2) }
}

/// Calls back before every frame, without keeping its owner alive.
@MainActor
final class Ticker: NSObject {
    private var link: CADisplayLink?
    private var last: CFTimeInterval = 0
    var onTick: ((CGFloat) -> Void)?

    override init() {
        super.init()
        let link = CADisplayLink(target: self, selector: #selector(tick))
        link.add(to: .main, forMode: .common)
        self.link = link
    }

    /// Fast while something moves, slow for the sea alone, not at all when nothing shows.
    enum Speed { case fast, calm, stopped }
    var speed = Speed.fast {
        didSet {
            guard speed != oldValue, let link else { return }
            link.isPaused = speed == .stopped
            if speed == .stopped { last = 0 }
            link.preferredFrameRateRange = speed == .calm ? CAFrameRateRange(minimum: 24, maximum: 30, preferred: 30)
                : CAFrameRateRange(minimum: 60, maximum: 120, preferred: 120)
        }
    }

    func stop() { link?.invalidate(); link = nil }
    func restart() { last = 0 }

    @objc private func tick(_ link: CADisplayLink) {
        let now = link.targetTimestamp
        let dt = last == 0 ? 1.0 / 60 : min(now - last, 1.0 / 20)
        last = now
        onTick?(CGFloat(dt))
    }
}
