import AVFoundation
import AVKit
import ImageIO
import Photos
import UIKit

/// The iPhone's camera, for the Camera program inside OpenHarmony. Its pictures go straight into OpenHarmony's graphics; what the program asks for
/// comes as words written to /sys/class/harbor/camera, and how the camera is doing can be read there.
final class Camera: NSObject, @unchecked Sendable {
    private let session = AVCaptureSession(), queue = DispatchQueue(label: "camera"), frames = DispatchQueue(label: "camera frames", qos: .userInteractive)
    private let photo = AVCapturePhotoOutput(), movie = AVCaptureMovieFileOutput(), preview = AVCaptureVideoDataOutput()
    private var input: AVCaptureDeviceInput?, sound: AVCaptureDeviceInput?
    private var turning: AVCaptureDevice.RotationCoordinator?
    private var front = false, video = false, isOpen = false, large = false, flash = "auto", trouble = ""
    private var saved = 0, waiting = 0, began: Date?
    private var watch: [NSKeyValueObservation] = []
    private var unit: CGFloat = 1                       // what the lens's zoom of 1 is called: 0.5 with the ultra wide one
    @MainActor private var buttons: (any UIInteraction)?
    @MainActor weak var view: UIView?
    private static let last = System.root.appendingPathComponent("data/harbor/camera.jpg")

    @MainActor func wrote(_ text: String) {
        let w = text.split(separator: " ").map(String.init)
        guard let first = w.first else { return }
        let a = w.count > 1 ? w[1] : "", number = CGFloat(Double(a) ?? 0)
        switch first {
        case "open": open()
        case "close": close()
        case "flip": queue.async { self.front.toggle(); self.arrange() }
        case "mode": queue.async { self.video = a == "video"; self.arrange() }
        case "zoom": queue.async { self.zoom(number, smooth: w.count > 2) }
        case "focus": if w.count > 2 { let y = CGFloat(Double(w[2]) ?? 0.5); queue.async { self.focus(number, y) } }
        case "bias": queue.async { self.change { d in d.setExposureTargetBias(max(d.minExposureTargetBias, min(d.maxExposureTargetBias, Float(number)))) } }
        case "flash": queue.async { self.flash = a; self.tell() }
        case "large": queue.async { self.large = a == "1"; self.tell() }
        case "shoot": queue.async { self.shoot() }
        default: break
        }
    }

    @MainActor private func open() {
        switch AVCaptureDevice.authorizationStatus(for: .video) {
        case .authorized: queue.async { self.isOpen = true; self.arrange(); if self.input != nil { self.session.startRunning() }; self.tell() }
        case .notDetermined:
            hb_set_device("camera", "asking")
            AVCaptureDevice.requestAccess(for: .video) { _ in DispatchQueue.main.async { self.open() } }
        default: hb_set_device("camera", "refused")
        }
        shutterButtons(true)
    }

    @MainActor private func close() {
        shutterButtons(false)
        queue.async {
            self.isOpen = false
            if self.movie.isRecording { self.movie.stopRecording() }
            self.session.stopRunning()
            hb_camera_frame(nil)
            hb_set_device("camera", "off")
        }
    }

    /// The Camera Control and the volume buttons take the photo, as in Apple's camera.
    @MainActor private func shutterButtons(_ on: Bool) {
        guard #available(iOS 17.2, *), let view else { return }
        if on, buttons == nil {
            let i = AVCaptureEventInteraction { [weak self] event in if event.phase == .ended { self?.queue.async { self?.shoot() } } }
            view.addInteraction(i)
            buttons = i
        }
        (buttons as? AVCaptureEventInteraction)?.isEnabled = on
    }

    private func lens() -> AVCaptureDevice? {
        let kinds: [AVCaptureDevice.DeviceType] = front ? [.builtInTrueDepthCamera, .builtInWideAngleCamera] : [.builtInTripleCamera, .builtInDualWideCamera, .builtInWideAngleCamera]
        for k in kinds { if let d = AVCaptureDevice.default(k, for: .video, position: front ? .front : .back) { return d } }
        return nil
    }

