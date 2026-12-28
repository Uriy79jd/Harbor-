import UIKit

/// The iPhone's side of Harbor: one view for OpenHarmony's screen. Everything seen on it is drawn by a program inside OpenHarmony (home/).
@main
final class App: UIResponder, UIApplicationDelegate {
    func application(_ application: UIApplication, configurationForConnecting session: UISceneSession, options: UIScene.ConnectionOptions) -> UISceneConfiguration {
        let c = UISceneConfiguration(name: nil, sessionRole: session.role)
        c.delegateClass = Scene.self
        return c
    }
}

final class Scene: UIResponder, UIWindowSceneDelegate {
    var window: UIWindow?

    func scene(_ scene: UIScene, willConnectTo session: UISceneSession, options: UIScene.ConnectionOptions) {
        guard let scene = scene as? UIWindowScene else { return }
        let w = UIWindow(windowScene: scene)
        w.rootViewController = ScreenController()
        w.makeKeyAndVisible()
        window = w
    }

    // iOS ends an app that draws while it cannot be seen.
    func sceneDidEnterBackground(_ scene: UIScene) { hb_gpu_pause(true) }
    func sceneWillEnterForeground(_ scene: UIScene) { hb_gpu_pause(false) }
}

/// The glass that OpenHarmony draws on and that fingers touch.
final class ScreenView: UIView {
    override class var layerClass: AnyClass { CAEAGLLayer.self }
    private var fingers: [ObjectIdentifier: Int32] = [:]

    override init(frame: CGRect) {
        super.init(frame: frame)
        isMultipleTouchEnabled = true
        layer.isOpaque = true
        backgroundColor = .black
        isAccessibilityElement = true
        accessibilityLabel = "Harbor OS"
        accessibilityTraits = .allowsDirectInteraction
    }

    required init?(coder: NSCoder) { fatalError("not used") }

    private func tell(_ touches: Set<UITouch>, _ phase: Int32) {
        for t in touches {
            let id = ObjectIdentifier(t)
            if phase == 0 { fingers[id] = (0..<10).first { !fingers.values.contains($0) } }
            guard let finger = fingers[id] else { continue }
            let p = t.preciseLocation(in: self), s = layer.contentsScale
            hb_touch(phase, finger, Int32(p.x * s), Int32(p.y * s), t.timestamp)
            if phase == 2 { fingers[id] = nil }
        }
    }

    override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent?) { tell(touches, 0) }
    override func touchesMoved(_ touches: Set<UITouch>, with event: UIEvent?) { tell(touches, 1) }
    override func touchesEnded(_ touches: Set<UITouch>, with event: UIEvent?) { tell(touches, 2) }
    override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent?) { tell(touches, 2) }
}

final class ScreenController: UIViewController {
    private let screen = ScreenView()
    private let phone = Phone()
    private var link: CADisplayLink?
    private var trouble: TroubleView?
    private var isOpen = false, isReady = false

    override func loadView() { view = screen }

