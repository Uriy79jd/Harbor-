import AVFoundation
import CoreMotion
import MediaPlayer
import Network
import Photos
import UIKit

/// The phone's own parts, for the programs inside: facts go to files in /sys/class/harbor, and what they write there is done here.
@MainActor
final class Phone {
    var onReady: (() -> Void)?, onRestart: (() -> Void)?
    private let camera = AVCaptureDevice.default(for: .video)
    private let monitor = NWPathMonitor()
    private let motion = CMMotionManager()
    private let soft = UIImpactFeedbackGenerator(style: .soft), light = UIImpactFeedbackGenerator(style: .light)
    /// iOS lets an app change the volume only through this control. It sits outside of the screen.
    private let volume = MPVolumeView(frame: CGRect(x: -400, y: -400, width: 100, height: 40))
    private var watching: [NSKeyValueObservation] = []
    private var timer: Timer?
    private var link = "none"
    private let lens = Camera()

    nonisolated static let identifier: String = {
        if let s = ProcessInfo.processInfo.environment["SIMULATOR_MODEL_IDENTIFIER"] { return s }
        var u = utsname()
        uname(&u)
        return withUnsafeBytes(of: &u.machine) { String(decoding: $0.prefix { $0 != 0 }, as: UTF8.self) }
    }()
    private static let models = [
        "iPhone14,2": "iPhone 13 Pro", "iPhone14,3": "iPhone 13 Pro Max", "iPhone14,4": "iPhone 13 mini", "iPhone14,5": "iPhone 13", "iPhone14,7": "iPhone 14",
        "iPhone14,8": "iPhone 14 Plus", "iPhone15,2": "iPhone 14 Pro", "iPhone15,3": "iPhone 14 Pro Max", "iPhone15,4": "iPhone 15", "iPhone15,5": "iPhone 15 Plus",
        "iPhone16,1": "iPhone 15 Pro", "iPhone16,2": "iPhone 15 Pro Max", "iPhone17,1": "iPhone 16 Pro", "iPhone17,2": "iPhone 16 Pro Max", "iPhone17,3": "iPhone 16",
        "iPhone17,4": "iPhone 16 Plus", "iPhone17,5": "iPhone 16e", "iPhone18,1": "iPhone 17 Pro", "iPhone18,2": "iPhone 17 Pro Max", "iPhone18,3": "iPhone 17"]

    func attach(to view: UIView) {
        volume.alpha = 0.01
        view.addSubview(volume)
        lens.view = view
    }

    func begin() {
        hb_on_device({ user, name, text in
            guard let user, let name, let text else { return }
            let phone = Unmanaged<Phone>.fromOpaque(user).takeUnretainedValue(), n = String(cString: name), t = String(cString: text)
            DispatchQueue.main.async { phone.wrote(n, t.trimmingCharacters(in: .whitespacesAndNewlines)) }
        }, Unmanaged.passUnretained(self).toOpaque())
        UIDevice.current.isBatteryMonitoringEnabled = true
        hb_set_device("model", Self.models[Self.identifier] ?? Self.identifier)
        hb_set_device("ios", UIDevice.current.systemVersion)
        monitor.pathUpdateHandler = { path in
            let kind = path.status != .satisfied ? "none" : path.usesInterfaceType(.cellular) && !path.usesInterfaceType(.wifi) ? "cell" : "wifi"
            DispatchQueue.main.async { [weak self] in self?.link = kind; self?.tell() }
        }
        monitor.start(queue: .global(qos: .utility))
        let audio = AVAudioSession.sharedInstance()
        try? audio.setCategory(.ambient)            // other apps keep playing
        try? audio.setActive(true)
        watching.append(audio.observe(\.outputVolume) { a, _ in hb_set_device("volume", "\(a.outputVolume)") })
        hb_set_device("volume", "\(audio.outputVolume)")
        if motion.isDeviceMotionAvailable {
            motion.deviceMotionUpdateInterval = 1.0 / 30
            motion.startDeviceMotionUpdates(to: OperationQueue()) { m, _ in if let g = m?.gravity { hb_set_device("tilt", String(format: "%.3f", g.x)) } }
        }
        let app = Bundle.main.bundleURL
        DispatchQueue.global(qos: .utility).async {
            let all = FileManager.default.enumerator(at: app, includingPropertiesForKeys: [.totalFileAllocatedSizeKey])
            var size = 0
            while let f = all?.nextObject() as? URL { size += (try? f.resourceValues(forKeys: [.totalFileAllocatedSizeKey]).totalFileAllocatedSize) ?? 0 }
            let megabytes = size / 1_000_000
            DispatchQueue.main.async { [weak self] in self?.appSize = megabytes }
        }
        hb_set_device("camera", "off")
        photosNow()
        tell()
        timer = Timer.scheduledTimer(withTimeInterval: 1, repeats: true) { [weak self] _ in MainActor.assumeIsolated { self?.tell() } }
    }
    private var appSize = 0

