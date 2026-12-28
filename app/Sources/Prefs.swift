import Combine
import UIKit

enum LightChoice: String, CaseIterable, Identifiable {
    case auto, dawn, midday, dusk, night
    var id: String { rawValue }
    var title: String { self == .auto ? "Follow the clock" : rawValue.capitalized }
    var short: String { self == .auto ? "Clock" : rawValue.capitalized }

    var palette: Palette {
        switch self {
        case .dawn: return .dawn
        case .midday: return .midday
        case .dusk: return .dusk
        case .night: return .night
        case .auto:
            switch Calendar.current.component(.hour, from: Date()) {
            case 5..<9: return .dawn
            case 9..<17: return .midday
            case 17..<21: return .dusk
            default: return .night
            }
        }
    }
}

enum Appearance: String, CaseIterable, Identifiable {
    case system, light, dark
    var id: String { rawValue }
    var title: String { self == .system ? "Same as iPhone" : rawValue.capitalized }
    var style: UIUserInterfaceStyle { self == .system ? .unspecified : self == .light ? .light : .dark }
}

enum AnimationSpeed: String, CaseIterable, Identifiable {
    case relaxed, standard, quick
    var id: String { rawValue }
    var title: String { rawValue.capitalized }
    var factor: CGFloat { self == .relaxed ? 1.35 : self == .standard ? 1 : 0.72 }
}

/// What the person has chosen. Kept between launches.
@MainActor
final class Prefs: ObservableObject {
    static let shared = Prefs()

    @Published var light: LightChoice { didSet { keep(light.rawValue, "light") } }
    @Published var appearance: Appearance { didSet { keep(appearance.rawValue, "appearance") } }
    @Published var speed: AnimationSpeed { didSet { keep(speed.rawValue, "speed") } }
    /// Edges that bend and catch the light, and ripples on the water.
    @Published var effects: Bool { didSet { keep(effects, "effects") } }
    /// The light moves as the phone is tilted.
    @Published var tilt: Bool { didSet { keep(tilt, "tilt") } }
    @Published var haptics: Bool { didSet { keep(haptics, "haptics") } }
    @Published var backOnRight: Bool { didSet { keep(backOnRight, "backOnRight") } }
    @Published var keepAwake: Bool { didSet { keep(keepAwake, "keepAwake"); UIApplication.shared.isIdleTimerDisabled = keepAwake } }
    @Published var startSystem: Bool { didSet { keep(startSystem, "startSystem") } }

    private init() {
        let d = UserDefaults.standard
        func on(_ key: String, _ normal: Bool) -> Bool { d.object(forKey: key) as? Bool ?? normal }
        light = LightChoice(rawValue: d.string(forKey: "light") ?? "") ?? .auto
        appearance = Appearance(rawValue: d.string(forKey: "appearance") ?? "") ?? .system
        speed = AnimationSpeed(rawValue: d.string(forKey: "speed") ?? "") ?? .standard
        effects = on("effects", true)
        tilt = on("tilt", true)
        haptics = on("haptics", true)
        backOnRight = on("backOnRight", false)
        keepAwake = on("keepAwake", false)
        startSystem = on("startSystem", true)
    }

    private func keep(_ value: Any, _ key: String) { UserDefaults.standard.set(value, forKey: key) }
}

@MainActor
enum Tap {
    private static let soft = UIImpactFeedbackGenerator(style: .soft), light = UIImpactFeedbackGenerator(style: .light)
    static func button() { if Prefs.shared.haptics { light.impactOccurred(intensity: 0.7) } }
    static func land() { if Prefs.shared.haptics { soft.impactOccurred(intensity: 0.8) } }
}
