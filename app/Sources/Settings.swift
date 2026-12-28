import SwiftUI
import UIKit

enum SettingsPage: String, CaseIterable, Identifiable {
    case network, display, sound, motion, battery, storage, system, about
    var id: String { rawValue }

    var title: String {
        switch self {
        case .network: return "Network"
        case .display: return "Display and light"
        case .sound: return "Sound and touch"
        case .motion: return "Animations and buttons"
        case .battery: return "Battery"
        case .storage: return "Storage and memory"
        case .system: return "OpenHarmony"
        case .about: return "About phone"
        }
    }
    var symbol: String {
        switch self {
        case .network: return "wifi"
        case .display: return "sun.max.fill"
        case .sound: return "speaker.wave.2.fill"
        case .motion: return "square.on.square"
        case .battery: return "battery.75percent"
        case .storage: return "internaldrive.fill"
        case .system: return "cpu.fill"
        case .about: return "info.circle.fill"
        }
    }
    /// What someone may type to find it.
    var words: String {
        switch self {
        case .network: return "wi-fi wifi cellular internet ip address connection"
        case .display: return "brightness wallpaper dark mode light appearance theme glass effects tilt sun awake screen dawn midday dusk night"
        case .sound: return "volume haptics vibration"
        case .motion: return "speed animation navigation back button order recents home"
        case .battery: return "charge charging power low"
        case .storage: return "space memory ram files free"
        case .system: return "services harmony boot start restart shut down running processes"
        case .about: return "model version device name iphone mate api"
        }
    }
}

/// Which page of Settings is open. The back button asks it first.
@MainActor
final class SettingsRouter: ObservableObject {
    @Published private(set) var page: SettingsPage?
    @Published var search = ""
    private static let spring = Animation.spring(response: 0.42, dampingFraction: 0.9)

    func go(_ p: SettingsPage?) { withAnimation(Self.spring) { page = p } }
    /// Before the app comes to the front.
    func show(_ p: SettingsPage?) { page = p }
    func reset() { page = nil; search = "" }

    func back() -> Bool {
        if page != nil { go(nil); return true }
        if !search.isEmpty { search = ""; return true }
        return false
    }
}

struct SettingsApp: View {
    @EnvironmentObject private var router: SettingsRouter
    @Environment(\.accessibilityReduceMotion) private var calm

    var body: some View {
        ZStack {
            // The page underneath slides a little the other way, as if it were further back.
            GeometryReader { g in
                MainPage()
                    .offset(x: router.page == nil || calm ? 0 : -g.size.width * 0.24)
                    .overlay(Color.black.opacity(router.page == nil ? 0 : 0.18).allowsHitTesting(false))
            }
            .accessibilityHidden(router.page != nil)
            if let page = router.page {
                Group {
                    switch page {
                    case .network: NetworkPage()
                    case .display: DisplayPage()
                    case .sound: SoundPage()
                    case .motion: MotionPage()
                    case .battery: BatteryPage()
                    case .storage: StoragePage()
                    case .system: SystemPage()
                    case .about: AboutPage()
                    }
                }
                .id(page)
                .transition(calm ? .opacity : .move(edge: .trailing))
                .zIndex(1)
                .gesture(DragGesture(minimumDistance: 24).onEnded { d in
                    if d.startLocation.x < 36, d.translation.width > 70 { router.go(nil) }
                })
            }
        }
        .background(Color.page)
    }
}

// MARK: The first page

private struct MainPage: View {
    @EnvironmentObject private var router: SettingsRouter
    @EnvironmentObject private var boot: Boot
    @EnvironmentObject private var device: Device
    @EnvironmentObject private var prefs: Prefs

