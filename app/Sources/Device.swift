import AVFoundation
import Combine
import MediaPlayer
import Network
import UIKit

/// What Harbor can read from and set on the phone it runs on.
@MainActor
final class Device: ObservableObject {
    static let shared = Device()

    enum Link: String { case wifi = "Wi-Fi", cellular = "Cellular", wired = "Ethernet", other = "Connected", none = "Offline" }

    @Published private(set) var battery: Float = -1         // 0 to 1, or -1 when iOS does not say
    @Published private(set) var charging = false
    @Published private(set) var lowPower = false
    @Published private(set) var link = Link.none
    @Published private(set) var isExpensive = false
    @Published private(set) var torch = false
    @Published private(set) var volume: Float = 0.5
    @Published private(set) var brightness: CGFloat = 0.5

    private let monitor = NWPathMonitor()
    private let camera = AVCaptureDevice.default(for: .video)
    private var watching: [NSKeyValueObservation] = []
    /// iOS lets an app change the volume only through this control. It sits in the window, out of sight.
    let volumeControl = MPVolumeView(frame: CGRect(x: -400, y: -400, width: 100, height: 40))

    var hasTorch: Bool { camera?.hasTorch ?? false }

    private init() {
        let device = UIDevice.current, center = NotificationCenter.default
        device.isBatteryMonitoringEnabled = true
        for name in [UIDevice.batteryLevelDidChangeNotification, UIDevice.batteryStateDidChangeNotification, .NSProcessInfoPowerStateDidChange,
                     UIScreen.brightnessDidChangeNotification, UIApplication.didBecomeActiveNotification] {
            center.addObserver(forName: name, object: nil, queue: .main) { _ in Task { @MainActor in Device.shared.refresh() } }
        }
        monitor.pathUpdateHandler = { path in
            let link: Link = path.status != .satisfied ? .none : path.usesInterfaceType(.wifi) ? .wifi : path.usesInterfaceType(.cellular) ? .cellular
                : path.usesInterfaceType(.wiredEthernet) ? .wired : .other
            let expensive = path.isExpensive
            Task { @MainActor in
                Device.shared.link = link
                Device.shared.isExpensive = expensive
            }
        }
        monitor.start(queue: .global(qos: .utility))
        let audio = AVAudioSession.sharedInstance()
        try? audio.setCategory(.ambient)            // other apps keep playing
        try? audio.setActive(true)
        volume = audio.outputVolume
        watching.append(audio.observe(\.outputVolume) { audio, _ in
            let v = audio.outputVolume
            Task { @MainActor in Device.shared.volume = v }
        })
        refresh()
    }

    func refresh() {
        let device = UIDevice.current
        battery = device.batteryLevel
        charging = device.batteryState == .charging || device.batteryState == .full
        lowPower = ProcessInfo.processInfo.isLowPowerModeEnabled
        brightness = UIScreen.main.brightness
        torch = camera?.isTorchActive ?? false
    }

    func setBrightness(_ v: CGFloat) {
        brightness = max(0, min(1, v))
        UIScreen.main.brightness = brightness
    }

    func setVolume(_ v: Float) {
        volume = max(0, min(1, v))
        volumeControl.subviews.compactMap { $0 as? UISlider }.first?.value = volume
    }

    func setTorch(_ on: Bool) {
        guard let camera, camera.hasTorch, (try? camera.lockForConfiguration()) != nil else { return }
        camera.torchMode = on ? .on : .off
        camera.unlockForConfiguration()
        torch = on
    }

    var batteryText: String { battery < 0 ? "Unknown" : "\(Int((battery * 100).rounded()))%" }
    var batteryDetail: String { charging ? (battery >= 1 ? "Charged" : "Charging") : lowPower ? "Low Power Mode" : "On battery" }

    // MARK: Facts

