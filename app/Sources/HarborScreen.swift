import SwiftUI
import UIKit

/// Shows what programs draw on OpenHarmony's screen device.
struct HarborScreen: UIViewRepresentable {
    func makeUIView(context: Context) -> ScreenView { ScreenView(frame: .zero) }
    func updateUIView(_ view: ScreenView, context: Context) { }
    static func dismantleUIView(_ view: ScreenView, coordinator: ()) { view.stop() }

    final class ScreenView: UIView {
        private var link: CADisplayLink?
        private var seen: UInt64 = 0
        private var pixels = [UInt8](repeating: 0, count: Int(HB_SCREEN_W * HB_SCREEN_H * 4))

        override init(frame: CGRect) {
            super.init(frame: frame)
            layer.contentsGravity = .resizeAspect
            isAccessibilityElement = true
            accessibilityLabel = "OpenHarmony screen"
            // The link keeps its target alive, so hand it one that does not own this view.
            link = CADisplayLink(target: Ticker(self), selector: #selector(Ticker.tick))
            link?.add(to: .main, forMode: .common)
        }

        required init?(coder: NSCoder) { fatalError("not used") }

        func stop() { link?.invalidate() }

        fileprivate func refresh() {
            guard hb_copy_frame(&pixels, &seen), let data = CGDataProvider(data: Data(pixels) as CFData) else { return }
            let info = CGBitmapInfo(rawValue: CGImageAlphaInfo.noneSkipLast.rawValue)
            let image = CGImage(width: Int(HB_SCREEN_W), height: Int(HB_SCREEN_H), bitsPerComponent: 8, bitsPerPixel: 32,
                                bytesPerRow: Int(HB_SCREEN_W) * 4, space: CGColorSpaceCreateDeviceRGB(), bitmapInfo: info,
                                provider: data, decode: nil, shouldInterpolate: true, intent: .defaultIntent)
            CATransaction.begin()
            CATransaction.setDisableActions(true)
            layer.contents = image
            CATransaction.commit()
        }
    }

    @MainActor
    private final class Ticker: NSObject {
        private weak var view: ScreenView?
        init(_ view: ScreenView) { self.view = view }
        @objc func tick() { view?.refresh() }
    }
}
