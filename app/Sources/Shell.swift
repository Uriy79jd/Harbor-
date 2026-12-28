import Combine
import CoreMotion
import SwiftUI
import UIKit

/// Everything on the screen: the light at the back, the home screen, the apps' windows, the control panel, and the bars over all of it.
/// One clock moves it: each frame, the springs take a step, the views go where the springs are, and the glass is drawn to match.
@MainActor
final class Shell: UIViewController {
    enum Mode: Equatable { case home, app(AppID), overview }

    let boot = Boot(), terminal = Terminal(), runner = Runner(), router = SettingsRouter(), chrome = Chrome()
    private let prefs = Prefs.shared, device = Device.shared

    private let sea = GlassView(opaque: true)
    private let home = HomeView()
    private let drops = GlassView(opaque: false)        // windows as glass, over the home screen
    private let stage = UIView()                        // what is in the windows
    private let empty = UILabel(), clear = UIButton(type: .system)
    private let panelGlass = GlassView(opaque: false)
    private let panel = ControlPanel()
    private let status = StatusBar()
    private let nav = NavBar()

    private var mode = Mode.home
    private var windows: [AppWindow] = []               // the one used last comes first
    private var away = Spring(0, response: 0.44, damping: 0.9)              // 0 at home, 1 with something in front of it
    private var overview = Spring(0, response: 0.42, damping: 0.92)
    private var scroll = Spring(0, response: 0.38, damping: 0.88)           // which card is in the middle
    private var rise = Spring(0, response: 1.7, damping: 1)                 // the sun comes up as Harbor opens
    private var focus = CGPoint.zero
    private var held: AppWindow?                        // the card under the finger
    private var holding = false

    private let ticker = Ticker()
    private let motion = CMMotionManager()
    private var tilt = Spring(0, response: 0.5, damping: 1)
    private var time: Float = 0
    private var from = Palette.dusk, to = Palette.dusk
    private var turn = Spring(1, response: 1.4, damping: 1)
    private var ripples = [SIMD4<Float>](repeating: .zero, count: 4)
    private var nextRipple = 0
    private var rippleEnd: Float = 0
    private var size = CGSize.zero
    private var listening: Set<AnyCancellable> = []
    private var seconds: Timer?
    private var calls: UInt64 = 0
    private var painted: Palette?
    private var statusInk: CGFloat = -1

    private var pace: CGFloat { prefs.speed.factor }
    private var calmMotion: Bool { UIAccessibility.isReduceMotionEnabled }

    // MARK: The view