    private func arrange() {
        guard isOpen else { return }
        guard let d = lens(), let new = try? AVCaptureDeviceInput(device: d) else { trouble = "none"; hb_set_device("camera", "none"); return }
        if movie.isRecording { movie.stopRecording() }
        session.beginConfiguration()
        if let input { session.removeInput(input) }
        session.sessionPreset = .inputPriority
        if session.canAddInput(new) { session.addInput(new); input = new }
        // One set of outputs for photos, one for video.
        if video {
            session.removeOutput(photo)
            session.sessionPreset = session.canSetSessionPreset(.hd4K3840x2160) ? .hd4K3840x2160 : .high
            if !session.outputs.contains(movie), session.canAddOutput(movie) { session.addOutput(movie) }
            if AVCaptureDevice.authorizationStatus(for: .audio) == .authorized { addSound() } else {
                AVCaptureDevice.requestAccess(for: .audio) { ok in if ok { self.queue.async { self.session.beginConfiguration(); self.addSound(); self.session.commitConfiguration() } } }
            }
        } else {
            session.removeOutput(movie)
            if let sound { session.removeInput(sound); self.sound = nil }
            session.sessionPreset = .photo
            if !session.outputs.contains(photo), session.canAddOutput(photo) { session.addOutput(photo) }
            photo.maxPhotoQualityPrioritization = .quality
            if let most = d.activeFormat.supportedMaxPhotoDimensions.max(by: { $0.width < $1.width }) { photo.maxPhotoDimensions = most }
            if photo.isZeroShutterLagSupported { photo.isZeroShutterLagEnabled = true }
            if photo.isResponsiveCaptureSupported { photo.isResponsiveCaptureEnabled = true }
        }
        if !session.outputs.contains(preview) {
            preview.alwaysDiscardsLateVideoFrames = true
            preview.videoSettings = [kCVPixelBufferPixelFormatTypeKey as String: kCVPixelFormatType_32BGRA]
            preview.setSampleBufferDelegate(self, queue: frames)
            if session.canAddOutput(preview) { session.addOutput(preview) }
        }
        preview.automaticallyConfiguresOutputBufferDimensions = false
        preview.deliversPreviewSizedOutputBuffers = true
        if let c = preview.connection(with: .video) {
            if c.isVideoRotationAngleSupported(90) { c.videoRotationAngle = 90 }
            if c.isVideoMirroringSupported { c.automaticallyAdjustsVideoMirroring = false; c.isVideoMirrored = front }
        }
        if let c = movie.connection(with: .video), c.isVideoStabilizationSupported { c.preferredVideoStabilizationMode = .auto }
        cameraControl(d)
        session.commitConfiguration()
        unit = d.isVirtualDevice && d.constituentDevices.contains { $0.deviceType == .builtInUltraWideCamera } ? 0.5 : 1
        turning = AVCaptureDevice.RotationCoordinator(device: d, previewLayer: nil)
        change { d in
            d.videoZoomFactor = max(1, min(d.maxAvailableVideoZoomFactor, 1 / self.unit))
            if d.isSubjectAreaChangeMonitoringEnabled == false { d.isSubjectAreaChangeMonitoringEnabled = true }
        }
        watch = [d.observe(\.videoZoomFactor) { [weak self] _, _ in self?.queue.async { self?.tell() } }]
        tell()
    }

    private func addSound() {
        guard video, sound == nil, let m = AVCaptureDevice.default(for: .audio), let i = try? AVCaptureDeviceInput(device: m), session.canAddInput(i) else { return }
        session.addInput(i)
        sound = i
    }

    /// Sliding a finger on the Camera Control of an iPhone 16 zooms or changes the exposure.
    private func cameraControl(_ d: AVCaptureDevice) {
        guard #available(iOS 18.0, *), session.supportsControls else { return }
        for c in session.controls { session.removeControl(c) }
        for c in [AVCaptureSystemZoomSlider(device: d), AVCaptureSystemExposureBiasSlider(device: d)] as [AVCaptureControl] where session.canAddControl(c) { session.addControl(c) }
        session.setControlsDelegate(self, queue: queue)
    }