    var body: some View {
        AppPage("Settings") {
            PageScroll {
                HStack(spacing: 10) {
                    Image(systemName: "magnifyingglass").foregroundStyle(Color.quiet)
                    TextField("Search settings", text: $router.search).autocorrectionDisabled().submitLabel(.search)
                    if !router.search.isEmpty {
                        Button { router.search = "" } label: { Image(systemName: "xmark.circle.fill").foregroundStyle(Color.quiet) }.accessibilityLabel("Clear")
                    }
                }
                .padding(.horizontal, 16)
                .frame(minHeight: 46)
                .background(Color.card, in: Capsule())
                if router.search.isEmpty {
                    PhoneCard { router.go(.about) }
                    group([.network, .display, .sound])
                    group([.motion, .battery, .storage])
                    group([.system, .about])
                } else if found.isEmpty {
                    Text("Nothing in Settings matches \u{201C}\(router.search)\u{201D}. Try one word, such as brightness.")
                        .foregroundStyle(Color.quiet)
                        .padding(.horizontal, 4)
                } else {
                    group(found)
                }
            }
            .scrollDismissesKeyboard(.immediately)
        }
    }

    private var found: [SettingsPage] {
        let q = router.search.lowercased().trimmingCharacters(in: .whitespaces)
        return SettingsPage.allCases.filter { $0.title.lowercased().contains(q) || $0.words.contains(q) }
    }

    private func group(_ pages: [SettingsPage]) -> some View {
        Card {
            ForEach(pages) { page in
                if page != pages.first { Divider().overlay(Color.hairline).padding(.leading, 44) }
                Button { router.go(page) } label: {
                    HStack(spacing: 14) {
                        Image(systemName: page.symbol).font(.system(size: 18, weight: .medium)).foregroundStyle(Color.accentInk).frame(width: 30)
                        Text(page.title)
                        Spacer(minLength: 8)
                        Text(note(page)).font(.subheadline).foregroundStyle(Color.quiet).lineLimit(1)
                    }
                    .frame(minHeight: 54)
                    .contentShape(Rectangle())
                }
                .buttonStyle(Pressed())
                .accessibilityIdentifier("settings-" + page.rawValue)
            }
        }
    }

    private func note(_ page: SettingsPage) -> String {
        switch page {
        case .network: return device.link.rawValue
        case .display: return prefs.light.short
        case .sound: return "\(Int(device.volume * 100))%"
        case .motion: return prefs.speed.title
        case .battery: return device.batteryText
        case .system: return boot.phase == .off ? "Off" : "\(boot.running) services"
        case .storage, .about: return ""
        }
    }
}

/// The phone as a slab of glass that stands in the water, with its name.
private struct PhoneCard: View {
    @EnvironmentObject private var prefs: Prefs
    let action: () -> Void
    @State private var picture: UIImage? = nil

    var body: some View {
        Button(action: action) {
            GeometryReader { g in
                ZStack(alignment: .bottomLeading) {
                    if let picture { Image(uiImage: picture).resizable().scaledToFill().frame(width: g.size.width, height: g.size.height) }
                    VStack(alignment: .leading, spacing: 4) {
                        Text(SystemFacts.name).font(.wide(21, .medium)).minimumScaleFactor(0.7).lineLimit(1)
                        Text(SystemFacts.version).font(.subheadline.weight(.medium)).opacity(0.86)
                    }
                    .foregroundStyle(.white)
                    .shadow(color: .black.opacity(0.35), radius: 8)
                    .frame(maxWidth: g.size.width * 0.66, alignment: .leading)
                    .padding(20)
                }
                .onAppear { draw(g.size.width) }
                .onChange(of: prefs.light) { _, _ in draw(g.size.width) }
                .onChange(of: prefs.effects) { _, _ in draw(g.size.width) }
            }
            .frame(height: 176)
            .background(Color.black.opacity(0.3))
            .clipShape(RoundedRectangle(cornerRadius: 28, style: .continuous))
        }
        .buttonStyle(Pressed())
        .accessibilityLabel("\(SystemFacts.name), \(SystemFacts.version)")
    }