    override func viewDidLoad() {
        super.viewDidLoad()
        view.backgroundColor = UIColor(red: 0.04, green: 0.08, blue: 0.16, alpha: 1)
        empty.text = "No open apps"
        empty.font = .systemFont(ofSize: 17, weight: .medium)
        empty.textColor = .white
        empty.textAlignment = .center
        clear.setTitle("Close all", for: .normal)
        clear.titleLabel?.font = .systemFont(ofSize: 15, weight: .semibold)
        clear.tintColor = .white
        clear.addAction(UIAction { [weak self] _ in Tap.button(); self?.closeAll() }, for: .touchUpInside)
        for v in [sea, home, drops, stage, empty, clear, panelGlass, panel, status, nav] { view.addSubview(v) }
        view.addSubview(device.volumeControl)
        device.volumeControl.alpha = 0.01
        drops.isHidden = true
        panelGlass.isHidden = true
        stage.isUserInteractionEnabled = false

        for icon in home.icons { icon.action = { [weak self] in self?.open(icon.id) } }
        home.system.action = { [weak self] in
            guard let self else { return }
            open(.log, from: home.system.place)
        }
        home.swell.action = { [weak self] in
            guard let self else { return }
            router.show(.system)
            open(.settings, from: home.swell.place)
        }
        home.items.forEach { $0.onPress = { [weak self] in self?.wake() } }
        home.onTouch = { [weak self] in self?.ripple(at: $0, 0.8) }

        nav.back = { [weak self] in self?.back() }
        nav.home = { [weak self] in self?.goHome() }
        nav.recents = { [weak self] in self?.toggleOverview() }

        setUpPanel()
        let pull = UIPanGestureRecognizer(target: self, action: #selector(pullPanel))
        pull.name = "panel"
        pull.delegate = self
        view.addGestureRecognizer(pull)
        let cards = UIPanGestureRecognizer(target: self, action: #selector(moveCards))
        cards.name = "cards"
        cards.delegate = self
        view.addGestureRecognizer(cards)
        let pick = UITapGestureRecognizer(target: self, action: #selector(pickCard))
        pick.name = "pick"
        pick.delegate = self
        view.addGestureRecognizer(pick)

        from = prefs.light.palette
        to = from
        ticker.onTick = { [weak self] in self?.tick($0) }
        follow()
        rise.aim(1)
        if calmMotion { rise.snap(1) }
        seconds = Timer.scheduledTimer(withTimeInterval: 1, repeats: true) { [weak self] _ in Task { @MainActor in self?.everySecond() } }
        everySecond()
        #if targetEnvironment(simulator)
        demo()
        #endif
        let words = ProcessInfo.processInfo.arguments
        if words.contains("--tests") { DispatchQueue.main.async { self.open(.tests) } }
        if words.contains("--autorun") { runner.runAll() }
        // Not after it took Harbor down with it: then the log comes first.
        if prefs.startSystem || words.contains("--boot"), !words.contains("--rest"), boot.problem == nil {
            DispatchQueue.main.asyncAfter(deadline: .now() + 1.2) { self.boot.start() }
        }
    }

    override var prefersStatusBarHidden: Bool { true }
    override var prefersHomeIndicatorAutoHidden: Bool { true }
    /// The first pull from the top is ours, for the control panel. The second is iOS's.
    override var preferredScreenEdgesDeferringSystemGestures: UIRectEdge { [.top, .right] }

    private func follow() {
        prefs.objectWillChange.receive(on: DispatchQueue.main).sink { [weak self] _ in self?.prefsChanged() }.store(in: &listening)
        device.objectWillChange.receive(on: DispatchQueue.main).sink { [weak self] _ in self?.showDevice() }.store(in: &listening)
        boot.objectWillChange.receive(on: DispatchQueue.main).sink { [weak self] _ in self?.showSystem() }.store(in: &listening)
        let center = NotificationCenter.default
        center.publisher(for: UIResponder.keyboardWillShowNotification).sink { [weak self] _ in self?.setKeyboard(true) }.store(in: &listening)
        center.publisher(for: UIResponder.keyboardWillHideNotification).sink { [weak self] _ in self?.setKeyboard(false) }.store(in: &listening)
        center.publisher(for: UIApplication.didBecomeActiveNotification).sink { [weak self] _ in self?.prefsChanged() }.store(in: &listening)
        center.publisher(for: UIApplication.didEnterBackgroundNotification).sink { [weak self] _ in self?.motion.stopDeviceMotionUpdates() }.store(in: &listening)
        registerForTraitChanges([UITraitUserInterfaceStyle.self]) { (shell: Shell, _: UITraitCollection) in shell.prefsChanged() }
        UIApplication.shared.isIdleTimerDisabled = prefs.keepAwake
        prefsChanged()
        showDevice()
        showSystem()
    }

    private func setKeyboard(_ up: Bool) { chrome.bottom = up ? 0 : view.bounds.height - nav.frame.minY }

    override func viewDidLayoutSubviews() {
        super.viewDidLayoutSubviews()
        guard view.bounds.size != size else { return }
        size = view.bounds.size
        let safe = view.safeAreaInsets, all = view.bounds
        for v in [sea, drops, stage, panelGlass, panel, home] { v.frame = all }
        let bar: CGFloat = 52, middle = size.height - (safe.bottom > 0 ? safe.bottom * 0.5 + 22 : 26)
        nav.frame = CGRect(x: 0, y: middle - bar / 2, width: size.width, height: size.height - middle + bar / 2)
        status.frame = CGRect(x: 0, y: 0, width: size.width, height: max(safe.top, 24))
        chrome.top = max(safe.top, 24)
        chrome.bottom = size.height - nav.frame.minY
        home.arrange(in: size, safe: UIEdgeInsets(top: max(safe.top, 24), left: 0, bottom: safe.bottom, right: 0), navTop: nav.frame.minY)
        panel.arrange(in: size, safe: UIEdgeInsets(top: max(safe.top, 24), left: 0, bottom: safe.bottom, right: 0))
        empty.frame = CGRect(x: 0, y: size.height * 0.44, width: size.width, height: 30)
        clear.frame = CGRect(x: size.width / 2 - 60, y: nav.frame.minY - 50, width: 120, height: 44)
        for w in made.values { w.resize(all) }
        aim(animated: false)
        wake()
        if !isWarm {
            isWarm = true
            DispatchQueue.main.async { self.warmUp() }
        }
    }

    override func viewSafeAreaInsetsDidChange() {
        super.viewSafeAreaInsetsDidChange()
        size = .zero
        view.setNeedsLayout()
    }

    // MARK: Opening, closing, switching

    private var screenRadius: CGFloat { view.safeAreaInsets.bottom > 0 ? 54 : 0 }
    private var card: CGSize { CGSize(width: size.width * 0.70, height: size.height * 0.70) }
    private var cardStep: CGFloat { card.width + 18 }

    private func cardRect(_ i: Int) -> CGRect {
        CGRect(x: size.width / 2 - CGFloat(i) * cardStep - card.width / 2, y: size.height * 0.485 - card.height / 2, width: card.width, height: card.height)
    }

    private func iconPlace(_ id: AppID) -> CGRect { home.icons.first { $0.id == id }?.place ?? .zero }

    private func window(_ id: AppID) -> AppWindow {
        if let w = made[id] { return w }
        ticker.restart()            // making it takes a moment, which must not count as part of the movement
        let root: AnyView
        switch id {
        case .settings: root = AnyView(SettingsApp().environmentObject(router).environmentObject(boot))
        case .terminal: root = AnyView(TerminalView().environmentObject(terminal))
        case .log: root = AnyView(LogView().environmentObject(boot))
        case .tests: root = AnyView(TestsView().environmentObject(runner))
        }
        let host = UIHostingController(rootView: AnyView(root.environmentObject(chrome).environmentObject(prefs).environmentObject(device)))
        host.safeAreaRegions = .keyboard            // the bars are ours; Chrome tells the app about them
        host.overrideUserInterfaceStyle = prefs.appearance.style
        addChild(host)
        let w = AppWindow(id: id, host: host, screen: view.bounds)
        w.view.isHidden = true
        stage.addSubview(w.view)
        host.didMove(toParent: self)
        host.view.layoutIfNeeded()
        made[id] = w
        return w
    }
    private var made: [AppID: AppWindow] = [:]
    private var isWarm = false

    /// The first time anything is drawn or laid out takes longest, so do it before it is asked for.
    private func warmUp() {
        _ = window(.settings)
        guard mode == .home, size.width > 0 else { return }
        var u = LightUniforms()
        u.screen = SIMD4(Float(size.width), Float(size.height), Float(view.window?.windowScene?.screen.scale ?? 3), time)
        u.look.w = 0
        for v in [drops, panelGlass] { v.draw(u, background: true, panes: []) }
    }

    func open(_ id: AppID, from tile: CGRect? = nil) {
        closePanel()
        settleScroll()
        let w = window(id)
        leavingCards.removeAll { $0 === w }
        windows.removeAll { $0 === w }
        windows.insert(w, at: 0)
        stage.addSubview(w.view)            // to the front
        stage.addSubview(w.header)
        if w.view.isHidden {
            w.origin = tile ?? iconPlace(id)
            w.fromTile = tile != nil
            w.frame.snap(w.origin)
            w.corner.snap(tile == nil ? 20 : 30)
            w.fade.snap(1)
            w.lift.snap(0)
            w.ownsIcon = true
            w.view.isHidden = false
            focus = w.origin.middle
            ripple(at: focus, 0.7)
        }
        w.leaving = false
        mode = .app(id)
        aim(animated: true)
        UIAccessibility.post(notification: .screenChanged, argument: w.host.view)
    }

    func goHome() {
        view.endEditing(true)
        closePanel()
        guard mode != .home else { return }
        let middle = front
        settleScroll()
        let last = mode
        mode = .home
        for w in windows where !w.view.isHidden && !(w.leaving && w.ownsIcon) {
            w.leaving = true
            if last == .app(w.id) || (last == .overview && w === middle) {
                w.origin = iconPlace(w.id)
                w.fromTile = false
                w.ownsIcon = true
                focus = w.origin.middle
            } else {
                w.ownsIcon = false
                w.fade.aim(0, response: 0.24 * pace)
            }
        }
        if last == .overview, middle == nil { focus = CGPoint(x: size.width / 2, y: size.height * 0.5) }
        aim(animated: true)
        UIAccessibility.post(notification: .screenChanged, argument: home)
    }

    func toggleOverview() {
        view.endEditing(true)
        closePanel()
        if mode == .overview {
            if let front { open(front.id) } else { goHome() }
            return
        }
        settleScroll()
        let last = mode
        mode = .overview
        for (i, w) in windows.enumerated().reversed() {
            stage.addSubview(w.view)
            stage.addSubview(w.header)
            w.leaving = false
            if last != .app(w.id) || w.view.isHidden {
                w.ownsIcon = false
                w.view.isHidden = false
                w.lift.snap(0)
                w.corner.snap(30)
                w.frame.snap(cardRect(i).scaled(0.88).offsetBy(dx: last == .home ? 0 : -60, dy: 0))
                w.fade.snap(0)
            }
            w.fade.aim(1, response: 0.3 * pace)
        }
        focus = CGPoint(x: size.width / 2, y: size.height / 2)
        aim(animated: true)
        UIAccessibility.post(notification: .screenChanged, argument: empty)
    }

    /// Outside the overview nothing scrolls: what the scrolling did to the cards becomes part of where they are.
    private func settleScroll() {
        for w in windows + leavingCards { w.frame.x.value += scroll.value * cardStep * overview.value }
        scroll.snap(0)
    }

    /// The card in the middle of the overview.
    private var front: AppWindow? {
        let i = Int(scroll.target.rounded())
        return windows.indices.contains(i) ? windows[i] : nil
    }

    private func back() {
        view.endEditing(true)
        if panel.open.target > 0.5 { closePanel(); return }
        if mode == .app(.settings), router.back() { return }
        goHome()
    }

    private func closeAll() {
        for w in windows { w.lift.aim(-size.height, response: 0.5 * pace, damping: 1) }
        leavingCards += windows
        windows = []
        router.reset()
        goHome()
    }
    private var leavingCards: [AppWindow] = []          // thrown away, still flying

    private func remove(_ w: AppWindow) {
        guard !windows.contains(where: { $0 === w }) else { return }        // opened again meanwhile
        w.view.isHidden = true
        w.header.removeFromSuperview()
        if w.id == .settings { return }                 // kept ready
        made[w.id] = nil
        w.host.willMove(toParent: nil)
        w.view.removeFromSuperview()
        w.header.removeFromSuperview()
        w.host.removeFromParent()
    }

    /// Gives every spring its target for the mode we are in.
    private func aim(animated: Bool) {
        guard size.width > 0 else { return }
        let s = pace, full = view.bounds
        func go(_ v: inout Spring, _ to: CGFloat, _ response: CGFloat, _ damping: CGFloat) {
            if animated { v.aim(to, response: response * s, damping: damping) } else { v.snap(to) }
        }
        go(&away, mode == .home ? 0 : 1, mode == .home ? 0.50 : 0.44, mode == .home ? 0.80 : 0.92)
        go(&overview, mode == .overview ? 1 : 0, 0.42, 0.92)
        for (i, w) in windows.enumerated() where !w.view.isHidden || !animated {
            var target = cardRect(i), way = Pace.cards, radius: CGFloat = 30
            switch mode {
            case .app(let id) where id == w.id:
                target = full
                way = w.ownsIcon ? .open : .cards
                radius = screenRadius
            case .app:
                if w.leaving, w.ownsIcon { continue }       // still on its way into its icon
                target = w.frame.rect.scaled(0.92).offsetBy(dx: w.frame.x.value < size.width / 2 ? -40 : 40, dy: 0)     // aside, for the one that opens
                w.fade.aim(0, response: 0.2 * s)
                w.leaving = true
                w.ownsIcon = false
            case .home:
                target = w.ownsIcon ? w.origin : w.frame.rect.scaled(0.86)
                way = w.ownsIcon ? .close : .cards
                radius = w.ownsIcon ? 20 : 30
            case .overview:
                break
            }
            if animated, !calmMotion {
                w.frame.aim(target, way.at(s))
                w.corner.aim(radius, response: 0.40 * s)
            } else if animated {                // no flying about: fade instead
                if mode == .home { w.fade.aim(0, response: 0.25); w.ownsIcon = false } else {
                    w.ownsIcon = false
                    w.frame.snap(target)
                    w.corner.snap(radius)
                    if mode == .app(w.id) { w.fade.snap(min(w.fade.value, 0.2)); w.fade.aim(1, response: 0.25) }
                }
            } else {
                w.frame.snap(target)
                w.corner.snap(radius)
            }
        }
        wake()
    }

    // MARK: Cards

    @objc private func moveCards(_ g: UIPanGestureRecognizer) {
        let t = g.translation(in: view), v = g.velocity(in: view)
        switch g.state {
        case .began:
            holding = true
            let p = g.location(in: view)
            held = abs(v.y) > abs(v.x) ? windows.first { $0.view.frame.contains(p) } : nil
            g.setTranslation(.zero, in: view)
            grabbed = scroll.value
        case .changed:
            if let held {
                held.lift.snap(t.y < 0 ? t.y : rubber(t.y, 40))
            } else {
                let last = CGFloat(max(windows.count - 1, 0)), raw = grabbed + t.x / cardStep
                scroll.snap(raw < 0 ? -rubber(-raw, 0.35) : raw > last ? last + rubber(raw - last, 0.35) : raw)
            }
        default:
            holding = false
            if let w = held {
                if t.y < -size.height * 0.16 || v.y < -700 { throwAway(w, v.y) } else { w.lift.aim(0) }
            } else {
                let last = CGFloat(max(windows.count - 1, 0))
                scroll.aim(max(0, min(last, (scroll.value + v.x / cardStep * 0.16).rounded())))
                scroll.velocity = v.x / cardStep
            }
            held = nil
        }
        wake()
    }
    private var grabbed: CGFloat = 0

    private func throwAway(_ w: AppWindow, _ speed: CGFloat) {
        Tap.land()
        w.lift.velocity = min(speed, -900)
        w.lift.aim(-size.height, response: 0.55 * pace, damping: 1)
        w.fade.aim(0, response: 0.5)
        windows.removeAll { $0 === w }
        leavingCards.append(w)
        if w.id == .settings { router.reset() }
        scroll.aim(max(0, min(scroll.target, CGFloat(windows.count - 1))))
        aim(animated: true)
        if windows.isEmpty { goHome() }
    }

    @objc private func pickCard(_ g: UITapGestureRecognizer) {
        let p = g.location(in: view)
        if let w = windows.first(where: { !$0.view.isHidden && $0.view.frame.contains(p) }) { Tap.button(); open(w.id) } else { goHome() }
    }

    // MARK: Control panel

    private func setUpPanel() {
        panel.tiles.forEach { $0.onPress = { [weak self] in self?.wake() } }
        panel.system.tap = { [weak self] in self?.open(.log) }
        panel.network.tap = { [weak self] in self?.openSettings(.network) }
        panel.battery.tap = { [weak self] in self?.openSettings(.battery) }
        panel.openSettings = { [weak self] in self?.openSettings(nil) }
        panel.onEmptyTap = { [weak self] in self?.closePanel() }
        panel.brightness.onLevel = { [device] in device.setBrightness($0) }
        panel.volume.onLevel = { [device] in device.setVolume(Float($0)) }
        panel.torch.tap = { [device] in device.setTorch(!device.torch) }
        panel.dark.tap = { [weak self] in
            guard let self else { return }
            prefs.appearance = isDark ? .light : .dark
        }
        panel.awake.tap = { [prefs] in prefs.keepAwake.toggle() }
        panel.effects.tap = { [prefs] in prefs.effects.toggle() }
        panel.light.choose = { [prefs] in prefs.light = $0 }
    }

    private func openSettings(_ page: SettingsPage?) {
        router.show(page)
        open(.settings)
    }

    private var isDark: Bool { prefs.appearance == .dark || (prefs.appearance == .system && traitCollection.userInterfaceStyle == .dark) }

    private func closePanel() {
        guard panel.open.target != 0 else { return }
        panel.open.aim(0, response: 0.34 * pace, damping: 1)
        wake()
    }

    @objc private func pullPanel(_ g: UIPanGestureRecognizer) {
        let t = g.translation(in: view), v = g.velocity(in: view)
        let long = panel.side == .top ? size.height * 0.36 : size.width * 0.72
        // Once it is open, both ways back close it.
        func along(_ p: CGPoint) -> CGFloat {
            if closing { return min(0, abs(p.y) > abs(p.x) ? p.y / (size.height * 0.36) : -p.x / (size.width * 0.72)) }
            return (panel.side == .top ? p.y : -p.x) / long
        }
        switch g.state {
        case .began:
            closing = panel.open.target > 0.5
            if !closing {
                let start = g.location(in: view)
                panel.side = start.y - t.y < status.frame.height + 24 && abs(v.y) >= abs(v.x) * 0.6 ? .top : .right
                view.endEditing(true)
                Tap.button()
            }
            grabbedPanel = panel.open.value
        case .changed:
            let raw = grabbedPanel + along(t)
            panel.open.snap(raw < 0 ? 0 : raw > 1 ? 1 + rubber(raw - 1, 0.10) : raw)
        default:
            let speed = along(v), ahead = panel.open.value + speed * 0.18
            let opens = closing ? ahead > 0.72 : ahead > 0.38
            panel.open.aim(opens && g.state != .cancelled ? 1 : 0, response: 0.42 * pace, damping: opens ? 0.80 : 1)
            panel.open.velocity = speed
        }
        wake()
    }
    private var closing = false
    private var grabbedPanel: CGFloat = 0

    // MARK: Each frame

    func wake() { ticker.speed = .fast }

    func ripple(at p: CGPoint, _ strength: Float) {
        guard prefs.effects, size.width > 0 else { return }
        ripples[nextRipple] = SIMD4(Float(p.x / size.width), Float(p.y / size.width), time, strength)
        nextRipple = (nextRipple + 1) % ripples.count
        rippleEnd = time + 2.6
        wake()
    }

    private func tick(_ dt: CGFloat) {
        guard size.width > 0 else { return }
        time += Float(dt)
        away.step(dt)
        overview.step(dt)
        scroll.step(dt)
        rise.step(dt)
        tilt.step(dt)
        turn.step(dt)
        for i in home.items { i.press.step(dt) }
        for w in windows + leavingCards { w.step(dt) }
        panel.step(dt)
        if let g = motion.deviceMotion?.gravity { tilt.aim(CGFloat(max(-1, min(1, g.x * 1.6)))) }

        CATransaction.begin()
        CATransaction.setDisableActions(true)
        let palette = Palette.mix(from, to, Float(turn.value))
        paint(palette)
        var u = LightUniforms()
        u.paint(palette)
        u.screen = SIMD4(Float(size.width), Float(size.height), Float(view.window?.windowScene?.screen.scale ?? 3), time)
        u.look = SIMD4(Float(tilt.value), Float(0.85 * smooth(away.value, 0, 1)), Float(1 + 0.12 * away.value), 1)
        u.more = SIMD4(prefs.effects ? 1 : 0.35, Float(0.18 * overview.value), palette.dark, Float((1 - rise.value) * 0.20))
        u.ripples = (ripples[0], ripples[1], ripples[2], ripples[3])

        let covered = drawWindows(u)
        drawHome(u, covered: covered)
        drawPanel(u, palette)
        showBars(covered: covered)
        CATransaction.commit()
        rest(covered: covered)
    }

    private func drawHome(_ u: LightUniforms, covered: Bool) {
        let shown = smooth(rise.value, 0.25, 0.85) * (1 - smooth(panel.open.value, 0, 0.32))
        let move = home.show(away: away.value, focus: focus, opacity: shown)
        for icon in home.icons { icon.isEmpty = windows.contains { $0.id == icon.id && $0.ownsIcon && !$0.fromTile && !$0.view.isHidden } }
        let hidden = covered || panel.open.value >= 0.62
        guard !hidden else { return }
        let seen = home.opacity(away.value) * shown
        var panes: [Pane] = []
        if seen > 0.004 {
            panes.append(Pane(move(home.tray), radius: 36, opacity: seen))
            for i in home.items where !((i as? AppIcon)?.isEmpty ?? false) {
                panes.append(Pane(move(i.place).scaled(1 - 0.07 * i.press.value), radius: i.radius * (1 - 0.13 * away.value), frost: i.frost,
                                  strength: 1 + 0.5 * i.press.value, opacity: seen, tint: i.tint, glow: i.press.value))
            }
        }
        sea.draw(u, background: true, panes: panes)
    }

    /// Returns whether an app covers the whole screen and lies still.
    private func drawWindows(_ u: LightUniforms) -> Bool {
        var panes: [Pane] = [], covered = false
        let page = Ink.page.resolvedColor(with: UITraitCollection(userInterfaceStyle: isDark ? .dark : .light)).components
        for w in (windows + leavingCards).reversed() where !w.view.isHidden {
            var r = w.frame.rect
            r.origin.x += scroll.value * cardStep * overview.value
            r.origin.y += w.lift.value
            let open = w.openness(size.width)
            w.show(at: r, screen: view.bounds, open: open, overview: overview.value)
            let still = !w.isMoving && !overview.isMoving
            if mode == .app(w.id), still { covered = true; w.view.layer.cornerRadius = 0 } else { panes.append(w.pane(at: r, open: open, page: page)) }
            if w.leaving, still || w.fade.value < 0.01 || (w.ownsIcon && arrived(w)) {
                w.view.isHidden = true
                w.header.alpha = 0
                if w.ownsIcon, !calmMotion { ripple(at: w.origin.middle, 1); Tap.land() }
                w.ownsIcon = false
            }
        }
        leavingCards.removeAll { w in
            guard w.view.isHidden || w.lift.value < -size.height * 0.95 || w.fade.value < 0.01 else { return false }
            remove(w)
            return true
        }
        drops.isHidden = panes.isEmpty
        if !panes.isEmpty { drops.draw(u, background: false, panes: panes) }
        stage.isUserInteractionEnabled = { if case .app = mode { return true } else { return false } }()
        let cards = overview.value
        clear.alpha = windows.isEmpty ? 0 : cards
        clear.isUserInteractionEnabled = mode == .overview
        empty.alpha = windows.isEmpty && mode == .overview ? cards : 0
        return covered
    }

    /// Close enough to its icon that the icon can take over: same place, same size, same glass.
    private func arrived(_ w: AppWindow) -> Bool {
        let r = w.frame.rect
        return abs(r.width - w.origin.width) < 0.6 && abs(r.height - w.origin.height) < 0.6 && abs(r.midX - w.origin.midX) < 0.6 && abs(r.midY - w.origin.midY) < 0.6
            && abs(w.frame.y.velocity) < 40
    }

    private func drawPanel(_ u: LightUniforms, _ palette: Palette) {
        let p = panel.open.value, on = p > 0.001
        if panel.isHidden == on {
            panel.isHidden = !on
            panelGlass.isHidden = !on
            if on { device.refresh() }
        }
        guard on else { return }
        let panes = panel.show(palette)
        var v = u
        v.look.y = 1
        v.look.w = Float(smooth(p, 0, 0.55))
        v.look.z = Float(1.12 - 0.06 * min(1, p))
        v.more.y = 0.10 + 0.20 * palette.dark
        panelGlass.draw(v, background: true, panes: panes)
    }

    private func showBars(covered: Bool) {
        // Dark on a light app, white on everything else.
        var ink: CGFloat = 0
        if case .app(let id) = mode, !isDark, let w = windows.first(where: { $0.id == id }) { ink = smooth(w.openness(size.width), 0.6, 0.95) * (1 - overview.value) }
        ink *= 1 - smooth(panel.open.value, 0.1, 0.6)
        if abs(ink - statusInk) > 0.004 {
            statusInk = ink
            let c = UIColor(white: 1, alpha: 1).mixed(with: UIColor(red: 0.043, green: 0.102, blue: 0.180, alpha: 1), ink)
            status.color = c
            nav.color = c
        }
        status.showTime(smooth(away.value, 0.3, 0.9))
    }

    /// Decides how often the next frames are needed.
    private func rest(covered: Bool) {
        let busy = away.isMoving || overview.isMoving || scroll.isMoving || rise.isMoving || turn.isMoving || panel.isMoving || holding
            || (windows + leavingCards).contains { $0.isMoving && !$0.view.isHidden } || !leavingCards.isEmpty
            || home.items.contains { $0.press.isMoving } || time < rippleEnd
        ticker.speed = busy ? .fast : covered && panel.open.value <= 0 ? .stopped : .calm
    }

    private func paint(_ palette: Palette) {
        guard palette != painted else { return }
        painted = palette
        home.recolor(palette.ink)
        panel.recolor(palette)
    }

    // MARK: News

    private func prefsChanged() {
        if prefs.light.palette != to {
            from = Palette.mix(from, to, Float(turn.value))
            to = prefs.light.palette
            turn.snap(0)
            turn.aim(1, response: 1.4, damping: 1)
        }
        for w in made.values { w.host.overrideUserInterfaceStyle = prefs.appearance.style }
        nav.swapped = prefs.backOnRight
        panel.dark.isOn = isDark
        panel.awake.isOn = prefs.keepAwake
        panel.effects.isOn = prefs.effects
        panel.light.choice = prefs.light
        statusInk = -1
        if prefs.tilt, !calmMotion, motion.isDeviceMotionAvailable, UIApplication.shared.applicationState != .background {
            if !motion.isDeviceMotionActive {
                motion.deviceMotionUpdateInterval = 1.0 / 30
                motion.startDeviceMotionUpdates()
            }
        } else {
            motion.stopDeviceMotionUpdates()
            tilt.aim(0)
        }
        wake()
    }

    private func showDevice() {
        panel.brightness.show(device.brightness)
        panel.volume.show(CGFloat(device.volume))
        panel.torch.isEnabled = device.hasTorch
        panel.torch.isOn = device.torch
        panel.network.show(device.link == .wifi ? "wifi" : device.link == .none ? "wifi.slash" : device.link == .cellular ? "antenna.radiowaves.left.and.right" : "network",
                           device.link.rawValue, device.link == .none ? "No connection" : "Connected")
        let level = device.battery < 0 ? 100 : Int(device.battery * 100)
        let symbol = device.charging ? "battery.100percent.bolt" : level > 87 ? "battery.100percent" : level > 62 ? "battery.75percent" : level > 37 ? "battery.50percent"
            : level > 12 ? "battery.25percent" : "battery.0percent"
        panel.battery.show(symbol, device.batteryText, device.batteryDetail)
        status.show(link: device.link, battery: symbol, text: device.battery < 0 ? "" : device.batteryText)
        wake()
    }

    private func showSystem() {
        let (number, detail) = boot.summary
        home.system.show(number: number, detail: detail)
        panel.system.show(boot.isUp ? "checkmark.seal.fill" : "power", "OpenHarmony 7.0", boot.isUp ? "\(number) \(detail)" : detail)
    }

    private func everySecond() {
        home.tellTime()
        status.tellTime()
        var s = hb_stats()
        hb_get_stats(&s)
        let new = s.syscalls >= calls ? s.syscalls - calls : 0
        calls = s.syscalls
        home.swell.show(perSecond: Double(new))
        showSystem()
        if prefs.light == .auto, prefs.light.palette != to { prefsChanged() }
    }

    #if targetEnvironment(simulator)
    /// Goes to a place by itself, so that a build can be looked at without anyone touching it: --show home|settings|display|system|panel|half|opening|closing|overview|log
    private func demo() {
        let words = ProcessInfo.processInfo.arguments
        guard let i = words.firstIndex(of: "--show"), i + 1 < words.count else { return }
        let what = words[i + 1]
        if let i = words.firstIndex(of: "--light"), i + 1 < words.count, let c = LightChoice(rawValue: words[i + 1]) { prefs.light = c }
        if let i = words.firstIndex(of: "--look"), i + 1 < words.count, let c = Appearance(rawValue: words[i + 1]) { prefs.appearance = c }
        func after(_ s: Double, _ f: @escaping @MainActor @Sendable () -> Void) { DispatchQueue.main.asyncAfter(deadline: .now() + s, execute: f) }
        rise.snap(1)
        switch what {
        case "settings": after(1) { self.open(.settings) }
        case "log": after(1) { self.open(.log) }
        case "terminal": after(1) { self.open(.terminal) }
        case "tests": after(1) { self.open(.tests) }
        case "panel", "half": after(1) { self.panel.open.aim(what == "half" ? 0.5 : 1); self.wake() }
        case "overview":
            for (n, id) in [AppID.log, .terminal, .settings].enumerated() { after(1 + Double(n) * 0.9) { self.open(id) }; after(1.6 + Double(n) * 0.9) { self.goHome() } }
            after(4.2) { self.toggleOverview() }
        case "tour":            // for a film
            after(1.0) { self.open(.settings) }
            after(2.6) { self.goHome() }
            after(4.0) { self.open(.log, from: self.home.system.place) }
            after(5.4) { self.toggleOverview() }
            after(7.0) { self.goHome() }
            after(8.2) { self.panel.side = .top; self.panel.open.aim(1, response: 0.42, damping: 0.80); self.wake() }
            after(10.2) { self.closePanel() }
        default:
            if let page = SettingsPage(rawValue: what) { after(1) { self.openSettings(page) } }
        }
    }
    #endif
}

extension Shell: UIGestureRecognizerDelegate {
    func gestureRecognizer(_ g: UIGestureRecognizer, shouldReceive touch: UITouch) -> Bool {
        let p = touch.location(in: view)
        switch g.name {
        case "panel":
            if panel.open.target > 0.5 || panel.open.value > 0.5 {
                if p.y > nav.frame.minY { return false }
                var v = touch.view
                while let now = v, now !== view { if now is LevelTile { return false }; v = now.superview }
                return true
            }
            return (p.y < status.frame.height + 16 && p.x > size.width * 0.5) || (p.x > size.width - 18 && p.y < nav.frame.minY)
        case "cards", "pick":
            return mode == .overview && panel.open.value < 0.01 && p.y < nav.frame.minY && !clear.frame.contains(p)
        default:
            return true
        }
    }

    /// Lists wait to see whether it is the panel that is being pulled.
    func gestureRecognizer(_ g: UIGestureRecognizer, shouldBeRequiredToFailBy other: UIGestureRecognizer) -> Bool {
        g.name == "panel" && other is UIPanGestureRecognizer && other.name != "level" && other.view !== view
    }
}

extension UIColor {
    var components: SIMD4<Float> {
        var r: CGFloat = 0, g: CGFloat = 0, b: CGFloat = 0, a: CGFloat = 0
        getRed(&r, green: &g, blue: &b, alpha: &a)
        return SIMD4(Float(r), Float(g), Float(b), Float(a))
    }

    func mixed(with other: UIColor, _ t: CGFloat) -> UIColor {
        let c = components + (other.components - components) * Float(t)
        return UIColor(red: CGFloat(c.x), green: CGFloat(c.y), blue: CGFloat(c.z), alpha: CGFloat(c.w))
    }
}

/// The time at the left, the network and the battery at the right.
final class StatusBar: UIView {
    private let time = UILabel(), text = UILabel(), link = UIImageView(), battery = UIImageView()
    var color = UIColor.white {
        didSet { time.textColor = color; text.textColor = color; link.tintColor = color; battery.tintColor = color }
    }

    override init(frame: CGRect) {
        super.init(frame: frame)
        isUserInteractionEnabled = false
        time.font = .monospacedDigitSystemFont(ofSize: 16, weight: .semibold)
        text.font = .monospacedDigitSystemFont(ofSize: 13, weight: .semibold)
        for i in [link, battery] {
            i.preferredSymbolConfiguration = UIImage.SymbolConfiguration(pointSize: 15, weight: .medium)
            i.contentMode = .center
        }
        for v in [time, text, link, battery] { addSubview(v) }
        color = .white
        tellTime()
    }

    required init?(coder: NSCoder) { fatalError("not used") }

    func tellTime() {
        let now = Date().formatted(date: .omitted, time: .shortened).components(separatedBy: CharacterSet(charactersIn: " \u{202F}\u{00A0}"))
        time.text = now.first { $0.contains(where: \.isNumber) }
    }
    func showTime(_ a: CGFloat) { time.alpha = a }

    func show(link l: Device.Link, battery symbol: String, text t: String) {
        link.image = UIImage(systemName: l == .none ? "wifi.slash" : l == .cellular ? "cellularbars" : l == .wifi ? "wifi" : "network")
        battery.image = UIImage(systemName: symbol)
        text.text = t
        setNeedsLayout()
    }

    override func layoutSubviews() {
        super.layoutSubviews()
        let y = bounds.height > 50 ? bounds.height * 0.60 : bounds.height * 0.5         // beside the camera, when there is one
        let side: CGFloat = bounds.width > 360 ? 34 : 18
        time.frame = CGRect(x: side, y: y - 11, width: 80, height: 22)
        var x = bounds.width - side + 6
        battery.frame = CGRect(x: x - 28, y: y - 11, width: 28, height: 22)
        x = battery.frame.minX - 3
        let w = text.sizeThatFits(CGSize(width: 60, height: 22)).width
        text.frame = CGRect(x: x - w, y: y - 11, width: w, height: 22)
        x = text.frame.minX - 4
        link.frame = CGRect(x: x - 22, y: y - 11, width: 22, height: 22)
    }
}

/// Back, home and recent apps.
final class NavBar: UIView {
    private final class Key: UIControl {
        let glyph: GlyphView
        private let flash = UIView()

        init(_ g: Glyph, _ name: String) {
            glyph = GlyphView(g, weight: 2.1)
            super.init(frame: .zero)
            flash.isUserInteractionEnabled = false
            flash.alpha = 0
            addSubview(flash)
            addSubview(glyph)
            isAccessibilityElement = true
            accessibilityLabel = name
            accessibilityTraits = .button
        }

        required init?(coder: NSCoder) { fatalError("not used") }

        override func layoutSubviews() {
            super.layoutSubviews()
            glyph.bounds = CGRect(x: 0, y: 0, width: 22, height: 22)
            glyph.center = CGPoint(x: bounds.midX, y: 26)
            flash.bounds = CGRect(x: 0, y: 0, width: 64, height: 40)
            flash.layer.cornerRadius = 20
            flash.center = glyph.center
        }

        override var isHighlighted: Bool {
            didSet {
                guard isHighlighted != oldValue else { return }
                UIView.animate(withDuration: isHighlighted ? 0.12 : 0.45, delay: 0, usingSpringWithDamping: isHighlighted ? 1 : 0.55, initialSpringVelocity: 0,
                               options: [.allowUserInteraction, .beginFromCurrentState]) {
                    self.glyph.transform = self.isHighlighted ? CGAffineTransform(scaleX: 0.78, y: 0.78) : .identity
                    self.flash.alpha = self.isHighlighted ? 0.16 : 0
                    self.flash.transform = self.isHighlighted ? .identity : CGAffineTransform(scaleX: 0.7, y: 0.7)
                }
            }
        }

        var color = UIColor.white { didSet { glyph.color = color; flash.backgroundColor = color } }
    }

    private let keys = [Key(.back, "Back"), Key(.home, "Home"), Key(.recents, "Recent apps")]
    var back: (() -> Void)?, home: (() -> Void)?, recents: (() -> Void)?
    var color = UIColor.white { didSet { keys.forEach { $0.color = color } } }
    var swapped = false { didSet { setNeedsLayout() } }

    override init(frame: CGRect) {
        super.init(frame: frame)
        for (i, k) in keys.enumerated() {
            k.addAction(UIAction { [weak self] _ in
                Tap.button()
                [self?.back, self?.home, self?.recents][i]?()
            }, for: .touchUpInside)
            k.color = .white
            addSubview(k)
        }
    }

    required init?(coder: NSCoder) { fatalError("not used") }

    override func layoutSubviews() {
        super.layoutSubviews()
        let wide = min(bounds.width, 440), w = wide / 3, left = (bounds.width - wide) / 2
        for (i, k) in (swapped ? keys.reversed() : keys).enumerated() { k.frame = CGRect(x: left + w * CGFloat(i), y: 0, width: w, height: bounds.height) }
    }
}
