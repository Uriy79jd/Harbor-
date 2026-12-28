import Metal
import QuartzCore
import UIKit

/// The colours of one time of day.
struct Palette: Equatable {
    var top, mid, low, sun, deep: SIMD3<Float>
    var height: Float           // of the sun over the horizon, in screen heights
    var size: Float
    var dark: Float             // 1: glass is dark and what is written on it white; 0: the other way round

    static let dawn = Palette(top: [0.100, 0.180, 0.370], mid: [0.400, 0.480, 0.680], low: [0.985, 0.700, 0.540], sun: [1, 0.86, 0.66],
                              deep: [0.040, 0.095, 0.200], height: 0.085, size: 0.050, dark: 1)
    static let midday = Palette(top: [0.130, 0.440, 0.680], mid: [0.420, 0.710, 0.850], low: [0.860, 0.940, 0.950], sun: [1, 0.98, 0.90],
                                deep: [0.020, 0.240, 0.350], height: 0.400, size: 0.042, dark: 0)
    static let dusk = Palette(top: [0.120, 0.075, 0.250], mid: [0.470, 0.180, 0.400], low: [0.990, 0.470, 0.310], sun: [1, 0.74, 0.46],
                              deep: [0.060, 0.030, 0.125], height: 0.052, size: 0.064, dark: 1)
    static let night = Palette(top: [0.008, 0.020, 0.060], mid: [0.028, 0.066, 0.150], low: [0.105, 0.185, 0.320], sun: [0.90, 0.94, 1],
                               deep: [0.004, 0.012, 0.038], height: 0.330, size: 0.034, dark: 1)

    static func mix(_ a: Palette, _ b: Palette, _ t: Float) -> Palette {
        func m(_ x: SIMD3<Float>, _ y: SIMD3<Float>) -> SIMD3<Float> { x + (y - x) * t }
        func f(_ x: Float, _ y: Float) -> Float { x + (y - x) * t }
        return Palette(top: m(a.top, b.top), mid: m(a.mid, b.mid), low: m(a.low, b.low), sun: m(a.sun, b.sun), deep: m(a.deep, b.deep),
                       height: f(a.height, b.height), size: f(a.size, b.size), dark: f(a.dark, b.dark))
    }

    /// For writing on glass.
    var ink: UIColor {
        let t = CGFloat(dark)
        return UIColor(red: 0.03 + 0.97 * t, green: 0.14 + 0.86 * t, blue: 0.24 + 0.76 * t, alpha: 1)
    }
    var sunColor: UIColor { UIColor(red: CGFloat(sun.x), green: CGFloat(sun.y), blue: CGFloat(sun.z), alpha: 1) }
}

/// Laid out as LightShader's Uniforms.
struct LightUniforms {
    var screen = SIMD4<Float>(1, 1, 1, 0)
    var region = SIMD4<Float>(repeating: 0)
    var look = SIMD4<Float>(0, 0, 1, 1)
    var more = SIMD4<Float>(1, 0, 1, 0)
    var top = SIMD4<Float>(), mid = SIMD4<Float>(), low = SIMD4<Float>(), sun = SIMD4<Float>(), deep = SIMD4<Float>()
    var ripples = (SIMD4<Float>(), SIMD4<Float>(), SIMD4<Float>(), SIMD4<Float>())

    mutating func paint(_ p: Palette) {
        top = SIMD4(p.top, 0)
        mid = SIMD4(p.mid, 0)
        low = SIMD4(p.low, 0)
        sun = SIMD4(p.sun, p.height)
        deep = SIMD4(p.deep, p.size)
        more.z = p.dark
    }
}

/// One pane of glass, laid out as LightShader's Pane.
struct Pane {
    var rect: SIMD4<Float>      // middle, half the size
    var shape: SIMD4<Float>     // corner radius, frost, strength of the edge, opacity
    var tint: SIMD4<Float>      // colour and how much of it
    var extra = SIMD4<Float>(repeating: 0)

    init(_ r: CGRect, radius: CGFloat, frost: CGFloat = 1, strength: CGFloat = 1, opacity: CGFloat = 1, tint: SIMD4<Float> = .zero, glow: CGFloat = 0) {
        rect = SIMD4(Float(r.midX), Float(r.midY), Float(max(r.width, 1) / 2), Float(max(r.height, 1) / 2))
        shape = SIMD4(Float(radius), Float(frost), Float(strength), Float(max(0, min(1, opacity))))
        self.tint = tint
        extra.x = Float(max(0, glow))
    }
}

/// Everything that draws light shares one device and the same two programs. They are compiled on the phone, from LightShader.
final class LightEngine {
    static let shared: LightEngine? = LightEngine()
    let device: MTLDevice
    let queue: MTLCommandQueue
    let sky, glass: MTLRenderPipelineState

    private init?() {
        guard let device = MTLCreateSystemDefaultDevice(), let queue = device.makeCommandQueue() else { return nil }
        do {
            let library = try device.makeLibrary(source: LightShader.source, options: nil)
            func pipeline(_ name: String) throws -> MTLRenderPipelineState {
                let d = MTLRenderPipelineDescriptor()
                d.vertexFunction = library.makeFunction(name: name + "_vertex")
                d.fragmentFunction = library.makeFunction(name: name + "_fragment")
                let c = d.colorAttachments[0]!
                c.pixelFormat = .bgra8Unorm
                c.isBlendingEnabled = true
                c.sourceRGBBlendFactor = .one
                c.sourceAlphaBlendFactor = .one
                c.destinationRGBBlendFactor = .oneMinusSourceAlpha
                c.destinationAlphaBlendFactor = .oneMinusSourceAlpha
                return try device.makeRenderPipelineState(descriptor: d)
            }
            sky = try pipeline("sky")
            glass = try pipeline("glass")
        } catch {
            print("Harbor's light could not be compiled: \(error)")
            return nil
        }
        self.device = device
        self.queue = queue
    }