    private func draw(_ width: CGFloat) {
        guard width > 0 else { return }
        let screen = CGSize(width: width, height: width * 2.17), sea = screen.height * 0.615, region = CGRect(x: 0, y: sea - 112, width: width, height: 176)
        var p = prefs.light.palette
        p.height = 0.075            // the sun stands low behind the glass, whatever the time
        picture = LightEngine.shared?.picture(p, screen: screen, region: region, scale: 3, panes: [
            Pane(CGRect(x: width - 98, y: region.minY + 22, width: 62, height: 132), radius: 15, frost: 0.15, strength: prefs.effects ? 1.5 : 0.4)
        ])
    }
}

// MARK: Pages

private struct Page<Content: View>: View {
    @EnvironmentObject private var router: SettingsRouter
    let page: SettingsPage
    @ViewBuilder let content: Content
    var body: some View { AppPage(page.title, back: { router.go(nil) }) { PageScroll { content } } }
}

private struct Note: View {
    let text: String
    init(_ text: String) { self.text = text }
    var body: some View { Text(text).font(.footnote).foregroundStyle(Color.quiet).padding(.horizontal, 18).padding(.top, -8) }
}

private struct Switch: View {
    let title: String
    @Binding var on: Bool
    init(_ title: String, _ on: Binding<Bool>) { self.title = title; _on = on }
    var body: some View { Toggle(title, isOn: $on).tint(.accentInk).frame(minHeight: 52) }
}

/// A few choices next to each other; what marks the chosen one glides to it.
private struct Choices<Value: Hashable & Identifiable>: View {
    let values: [Value]
    let name: (Value) -> String
    @Binding var chosen: Value
    @Namespace private var space

    var body: some View {
        HStack(spacing: 4) {
            ForEach(values) { v in
                Button { withAnimation(.spring(response: 0.34, dampingFraction: 0.8)) { chosen = v } } label: {
                    Text(name(v))
                        .font(.subheadline.weight(.medium))
                        .lineLimit(1)
                        .minimumScaleFactor(0.7)
                        .foregroundStyle(chosen == v ? Color.onAccent : Color.ink)
                        .frame(maxWidth: .infinity, minHeight: 42)
                        .background { if chosen == v { Capsule().fill(Color.accentInk).matchedGeometryEffect(id: "mark", in: space) } }
                        .contentShape(Capsule())
                }
                .buttonStyle(.plain)
                .accessibilityAddTraits(chosen == v ? .isSelected : [])
            }
        }
        .padding(4)
        .background(Color.hairline, in: Capsule())
    }
}

/// A thick bar to pull, like the ones in the control panel lying down.
private struct Level: View {
    let symbol: String, title: String
    let value: Double
    let set: (Double) -> Void
    @State private var start: Double? = nil

    var body: some View {
        GeometryReader { g in
            ZStack(alignment: .leading) {
                Rectangle().fill(Color.hairline)
                Rectangle().fill(Color.accentInk).frame(width: g.size.width * value)
                Image(systemName: symbol).font(.system(size: 18, weight: .medium)).foregroundStyle(value > 0.12 ? Color.onAccent : Color.ink).padding(.leading, 16)
            }
            .clipShape(Capsule())
            .contentShape(Capsule())
            .gesture(DragGesture(minimumDistance: 2).onChanged { d in
                let from = start ?? value
                start = from
                set(max(0, min(1, from + d.translation.width / g.size.width)))
            }.onEnded { _ in start = nil })
        }
        .frame(height: 50)
        .accessibilityElement()
        .accessibilityLabel(title)
        .accessibilityValue("\(Int(value * 100))%")
        .accessibilityAdjustableAction { set(max(0, min(1, value + ($0 == .increment ? 0.1 : -0.1)))) }
    }
}

private struct DisplayPage: View {
    @EnvironmentObject private var prefs: Prefs
    @EnvironmentObject private var device: Device
    @State private var pictures: [LightChoice: UIImage] = [:]