    override func viewDidLoad() {
        super.viewDidLoad()
        phone.attach(to: view)
        phone.onReady = { [weak self] in self?.ready() }
        phone.onRestart = { [weak self] in self?.restart() }
        let link = CADisplayLink(target: self, selector: #selector(frame))
        link.preferredFrameRateRange = CAFrameRateRange(minimum: 60, maximum: 120, preferred: 120)
        link.add(to: .main, forMode: .common)
        self.link = link
    }

    @objc private func frame() { hb_vsync() }

    override var prefersStatusBarHidden: Bool { true }
    override var prefersHomeIndicatorAutoHidden: Bool { true }
    /// The first pull from the top belongs to Harbor OS's control center; the second is iOS's.
    override var preferredScreenEdgesDeferringSystemGestures: UIRectEdge { [.top, .left] }
    override var preferredStatusBarUpdateAnimation: UIStatusBarAnimation { .none }

    override func viewDidAppear(_ animated: Bool) {
        super.viewDidAppear(animated)
        guard !isOpen, view.bounds.width > 0, let scale = view.window?.windowScene?.screen.scale else { return }
        isOpen = true
        let layer = screen.layer as! CAEAGLLayer, size = view.bounds.size, safe = view.safeAreaInsets
        layer.contentsScale = scale
        layer.drawableProperties = [kEAGLDrawablePropertyRetainedBacking: false, kEAGLDrawablePropertyColorFormat: kEAGLColorFormatRGBA8]
        hb_set_screen(Unmanaged.passUnretained(layer).toOpaque())
        hb_set_device("screen", "\(Int(size.width * scale)) \(Int(size.height * scale)) \(scale) \(safe.top) \(safe.bottom) \(safe.bottom > 0 ? 55 : 0)")
        phone.begin()
        let words = ProcessInfo.processInfo.arguments
        if let i = words.firstIndex(of: "--demo"), i + 1 < words.count { hb_set_device("demo", words[i + 1]) }

        if words.contains("--autorun") { Checks.run() }
        if let crash = System.lastCrash {
            show("Harbor closed while Harbor OS was running", crash, start: "Start Harbor OS")
        } else { start() }
    }

    private func start() {
        trouble?.removeFromSuperview()
        trouble = nil
        isReady = false
        System.start { [weak self] problem in self?.show("Harbor OS did not start", problem, start: "Try again") }
        DispatchQueue.main.asyncAfter(deadline: .now() + 25) { [weak self] in
            guard let self, !isReady, trouble == nil else { return }
            show("Harbor OS runs, but nothing has been drawn yet", System.report(), start: nil)
        }
    }

    private func ready() {
        isReady = true
        trouble?.removeFromSuperview()
        trouble = nil
    }

    private func restart() {
        isReady = false
        System.stop { [weak self] in self?.start() }
    }

    private func show(_ title: String, _ text: String, start label: String?) {
        trouble?.removeFromSuperview()
        let t = TroubleView(title: title, text: text, button: label) { [weak self] in self?.start() }
        t.frame = view.bounds
        t.autoresizingMask = [.flexibleWidth, .flexibleHeight]
        view.addSubview(t)
        trouble = t
    }
}

/// Only for when OpenHarmony cannot draw: what went wrong, and a way to copy it.
final class TroubleView: UIView {
    init(title: String, text: String, button: String?, action: @escaping () -> Void) {
        super.init(frame: .zero)
        backgroundColor = .black
        let head = UILabel(), body = UITextView()
        head.text = title
        head.font = .preferredFont(forTextStyle: .title2)
        head.textColor = .white
        head.numberOfLines = 0
        body.text = text
        body.isEditable = false
        body.backgroundColor = UIColor(white: 1, alpha: 0.08)
        body.textColor = UIColor(white: 1, alpha: 0.85)
        body.font = .monospacedSystemFont(ofSize: 11, weight: .regular)
        body.layer.cornerRadius = 16
        body.textContainerInset = UIEdgeInsets(top: 12, left: 8, bottom: 12, right: 8)
        func make(_ name: String, _ color: UIColor, _ act: @escaping (UIButton) -> Void) -> UIButton {
            var c = UIButton.Configuration.filled()
            c.title = name
            c.baseBackgroundColor = color
            c.cornerStyle = .capsule
            c.contentInsets = NSDirectionalEdgeInsets(top: 14, leading: 20, bottom: 14, trailing: 20)
            return UIButton(configuration: c, primaryAction: UIAction { act($0.sender as! UIButton) })
        }
        let copy = make("Copy", .systemBlue) { b in
            UIPasteboard.general.string = title + "\n\n" + text
            b.configuration?.title = "Copied"
        }
        var parts: [UIView] = [head, body, copy]
        if let button { parts.append(make(button, UIColor(white: 1, alpha: 0.16)) { _ in action() }) }
        let stack = UIStackView(arrangedSubviews: parts)
        stack.axis = .vertical
        stack.spacing = 14
        stack.translatesAutoresizingMaskIntoConstraints = false
        addSubview(stack)
        NSLayoutConstraint.activate([
            stack.topAnchor.constraint(equalTo: safeAreaLayoutGuide.topAnchor, constant: 20), stack.bottomAnchor.constraint(equalTo: safeAreaLayoutGuide.bottomAnchor, constant: -12),
            stack.leadingAnchor.constraint(equalTo: leadingAnchor, constant: 20), stack.trailingAnchor.constraint(equalTo: trailingAnchor, constant: -20),
        ])
    }

    required init?(coder: NSCoder) { fatalError("not used") }
}