    /// This phone's name in Apple's shops, for the ones people are likely to have.
    static let model: String = {
        var u = utsname()
        uname(&u)
        var id = withUnsafeBytes(of: &u.machine) { String(decoding: $0.prefix { $0 != 0 }, as: UTF8.self) }
        if let simulated = ProcessInfo.processInfo.environment["SIMULATOR_MODEL_IDENTIFIER"] { id = simulated }
        let names = ["iPhone14,2": "iPhone 13 Pro", "iPhone14,3": "iPhone 13 Pro Max", "iPhone14,4": "iPhone 13 mini", "iPhone14,5": "iPhone 13",
                     "iPhone14,7": "iPhone 14", "iPhone14,8": "iPhone 14 Plus", "iPhone15,2": "iPhone 14 Pro", "iPhone15,3": "iPhone 14 Pro Max",
                     "iPhone15,4": "iPhone 15", "iPhone15,5": "iPhone 15 Plus", "iPhone16,1": "iPhone 15 Pro", "iPhone16,2": "iPhone 15 Pro Max",
                     "iPhone17,1": "iPhone 16 Pro", "iPhone17,2": "iPhone 16 Pro Max", "iPhone17,3": "iPhone 16", "iPhone17,4": "iPhone 16 Plus",
                     "iPhone17,5": "iPhone 16e", "iPhone18,1": "iPhone 17 Pro", "iPhone18,2": "iPhone 17 Pro Max", "iPhone18,3": "iPhone 17"]
        return names[id] ?? id
    }()

    /// What iOS counts against this app, in bytes, and how much more it may use.
    static var memory: (used: Int, left: Int) {
        var info = task_vm_info_data_t()
        var count = mach_msg_type_number_t(MemoryLayout<task_vm_info_data_t>.size / MemoryLayout<integer_t>.size)
        let result = withUnsafeMutablePointer(to: &info) { p in
            p.withMemoryRebound(to: integer_t.self, capacity: Int(count)) { task_info(mach_task_self_, task_flavor_t(TASK_VM_INFO), $0, &count) }
        }
        return (result == KERN_SUCCESS ? Int(info.phys_footprint) : 0, Int(os_proc_available_memory()))
    }

    static var storage: (free: Int64, total: Int64) {
        let v = try? URL(fileURLWithPath: NSHomeDirectory()).resourceValues(forKeys: [.volumeAvailableCapacityForImportantUsageKey, .volumeTotalCapacityKey])
        return (v?.volumeAvailableCapacityForImportantUsage ?? 0, Int64(v?.volumeTotalCapacity ?? 0))
    }

    /// How much space the files under a folder take.
    nonisolated static func size(of folder: URL) -> Int64 {
        guard let all = FileManager.default.enumerator(at: folder, includingPropertiesForKeys: [.totalFileAllocatedSizeKey]) else { return 0 }
        return all.reduce(0) { $0 + Int64((try? ($1 as? URL)?.resourceValues(forKeys: [.totalFileAllocatedSizeKey]).totalFileAllocatedSize) ?? 0) }
    }

    /// The phone's own address on the network it uses.
    static var address: String? {
        var list: UnsafeMutablePointer<ifaddrs>?
        guard getifaddrs(&list) == 0 else { return nil }
        defer { freeifaddrs(list) }
        var found: [String: String] = [:]
        var next = list
        while let entry = next {
            defer { next = entry.pointee.ifa_next }
            guard let a = entry.pointee.ifa_addr, a.pointee.sa_family == UInt8(AF_INET) else { continue }
            var text = [CChar](repeating: 0, count: Int(NI_MAXHOST))
            if getnameinfo(a, socklen_t(a.pointee.sa_len), &text, socklen_t(text.count), nil, 0, NI_NUMERICHOST) == 0 {
                found[String(cString: entry.pointee.ifa_name)] = String(cString: text)
            }
        }
        return found["en0"] ?? found["pdp_ip0"] ?? found.first { $0.key.hasPrefix("en") }?.value
    }
}

/// What the OpenHarmony system files say about themselves, read the way init reads them.
enum SystemFacts {
    static let values: [String: String] = {
        let folder = Bundle.main.bundlePath + "/hos/system/etc/param"
        var all: [String: String] = [:]
        for name in ["ohos.para", "ohos_const/ohos.para", "ohos_const/harbor.para"] {        // later ones win
            guard let text = try? String(contentsOfFile: folder + "/" + name, encoding: .utf8) else { continue }
            for line in text.split(separator: "\n") where !line.hasPrefix("#") {
                guard let i = line.firstIndex(of: "=") else { continue }
                all[line[..<i].trimmingCharacters(in: .whitespaces)] = line[line.index(after: i)...].trimmingCharacters(in: CharacterSet(charactersIn: " \""))
            }
        }
        return all
    }()
    static var name: String { values["const.product.name"] ?? "Harbor" }
    static var version: String { (values["const.ohos.fullname"] ?? "OpenHarmony-7.0").replacingOccurrences(of: "-", with: " ") }
    static var api: String { values["const.ohos.apiversion"] ?? "26" }
}