    var body: some View {
        Page(page: .display) {
            Card {
                Text("Light").font(.headline).padding(.top, 14)
                HStack(spacing: 8) {
                    ForEach(LightChoice.allCases) { c in
                        Button { prefs.light = c } label: { sky(c) }
                            .buttonStyle(Pressed())
                            .accessibilityLabel(c.title)
                            .accessibilityAddTraits(prefs.light == c ? .isSelected : [])
                    }
                }
                .padding(.vertical, 14)
            }
            Note(prefs.light == .auto ? "The sun follows your clock: dawn from 5, midday from 9, dusk from 17, night from 21." : "It stays \(prefs.light.rawValue) until you change it.")
            Card {
                Text("Brightness").font(.headline).padding(.top, 14)
                Level(symbol: "sun.max.fill", title: "Brightness", value: device.brightness) { device.setBrightness($0) }.padding(.vertical, 14)
            }
            Card {
                Text("Apps").font(.headline).padding(.top, 14)
                Choices(values: Appearance.allCases, name: \.title, chosen: $prefs.appearance).padding(.vertical, 14)
            }
            Card {
                Switch("Light effects", $prefs.effects)
                Divider().overlay(Color.hairline)
                Switch("Light follows how you hold the phone", $prefs.tilt)
                Divider().overlay(Color.hairline)
                Switch("Keep the screen on", $prefs.keepAwake)
            }
            Note("Light effects bend what is behind the glass at its edges, and send ripples over the water.")
        }
        .onAppear {
            guard pictures.isEmpty else { return }
            let screen = CGSize(width: 390, height: 844)
            for c in LightChoice.allCases {
                pictures[c] = LightEngine.shared?.picture(c.palette, screen: screen, region: CGRect(origin: .zero, size: screen), scale: 0.6)
            }
        }
    }

    private func sky(_ c: LightChoice) -> some View {
        VStack(spacing: 7) {
            Color.hairline
                .aspectRatio(0.5, contentMode: .fit)
                .overlay { if let p = pictures[c] { Image(uiImage: p).resizable().scaledToFill() } }
                .overlay { if c == .auto { Image(systemName: "clock").font(.system(size: 20, weight: .semibold)).foregroundStyle(.white).shadow(radius: 4) } }
                .clipShape(RoundedRectangle(cornerRadius: 13, style: .continuous))
                .padding(3)
                .overlay { RoundedRectangle(cornerRadius: 16, style: .continuous).strokeBorder(prefs.light == c ? Color.accentInk : .clear, lineWidth: 2) }
            Text(c.short).font(.caption.weight(.medium)).lineLimit(1).minimumScaleFactor(0.7)
        }
    }
}

private struct MotionPage: View {
    @EnvironmentObject private var prefs: Prefs

    var body: some View {
        Page(page: .motion) {
            Card {
                Text("Animation speed").font(.headline).padding(.top, 14)
                Choices(values: AnimationSpeed.allCases, name: \.title, chosen: $prefs.speed).padding(.vertical, 14)
            }
            Note("How fast apps open and close. If Reduce Motion is on in iOS Settings, they fade instead.")
            Card {
                Text("Navigation buttons").font(.headline).padding(.top, 14)
                order(false)
                Divider().overlay(Color.hairline)
                order(true)
            }
        }
    }

    private func order(_ swapped: Bool) -> some View {
        let keys: [Glyph] = [.back, .home, .recents]
        return Button { prefs.backOnRight = swapped } label: {
            HStack {
                HStack(spacing: 34) {
                    ForEach(0..<3, id: \.self) { i in
                        GlyphShape(glyph: (swapped ? keys.reversed() : keys)[i])
                            .stroke(Color.ink, style: StrokeStyle(lineWidth: 2, lineCap: .round, lineJoin: .round))
                            .frame(width: 21, height: 21)
                    }
                }
                Spacer()
                Image(systemName: prefs.backOnRight == swapped ? "checkmark.circle.fill" : "circle").font(.title3)
                    .foregroundStyle(prefs.backOnRight == swapped ? Color.accentInk : Color.quiet)
            }
            .frame(minHeight: 58)
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel(swapped ? "Back on the right" : "Back on the left")
        .accessibilityAddTraits(prefs.backOnRight == swapped ? .isSelected : [])
    }
}

private struct SoundPage: View {
    @EnvironmentObject private var prefs: Prefs
    @EnvironmentObject private var device: Device