    func encode(into texture: MTLTexture, _ uniforms: LightUniforms, background: Bool, panes: [Pane], size: CGSize) -> MTLCommandBuffer? {
        let pass = MTLRenderPassDescriptor()
        pass.colorAttachments[0].texture = texture
        pass.colorAttachments[0].loadAction = .clear
        pass.colorAttachments[0].clearColor = MTLClearColor(red: 0, green: 0, blue: 0, alpha: 0)
        pass.colorAttachments[0].storeAction = .store
        guard let buffer = queue.makeCommandBuffer(), let e = buffer.makeRenderCommandEncoder(descriptor: pass) else { return nil }
        var u = uniforms
        let length = MemoryLayout<LightUniforms>.stride
        e.setVertexBytes(&u, length: length, index: 0)
        e.setFragmentBytes(&u, length: length, index: 0)
        if background {
            e.setRenderPipelineState(sky)
            e.drawPrimitives(type: .triangle, vertexStart: 0, vertexCount: 3)
        }
        let list = Array(panes.prefix(40))          // setBytes takes up to 4 KB
        if !list.isEmpty {
            var s = SIMD2<Float>(Float(size.width), Float(size.height))
            e.setRenderPipelineState(glass)
            e.setVertexBytes(list, length: MemoryLayout<Pane>.stride * list.count, index: 1)
            e.setFragmentBytes(list, length: MemoryLayout<Pane>.stride * list.count, index: 1)
            e.setVertexBytes(&s, length: MemoryLayout<SIMD2<Float>>.stride, index: 2)
            e.drawPrimitives(type: .triangleStrip, vertexStart: 0, vertexCount: 4, instanceCount: list.count)
        }
        e.endEncoding()
        return buffer
    }

    /// A still picture of a part of the scene, for Settings.
    func picture(_ palette: Palette, screen: CGSize, region: CGRect, scale: CGFloat, panes: [Pane] = [], strength: Float = 1) -> UIImage? {
        let w = Int(region.width * scale), h = Int(region.height * scale)
        guard w > 0, h > 0 else { return nil }
        let d = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: .bgra8Unorm, width: w, height: h, mipmapped: false)
        d.usage = [.renderTarget]
        d.storageMode = .shared
        guard let texture = device.makeTexture(descriptor: d) else { return nil }
        var u = LightUniforms()
        u.paint(palette)
        u.screen = SIMD4(Float(screen.width), Float(screen.height), Float(scale), 12)
        u.region = SIMD4(Float(region.minX), Float(region.minY), 0, 0)
        u.more.x = strength
        guard let buffer = encode(into: texture, u, background: true, panes: panes, size: region.size) else { return nil }
        buffer.commit()
        buffer.waitUntilCompleted()
        var bytes = [UInt8](repeating: 0, count: w * h * 4)
        texture.getBytes(&bytes, bytesPerRow: w * 4, from: MTLRegionMake2D(0, 0, w, h), mipmapLevel: 0)
        let info = CGBitmapInfo(rawValue: CGImageAlphaInfo.noneSkipFirst.rawValue | CGBitmapInfo.byteOrder32Little.rawValue)
        guard let data = CGDataProvider(data: Data(bytes) as CFData),
              let image = CGImage(width: w, height: h, bitsPerComponent: 8, bitsPerPixel: 32, bytesPerRow: w * 4, space: CGColorSpace(name: CGColorSpace.sRGB)!,
                                  bitmapInfo: info, provider: data, decode: nil, shouldInterpolate: true, intent: .defaultIntent) else { return nil }
        return UIImage(cgImage: image, scale: scale, orientation: .up)
    }
}

/// A layer of light: the scene, panes of glass, or both. It is drawn in step with the views above it.
final class GlassView: UIView {
    override class var layerClass: AnyClass { CAMetalLayer.self }
    private var metal: CAMetalLayer { layer as! CAMetalLayer }

    init(opaque: Bool) {
        super.init(frame: .zero)
        isUserInteractionEnabled = false
        metal.device = LightEngine.shared?.device
        metal.pixelFormat = .bgra8Unorm
        metal.colorspace = CGColorSpace(name: CGColorSpace.sRGB)
        metal.framebufferOnly = true
        metal.presentsWithTransaction = true
        metal.isOpaque = opaque
        backgroundColor = opaque ? UIColor(red: 0.04, green: 0.08, blue: 0.16, alpha: 1) : .clear
    }

    required init?(coder: NSCoder) { fatalError("not used") }

    func draw(_ uniforms: LightUniforms, background: Bool, panes: [Pane]) {
        let scale = CGFloat(uniforms.screen.z), size = CGSize(width: bounds.width * scale, height: bounds.height * scale)
        guard let engine = LightEngine.shared, size.width >= 1, size.height >= 1 else { return }
        if metal.drawableSize != size { metal.contentsScale = scale; metal.drawableSize = size }
        guard let drawable = metal.nextDrawable(),
              let buffer = engine.encode(into: drawable.texture, uniforms, background: background, panes: panes, size: bounds.size) else { return }
        buffer.commit()
        buffer.waitUntilScheduled()
        drawable.present()
    }
}