    private func change(_ what: (AVCaptureDevice) -> Void) {
        guard let d = input?.device, (try? d.lockForConfiguration()) != nil else { return }
        what(d)
        d.unlockForConfiguration()
    }

    private func zoom(_ z: CGFloat, smooth: Bool) {
        change { d in
            let v = max(d.minAvailableVideoZoomFactor, min(min(d.maxAvailableVideoZoomFactor, 10 / unit), z / unit))
            if smooth { d.ramp(toVideoZoomFactor: v, withRate: 9) } else { if d.isRampingVideoZoom { d.cancelVideoZoomRamp() }; d.videoZoomFactor = v }
        }
        if smooth { queue.asyncAfter(deadline: .now() + 0.5) { self.tell() } }
    }

    /// x and y: on the upright picture, from 0 to 1. The sensor lies on its side.
    private func focus(_ x: CGFloat, _ y: CGFloat) {
        let p = CGPoint(x: y, y: front ? x : 1 - x)
        change { d in
            if d.isFocusPointOfInterestSupported { d.focusPointOfInterest = p; if d.isFocusModeSupported(.continuousAutoFocus) { d.focusMode = .continuousAutoFocus } }
            if d.isExposurePointOfInterestSupported { d.exposurePointOfInterest = p; if d.isExposureModeSupported(.continuousAutoExposure) { d.exposureMode = .continuousAutoExposure } }
            d.setExposureTargetBias(0)
        }
    }

    private func shoot() {
        guard isOpen, input != nil else { return }
        let angle = turning?.videoRotationAngleForHorizonLevelCapture ?? 90
        if video {
            if movie.isRecording { movie.stopRecording(); return }
            guard let c = movie.connection(with: .video) else { return }
            if c.isVideoRotationAngleSupported(angle) { c.videoRotationAngle = angle }
            movie.startRecording(to: FileManager.default.temporaryDirectory.appendingPathComponent("\(UUID().uuidString).mov"), recordingDelegate: self)
            began = Date()
            tell()
            return
        }
        guard session.outputs.contains(photo), waiting < 3, let c = photo.connection(with: .video) else { return }
        if c.isVideoRotationAngleSupported(angle) { c.videoRotationAngle = angle }
        let s = photo.availablePhotoCodecTypes.contains(.hevc) ? AVCapturePhotoSettings(format: [AVVideoCodecKey: AVVideoCodecType.hevc]) : AVCapturePhotoSettings()
        // 48 megapixels when asked for; otherwise what the camera does best by itself, 24 on an iPhone 16.
        let sizes = input!.device.activeFormat.supportedMaxPhotoDimensions.sorted { $0.width < $1.width }
        if let want = large ? sizes.last : sizes.last(where: { Int($0.width) * Int($0.height) < 30_000_000 }) ?? sizes.first { s.maxPhotoDimensions = want }
        s.photoQualityPrioritization = .balanced
        let mode: AVCaptureDevice.FlashMode = flash == "on" ? .on : flash == "off" ? .off : .auto
        if photo.supportedFlashModes.contains(mode) { s.flashMode = mode }
        s.previewPhotoFormat = s.availablePreviewPhotoPixelFormatTypes.first.map { [kCVPixelBufferPixelFormatTypeKey as String: $0, kCVPixelBufferWidthKey as String: 400, kCVPixelBufferHeightKey as String: 400] }
        waiting += 1
        photo.capturePhoto(with: s, delegate: self)
        tell()
    }

    /// "ready", then: front, zoom, least and most zoom, video, seconds recorded or -1, photos on their way, how many were saved, whether 48 megapixels are there, a word about trouble.
    private func tell() {
        guard isOpen, let d = input?.device else { return }
        let most = d.activeFormat.supportedMaxPhotoDimensions.map { Int($0.width) * Int($0.height) }.max() ?? 0
        let seconds = movie.isRecording || began != nil ? Int(Date().timeIntervalSince(began ?? Date())) : -1
        hb_set_device("camera", String(format: "ready %d %.2f %.2f %.2f %d %d %d %d %d %@", front ? 1 : 0, d.videoZoomFactor * unit, d.minAvailableVideoZoomFactor * unit, min(10, d.maxAvailableVideoZoomFactor * unit), video ? 1 : 0, seconds, waiting, saved, most > 40_000_000 ? 1 : 0, trouble.isEmpty ? "ok" : trouble))
        if began != nil { queue.asyncAfter(deadline: .now() + 0.5) { if self.began != nil { self.tell() } } }
    }