    var body: some View {
        Page(page: .sound) {
            Card {
                Text("Volume").font(.headline).padding(.top, 14)
                Level(symbol: "speaker.wave.2.fill", title: "Volume", value: Double(device.volume)) { device.setVolume(Float($0)) }.padding(.vertical, 14)
            }
            Card { Switch("Vibrate when I press buttons", $prefs.haptics) }
        }
    }
}

private struct NetworkPage: View {
    @EnvironmentObject private var device: Device
    @State private var address: String?

    var body: some View {
        Page(page: .network) {
            Card {
                HStack(spacing: 14) {
                    Image(systemName: device.link == .none ? "wifi.slash" : device.link == .cellular ? "antenna.radiowaves.left.and.right" : "wifi")
                        .font(.system(size: 26, weight: .medium)).foregroundStyle(Color.accentInk)
                    VStack(alignment: .leading, spacing: 2) {
                        Text(device.link.rawValue).font(.title3.weight(.semibold))
                        Text(device.link == .none ? "Turn on Wi-Fi or cellular data in iOS Settings." : "Connected").foregroundStyle(Color.quiet)
                    }
                }
                .padding(.vertical, 16)
                if device.link != .none {
                    FactRow("Address", address ?? "Unknown")
                    FactRow("Counts as limited data", device.isExpensive ? "Yes" : "No")
                }
            }
            Note("OpenHarmony uses this iPhone's connection. Only iOS can switch it on or off.")
        }
        .onAppear { address = Device.address }
        .onChange(of: device.link) { _, _ in address = Device.address }
    }
}

private struct BatteryPage: View {
    @EnvironmentObject private var device: Device

    var body: some View {
        Page(page: .battery) {
            Card {
                VStack(alignment: .leading, spacing: 14) {
                    HStack(alignment: .firstTextBaseline, spacing: 12) {
                        Text(device.batteryText).font(.wide(44, .light))
                        Text(device.batteryDetail).foregroundStyle(Color.quiet)
                    }
                    GeometryReader { g in
                        Capsule().fill(Color.hairline)
                            .overlay(alignment: .leading) {
                                Capsule().fill(device.battery < 0.2 && !device.charging ? Color.warn : Color.accentInk).frame(width: g.size.width * CGFloat(max(0, device.battery)))
                            }
                    }
                    .frame(height: 14)
                }
                .padding(.vertical, 18)
                FactRow("Low Power Mode", device.lowPower ? "On" : "Off")
            }
            Note("OpenHarmony's services run on this phone's own processor, so they use some battery while Harbor is open. iOS pauses them when you leave the app.")
        }
        .onAppear { device.refresh() }
    }
}

private struct StoragePage: View {
    @State private var memory = Device.memory
    @State private var storage = Device.storage
    @State private var system: Int64?
    @State private var data: Int64?

    private func size(_ n: Int64?) -> String { n.map { ByteCountFormatter.string(fromByteCount: $0, countStyle: .file) } ?? "Counting" }

    var body: some View {
        Page(page: .storage) {
            Card {
                Text("Memory").font(.headline).padding(.top, 14).padding(.bottom, 6)
                FactRow("Harbor uses now", ByteCountFormatter.string(fromByteCount: Int64(memory.used), countStyle: .memory))
                FactRow("iOS allows this much more", ByteCountFormatter.string(fromByteCount: Int64(memory.left), countStyle: .memory))
            }
            Card {
                Text("Storage").font(.headline).padding(.top, 14).padding(.bottom, 6)
                FactRow("OpenHarmony and Harbor", size(system))
                FactRow("Files made by programs", size(data))
                FactRow("Free on this iPhone", size(storage.free))
            }
        }
        .task {
            system = await Harbor.offMain { Device.size(of: Bundle.main.bundleURL) }
            let folder = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
            data = await Harbor.offMain { Device.size(of: folder) }
            while !Task.isCancelled {
                memory = Device.memory
                try? await Task.sleep(for: .seconds(1))
            }
        }
    }
}

private struct SystemPage: View {
    @EnvironmentObject private var boot: Boot
    @EnvironmentObject private var prefs: Prefs
    @State private var services: [Service] = []