    private func tell() {
        let d = UIDevice.current, level = d.batteryLevel
        let state = (d.batteryState == .charging || d.batteryState == .full ? " charging" : "") + (ProcessInfo.processInfo.isLowPowerModeEnabled ? " low" : "")
        hb_set_device("battery", (level < 0 ? "-1" : "\(Int((level * 100).rounded()))") + state)
        hb_set_device("network", link + " " + (link == "none" ? "" : Self.address ?? ""))
        hb_set_device("brightness", "\(UIScreen.main.brightness)")
        hb_set_device("torch", camera?.isTorchActive == true ? "1" : "0")
        hb_set_device("dark", UITraitCollection.current.userInterfaceStyle == .dark ? "1" : "0")
        let hours = DateFormatter.dateFormat(fromTemplate: "j", options: 0, locale: .current) ?? "h a"
        hb_set_device("clock", "\(TimeZone.current.secondsFromGMT()) \(hours.contains("a") ? 0 : 1)")
        let m = Self.memory
        hb_set_device("memory", "\(m.used / 1_048_576) \(m.left / 1_048_576)")
        let v = try? URL(fileURLWithPath: NSHomeDirectory()).resourceValues(forKeys: [.volumeAvailableCapacityForImportantUsageKey])
        hb_set_device("storage", "\((v?.volumeAvailableCapacityForImportantUsage ?? 0) / 1_000_000) \(appSize)")
    }

    private func wrote(_ name: String, _ text: String) {
        switch name {
        case "brightness": if let v = Double(text) { UIScreen.main.brightness = CGFloat(max(0, min(1, v))) }
        case "volume": if let v = Float(text) { volume.subviews.compactMap { $0 as? UISlider }.first?.value = max(0, min(1, v)) }
        case "torch":
            guard let camera, camera.hasTorch, (try? camera.lockForConfiguration()) != nil else { return }
            camera.torchMode = text == "1" ? .on : .off
            camera.unlockForConfiguration()
        case "awake": UIApplication.shared.isIdleTimerDisabled = text == "1"
        case "haptic": if text == "soft" { soft.impactOccurred(intensity: 0.8) } else { light.impactOccurred(intensity: 0.7) }
        case "copy": UIPasteboard.general.string = System.report()
        case "power": if text == "restart" { onRestart?() }
        case "camera": lens.wrote(text)
        case "photos": photos(ask: text == "ask")
        case "photo": if let n = Int(text) { largePhoto(n) }
        case "ready": onReady?()
        default: break
        }
    }

    // MARK: photos, for the Gallery. Small copies go into OpenHarmony's /data/harbor/photos; a large one follows when a photo is opened.

    private var assets: PHFetchResult<PHAsset>?
    private static let album = System.root.appendingPathComponent("data/harbor/photos")

    private func photosNow() { hb_set_device("photo", "-1 none"); hb_set_device("photos", "unknown"); photos(ask: false) }