    private func save(_ add: @escaping (PHAssetCreationRequest) -> Void, then: @escaping () -> Void) {
        PHPhotoLibrary.requestAuthorization(for: .addOnly) { status in
            guard status == .authorized || status == .limited else { self.queue.async { self.trouble = "nosave"; self.tell(); then() }; return }
            PHPhotoLibrary.shared().performChanges({ add(PHAssetCreationRequest.forAsset()) }) { ok, _ in self.queue.async { self.trouble = ok ? "" : "nosave"; if ok { self.saved += 1 }; self.tell(); then() } }
        }
    }

    private static func keepSmall(_ image: UIImage) {
        let size = CGSize(width: 200, height: 200), f = UIGraphicsImageRendererFormat()
        f.scale = 1
        let k = max(size.width / image.size.width, size.height / image.size.height), w = image.size.width * k, h = image.size.height * k
        let data = UIGraphicsImageRenderer(size: size, format: f).jpegData(withCompressionQuality: 0.85) { _ in image.draw(in: CGRect(x: (size.width - w) / 2, y: (size.height - h) / 2, width: w, height: h)) }
        try? data.write(to: last, options: .atomic)
    }
}

extension Camera: AVCaptureVideoDataOutputSampleBufferDelegate {
    func captureOutput(_ output: AVCaptureOutput, didOutput sampleBuffer: CMSampleBuffer, from connection: AVCaptureConnection) {
        if let b = CMSampleBufferGetImageBuffer(sampleBuffer) { hb_camera_frame(Unmanaged.passUnretained(b).toOpaque()) }
    }
}

extension Camera: AVCapturePhotoCaptureDelegate {
    func photoOutput(_ output: AVCapturePhotoOutput, didFinishProcessingPhoto photo: AVCapturePhoto, error: Error?) {
        guard error == nil, let data = photo.fileDataRepresentation() else { queue.async { self.waiting = max(0, self.waiting - 1); self.trouble = "failed"; self.tell() }; return }
        if let source = CGImageSourceCreateWithData(data as CFData, nil), let small = CGImageSourceCreateThumbnailAtIndex(source, 0, [kCGImageSourceCreateThumbnailFromImageAlways: true, kCGImageSourceCreateThumbnailWithTransform: true, kCGImageSourceThumbnailMaxPixelSize: 400] as CFDictionary) { Self.keepSmall(UIImage(cgImage: small)) }
        save({ $0.addResource(with: .photo, data: data, options: nil) }) { self.waiting = max(0, self.waiting - 1); self.tell() }
    }
}

extension Camera: AVCaptureFileOutputRecordingDelegate {
    func fileOutput(_ output: AVCaptureFileOutput, didFinishRecordingTo url: URL, from connections: [AVCaptureConnection], error: Error?) {
        let made = AVAssetImageGenerator(asset: AVURLAsset(url: url))
        made.appliesPreferredTrackTransform = true
        made.maximumSize = CGSize(width: 400, height: 400)
        made.generateCGImageAsynchronously(for: .zero) { image, _, _ in if let image { Self.keepSmall(UIImage(cgImage: image)) } }
        queue.async { self.began = nil; self.tell() }
        save({ r in let o = PHAssetResourceCreationOptions(); o.shouldMoveFile = false; r.addResource(with: .video, fileURL: url, options: o) }) { try? FileManager.default.removeItem(at: url) }
    }
}

@available(iOS 18.0, *)
extension Camera: AVCaptureSessionControlsDelegate {
    func sessionControlsDidBecomeActive(_ session: AVCaptureSession) { }
    func sessionControlsWillEnterFullscreenAppearance(_ session: AVCaptureSession) { }
    func sessionControlsWillExitFullscreenAppearance(_ session: AVCaptureSession) { }
    func sessionControlsDidBecomeInactive(_ session: AVCaptureSession) { }
}