    struct Service: Identifiable {
        let id: Int, name: String, threads: Int
    }

    var body: some View {
        Page(page: .system) {
            Card {
                HStack(alignment: .firstTextBaseline, spacing: 12) {
                    Text(boot.summary.0).font(.wide(44, .light))
                    Text(boot.summary.1).foregroundStyle(Color.quiet)
                }
                .padding(.vertical, 14)
                FactRow("Version", SystemFacts.version)
                FactRow("API level", SystemFacts.api)
            }
            WideButton(boot.phase == .off ? "Start OpenHarmony" : boot.phase == .stopping ? "Shutting down" : "Shut down", strong: boot.phase == .off) {
                boot.phase == .off ? boot.start() : boot.stop()
            }
            .disabled(boot.phase == .stopping)
            Card { Switch("Start when Harbor opens", $prefs.startSystem) }
            if !services.isEmpty {
                Card {
                    Text("Running services").font(.headline).padding(.top, 14).padding(.bottom, 6)
                    ForEach(services) { s in FactRow(s.name, s.threads == 1 ? "1 thread" : "\(s.threads) threads") }
                }
            }
        }
        .task {
            while !Task.isCancelled {
                services = Self.running()
                try? await Task.sleep(for: .seconds(2))
            }
        }
    }

    private static func running() -> [Service] {
        var text = [CChar](repeating: 0, count: 16384)
        hb_service_list(&text, text.count)
        return String(cString: text).split(separator: "\n").compactMap { line -> Service? in
            let f = line.split(separator: "\t", omittingEmptySubsequences: false).map(String.init)
            guard f.count == 4, let id = Int(f[0]), let threads = Int(f[1]) else { return nil }
            func last(_ path: String) -> String { path.split(separator: "/").last.map(String.init) ?? path }
            // Most services are libraries that sa_main loads; the file it is given names them.
            let name = last(f[2]) == "sa_main" ? last(f[3]).replacingOccurrences(of: ".json", with: "") : last(f[2])
            return Service(id: id, name: name.trimmingCharacters(in: CharacterSet(charactersIn: "[]")), threads: threads)
        }
        .sorted { $0.name < $1.name }
    }
}

private struct AboutPage: View {
    @EnvironmentObject private var router: SettingsRouter

    var body: some View {
        Page(page: .about) {
            Card {
                Text("What apps see").font(.headline).padding(.top, 14).padding(.bottom, 6)
                FactRow("Device name", SystemFacts.name)
                FactRow("System", SystemFacts.version)
                FactRow("API level", SystemFacts.api)
                FactRow("Kind of device", (SystemFacts.values["const.product.devicetype"] ?? "phone").capitalized)
            }
            Card {
                Text("What it runs on").font(.headline).padding(.top, 14).padding(.bottom, 6)
                FactRow("Phone", Device.model)
                FactRow("iOS", UIDevice.current.systemVersion)
                FactRow("Memory", ByteCountFormatter.string(fromByteCount: Int64(ProcessInfo.processInfo.physicalMemory), countStyle: .memory))
                FactRow("Harbor", (Bundle.main.infoDictionary?["CFBundleShortVersionString"] as? String ?? "?") + " (" + (Bundle.main.infoDictionary?["CFBundleVersion"] as? String ?? "?") + ")")
            }
            Note("Harbor runs OpenHarmony, the open-source system. It is not made by Huawei or Apple.")
        }
    }
}