    private func photos(ask: Bool) {
        switch PHPhotoLibrary.authorizationStatus(for: .readWrite) {
        case .authorized, .limited: readPhotos()
        case .notDetermined:
            guard ask else { return }
            hb_set_device("photos", "asking")
            PHPhotoLibrary.requestAuthorization(for: .readWrite) { _ in DispatchQueue.main.async { [weak self] in self?.photos(ask: false) } }
        default: hb_set_device("photos", "refused")
        }
    }

    private var readsPhotos = false
    private func readPhotos() {
        guard !readsPhotos else { return }
        readsPhotos = true
        let how = PHFetchOptions()
        how.sortDescriptors = [NSSortDescriptor(key: "creationDate", ascending: false)]
        how.fetchLimit = 400
        let all = PHAsset.fetchAssets(with: .image, options: how), album = Self.album
        // Nothing new since the last time: they are all there already.
        if let had = assets, had.count == all.count, had.firstObject?.localIdentifier == all.firstObject?.localIdentifier { readsPhotos = false; return }
        assets = all
        DispatchQueue.global(qos: .userInitiated).async {
            try? FileManager.default.removeItem(at: album)
            try? FileManager.default.createDirectory(at: album, withIntermediateDirectories: true)
            let one = PHImageRequestOptions()
            one.isSynchronous = true
            one.isNetworkAccessAllowed = false
            one.deliveryMode = .highQualityFormat
            one.resizeMode = .fast
            hb_set_device("photos", "ready 0")
            for i in 0..<all.count {
                autoreleasepool {
                    var data: Data?
                    PHImageManager.default().requestImage(for: all.object(at: i), targetSize: CGSize(width: 260, height: 260), contentMode: .aspectFill, options: one) { image, _ in data = image?.jpegData(compressionQuality: 0.8) }
                    try? (data ?? Data()).write(to: album.appendingPathComponent("\(i).jpg"))
                }
                if i % 6 == 5 || i == all.count - 1 { hb_set_device("photos", "ready \(i + 1)") }
            }
            DispatchQueue.main.async { [weak self] in self?.readsPhotos = false }
        }
    }

    private func largePhoto(_ n: Int) {
        guard let assets, n >= 0, n < assets.count else { return }
        hb_set_device("photo", "\(n) wait")
        let how = PHImageRequestOptions()
        how.isNetworkAccessAllowed = true               // it may be in iCloud
        how.deliveryMode = .highQualityFormat
        let to = Self.album.appendingPathComponent("large.jpg")
        PHImageManager.default().requestImage(for: assets.object(at: n), targetSize: CGSize(width: 2048, height: 2048), contentMode: .aspectFit, options: how) { image, _ in
            DispatchQueue.global(qos: .userInitiated).async {
                guard let image else { return }
                // Upright, whatever way the camera was held.
                let format = UIGraphicsImageRendererFormat()
                format.scale = 1
                let size = CGSize(width: image.size.width * image.scale, height: image.size.height * image.scale)
                let data = UIGraphicsImageRenderer(size: size, format: format).jpegData(withCompressionQuality: 0.9) { _ in image.draw(in: CGRect(origin: .zero, size: size)) }
                try? data.write(to: to)
                hb_set_device("photo", "\(n) ready")
            }
        }
    }

    /// What iOS counts against this app, and how much more it may use, in bytes.
    private static var memory: (used: Int, left: Int) {
        var info = task_vm_info_data_t()
        var count = mach_msg_type_number_t(MemoryLayout<task_vm_info_data_t>.size / MemoryLayout<integer_t>.size)
        let result = withUnsafeMutablePointer(to: &info) { p in
            p.withMemoryRebound(to: integer_t.self, capacity: Int(count)) { task_info(mach_task_self_, task_flavor_t(TASK_VM_INFO), $0, &count) }
        }
        return (result == KERN_SUCCESS ? Int(info.phys_footprint) : 0, Int(os_proc_available_memory()))
    }

    /// The phone's own address on the network it uses.
    private static var address: String? {
        var list: UnsafeMutablePointer<ifaddrs>?
        guard getifaddrs(&list) == 0 else { return nil }
        defer { freeifaddrs(list) }
        var found: [String: String] = [:], next = list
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
