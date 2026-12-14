import MetalKit
import AppKit
import QuartzCore
import DropocalypseCore

// Uniform layouts. Plain Float/Int32 fields only, matching the structs in ShaderSource.swift.

private struct WarpUniforms {
    // Rotation and hue shift are the same for every pixel, so their cos/sin are worked out once
    // per frame here instead of in the shader.
    var aspect: Float = 1, time: Float = 0, zoom: Float = 1, rotCos: Float = 1
    var warpAmount: Float = 0, warpScale: Float = 6, warpSpeed: Float = 1, decay: Float = 0.95
    var driftX: Float = 0, driftY: Float = 0, kaleido: Float = 0, hueCos: Float = 1
    var plasma: Float = 0, bass: Float = 0, mid: Float = 0, treble: Float = 0
    var texelX: Float = 0, texelY: Float = 0
    var mirror: Int32 = 0
    var generative: Float = 0
    var rotSin: Float = 0, hueSin: Float = 0
    var chrome: Float = 0, chromeHue: Float = 0
    var tunnel: Float = 0, tunnelTravel: Float = 0, tunnelTwist: Float = 0, tunnelHit: Float = 0
    var tunnelColor: Float = 0
}

private struct PresentUniforms {
    var flash: Float = 0, vignette: Float = 0.3, brightness: Float = 1, milkMix: Float = 0
    var glitch: Float = 0, glitchTime: Float = 0, glitchPulse: Float = 0, pad: Float = 0
}

private struct LogoUniforms {
    var cx: Float = 0, cy: Float = 0, hx: Float = 0.3, hy: Float = 0.3
    var rotation: Float = 0, aspect: Float = 1, opacity: Float = 1, mipBias: Float = 0
    var r: Float = 1, g: Float = 1, b: Float = 1, tintAmount: Float = 0
}

struct GeomVertex {
    var x: Float, y: Float, r: Float, g: Float, b: Float, a: Float
}

/// Draws one frame per display refresh:
///  1. warp the previous frame (zoom / rotate / ripple / fade) into a new feedback texture
///  2. add this frame's waveform, spectrum and (optionally) a logo trail on top
///  3. composite to the screen with the bouncing logo and its glow
final class Renderer: NSObject, MTKViewDelegate {
    let device: MTLDevice
    private let queue: MTLCommandQueue
    private let capture: AudioCapture
    private let settings: AppSettings
    private let model: VisualizerModel

    private var warpPipeline: MTLRenderPipelineState!
    private var geomPipeline: MTLRenderPipelineState!
    private var geomOverPipeline: MTLRenderPipelineState!
    private var presentPipeline: MTLRenderPipelineState!
    private var logoPipeline: MTLRenderPipelineState!
    private var logoGlowPipeline: MTLRenderPipelineState!
    private var logoInstancedGlowPipeline: MTLRenderPipelineState!
    private var logoTrailPipeline: MTLRenderPipelineState!
    private var signalPipeline: MTLRenderPipelineState!

    private var feedback: [MTLTexture] = []
    private var feedbackIndex = 0
    private let feedbackFormat: MTLPixelFormat = .rgba16Float
    private let feedbackPassDesc = MTLRenderPassDescriptor()
    private let recordPassDesc = MTLRenderPassDescriptor()

    private static let maxVertices = 96_000
    private static let additiveCapacity = 52_000 // the rest is for the alpha-blended "over" batch
    private static let maxKineticInstances = KineticText.rows * 40
    private var vertexBuffers: [MTLBuffer] = []
    private var kineticBuffers: [MTLBuffer] = []
    private var bufferIndex = 0
    private let inflight = DispatchSemaphore(value: 3)

    /// Logos and text items, left to right (top to bottom in portrait). Never empty: with no
    /// items it holds the "YOUR LOGO" placeholder.
    private var itemTextures: [MTLTexture] = []
    /// Cache keys parallel to itemTextures (empty string for placeholder), used for lazy layer splits.
    private var itemKeys: [String] = []
    /// Reusable per-frame scratch buffers to avoid heap allocations in draw(in:).
    private var itemsScratch: [LogoUniforms] = []
    private var weightsScratch: [Float] = []
    /// Each item's own Size (a multiplier on the Logo panel's Size), parallel to itemTextures.
    var itemScales: [Float] = []
    /// Corner logos (top left, top right, bottom left, bottom right): still, like a watermark.
    private var cornerTextures: [MTLTexture?] = Array(repeating: nil, count: OverlayLayout.cornerCount)
    private var cornerKeys: [String] = Array(repeating: "", count: OverlayLayout.cornerCount)
    var cornerOn: [Bool] = Array(repeating: false, count: OverlayLayout.cornerCount)
    var cornerSizes: [Float] = Array(repeating: OverlayLayout.cornerSizeDefault, count: OverlayLayout.cornerCount)

    /// A corner's picture; `key` changes whenever the picture does (nil clears the corner).
    /// `anim` is set for an animated GIF.
    func setCorner(_ c: Int, image: NSImage?, key: String, anim: AnimatedLogo? = nil) {
        guard cornerTextures.indices.contains(c) else { return }
        guard image != nil || anim != nil else {
            cornerTextures[c] = nil
            cornerKeys[c] = ""
            cornerAnims[c] = nil
            return
        }
        if cornerKeys[c] == key, cornerTextures[c] != nil { return }
        if let anim {
            let ring = makeRing(anim)
            cornerTextures[c] = ring.first
            cornerAnims[c] = ring.isEmpty ? nil : AnimState(anim: anim, ring: ring)
        } else if let image {
            cornerTextures[c] = LogoTexture.make(from: image, device: device, queue: queue)
            cornerAnims[c] = nil
        }
        cornerKeys[c] = key
    }

    // MARK: Animated GIF logos

    /// An animated logo on screen: its frames and three textures it takes turns writing into, so
    /// a frame still being drawn by the GPU is never overwritten.
    private final class AnimState {
        let anim: AnimatedLogo
        let ring: [MTLTexture]
        var slot = 0
        var frame = 0
        init(anim: AnimatedLogo, ring: [MTLTexture]) { self.anim = anim; self.ring = ring }
    }
    private var itemAnims: [AnimState?] = []
    private var cornerAnims: [AnimState?] = Array(repeating: nil, count: OverlayLayout.cornerCount)
    private var animCache: [String: AnimState] = [:]

    private func makeRing(_ anim: AnimatedLogo) -> [MTLTexture] {
        guard let first = anim.frames.first else { return [] }
        return (0..<3).compactMap { _ in
            LogoTexture.make(premultiplied: first, width: anim.width, height: anim.height, device: device, queue: queue)
        }
    }

    /// Puts the right frame of each animated logo on screen (only when the frame changes).
    private func advanceAnimations(_ seconds: Double) {
        var changed: [MTLTexture] = []
        func step(_ st: AnimState) -> MTLTexture? {
            let f = st.anim.frame(at: seconds)
            guard f != st.frame, st.anim.frames.indices.contains(f), !st.ring.isEmpty else { return nil }
            st.frame = f
            st.slot = (st.slot + 1) % st.ring.count
            let tex = st.ring[st.slot]
            st.anim.frames[f].withUnsafeBytes { buf in
                tex.replace(region: MTLRegionMake2D(0, 0, st.anim.width, st.anim.height), mipmapLevel: 0,
                            withBytes: buf.baseAddress!, bytesPerRow: st.anim.width * 4)
            }
            changed.append(tex)
            return tex
        }
        for i in itemAnims.indices where i < itemTextures.count {
            if let st = itemAnims[i], let tex = step(st) { itemTextures[i] = tex }
        }
        for c in cornerAnims.indices {
            if let st = cornerAnims[c], let tex = step(st) { cornerTextures[c] = tex }
        }
        guard !changed.isEmpty, let cb = queue.makeCommandBuffer(), let blit = cb.makeBlitCommandEncoder() else { return }
        for tex in changed { blit.generateMipmaps(for: tex) }
        blit.endEncoding()
        cb.commit()   // same queue, so it runs before this frame's drawing
    }
    /// Textures by item key, so editing one text item doesn't reload every image.
    private var textureCache: [String: MTLTexture] = [:]
    private var placeholderTexture: MTLTexture?
    /// Wave (512) and band (48) samples for vs_signal. Copied into the command stream with
    /// setVertexBytes each frame, so frames still in flight never see the next frame's samples.
    private static let signalSampleCount = 560
    private var signalScratch = [Float](repeating: 0, count: signalSampleCount)

    private let spectrum = Spectrum()
    private var spectrumRate: Double = 48_000
    private let fx = StyleFX()
    private var motions = [LogoMotion](repeating: LogoMotion(), count: OverlayLayout.maxItems)
    private var lastTime = CACurrentMediaTime()
    private var startTime = CACurrentMediaTime()
    private var flash: Float = 0
    private var lastFlashBeat = 0
    private var glitchPulse: Float = 0
    private var lastGlitchBeat = 0
    private var tunnelMotion = TunnelMotion()

    /// Each item split into its separate shapes (LogoLayers.swift), one texture per shape.
    private final class ItemLayers {
        var textures: [MTLTexture] = []
        var uv: [(u0: Float, v0: Float, u1: Float, v1: Float)] = []
        var nx: [Float] = [], ny: [Float] = []
        var motion = LayerMotion()
    }
    /// Parallel to itemTextures; nil when an item is a single shape.
    private var itemLayers: [ItemLayers?] = []
    private var layerCache: [String: ItemLayers] = [:]

    // VisualScene blending: crossfade warp/draw parameters when the scene changes.
    private var currentScene: VisualScene = VisualScene.all[0]
    private var previousScene: VisualScene = VisualScene.all[0]
    private var sceneBlend: Float = 1
    private var activeSceneIndex = -1
    private var sceneStartTime = CACurrentMediaTime()

    private var shaderError: String?

    // MilkDrop presets (Milkdrop.swift): the engine, and which preset it has loaded.
    private lazy var milk = MilkdropHost(device: device)
    private var milkLoaded = -1
    private var milkGeneration = -1
    private var milkSamples = [Float](repeating: 0, count: 2048)

    init?(view: MTKView, capture: AudioCapture, settings: AppSettings, model: VisualizerModel) {
        guard let device = view.device ?? MTLCreateSystemDefaultDevice(),
              let queue = device.makeCommandQueue() else { return nil }
        self.device = device
        self.queue = queue
        self.capture = capture
        self.settings = settings
        self.model = model
        super.init()

        view.device = device
        view.colorPixelFormat = .bgra8Unorm
        view.framebufferOnly = true    // keeps presentation fast; the recorder draws its own copy
        view.preferredFramesPerSecond = 60 // MetalView retargets this to the display, or the Look panel cap
        view.clearColor = MTLClearColor(red: 0, green: 0, blue: 0, alpha: 1)
        if let layer = view.layer as? CAMetalLayer {
            // Two drawables instead of three removes a frame of queueing latency.
            layer.maximumDrawableCount = 2
            layer.displaySyncEnabled = true
        }

        do {
            try buildPipelines(pixelFormat: view.colorPixelFormat)
        } catch {
            shaderError = "\(error)"
            model.reportError("Shader compile failed: \(error.localizedDescription)")
        }

        for _ in 0..<3 {
            if let b = device.makeBuffer(length: Self.maxVertices * MemoryLayout<GeomVertex>.stride,
                                         options: .storageModeShared) {
                vertexBuffers.append(b)
            }
            if let kb = device.makeBuffer(length: Self.maxKineticInstances * MemoryLayout<LogoUniforms>.stride,
                                          options: .storageModeShared) {
                kineticBuffers.append(kb)
            }
        }
        itemsScratch.reserveCapacity(OverlayLayout.maxItems)
        weightsScratch.reserveCapacity(OverlayLayout.maxItems)

        placeholderTexture = LogoTexture.placeholder(device: device, queue: queue)
        itemTextures = placeholderTexture.map { [$0] } ?? []
        itemKeys = placeholderTexture != nil ? [""] : []
        itemLayers = placeholderTexture != nil ? [nil] : []
        itemAnims = placeholderTexture != nil ? [nil] : []
    }

    // MARK: Logos and text

    enum ItemSource {
        /// `key` identifies the image (its saved file) so its texture is reused.
        case image(key: String, NSImage)
        /// An animated GIF.
        case animated(key: String, AnimatedLogo)
        case text(String, font: Int, color: Int)

        var cacheKey: String {
            switch self {
            case .image(let key, _): return "image:" + key
            case .animated(let key, _): return "anim:" + key
            case .text(let text, let font, let color): return "text:\(font):\(color):" + text
            }
        }
    }

    /// The items to show, in order (up to OverlayLayout.maxItems). An empty list shows the placeholder.
    func setItems(_ sources: [ItemSource]) {
        var textures: [MTLTexture] = []
        var keys: [String] = []
        var anims: [AnimState?] = []
        var cache: [String: MTLTexture] = [:]
        var newAnimCache: [String: AnimState] = [:]
        for source in sources.prefix(OverlayLayout.maxItems) {
            let key = source.cacheKey
            if case .animated(_, let anim) = source {
                // Each animated item gets its own textures (the same GIF twice animates twice).
                let st = keys.contains(key) ? nil : (animCache[key].flatMap { $0.anim === anim ? $0 : nil })
                guard let state = st ?? { let r = makeRing(anim); return r.isEmpty ? nil : AnimState(anim: anim, ring: r) }()
                else { continue }
                textures.append(state.ring[state.slot])
                keys.append(key)
                anims.append(state)
                newAnimCache[key] = state
                continue
            }
            var tex = textureCache[key] ?? cache[key]
            if tex == nil {
                switch source {
                case .image(_, let image): tex = LogoTexture.make(from: image, device: device, queue: queue)
                case .text(let text, let font, let color):
                    tex = LogoTexture.text(text, font: font, color: color, device: device, queue: queue)
                case .animated: break
                }
            }
            if let tex {
                textures.append(tex)
                keys.append(key)
                anims.append(nil)
                cache[key] = tex
            }
        }
        textureCache = cache
        animCache = newAnimCache
        // Prune layer cache to current keys; actual splitting runs lazily only when Logo Layers are enabled.
        var newLayerCache: [String: ItemLayers] = [:]
        var layers: [ItemLayers?] = []
        for key in keys {
            if let known = layerCache[key] {
                newLayerCache[key] = known
                layers.append(known.textures.count > 1 ? known : nil)
            } else {
                layers.append(nil)
            }
        }
        layerCache = newLayerCache
        if textures.isEmpty, let placeholder = placeholderTexture {
            textures = [placeholder]
            keys = [""]
            layers = [nil]
            anims = [nil]
        }
        itemTextures = textures
        itemKeys = keys
        itemLayers = layers
        itemAnims = anims
    }

    /// Lazily splits any items not yet split, only called when Logo Layers are turned on.
    private func ensureItemLayers() {
        for i in 0..<itemTextures.count {
            let key = i < itemKeys.count ? itemKeys[i] : ""
            // Animated logos aren't split: their shapes change from frame to frame.
            guard !key.isEmpty, !key.hasPrefix("anim:") else { continue }
            if let known = layerCache[key] {
                itemLayers[i] = known.textures.count > 1 ? known : nil
                continue
            }
            let made = makeLayers(itemTextures[i])
            layerCache[key] = made
            itemLayers[i] = made.textures.count > 1 ? made : nil
        }
    }

    /// Reads an item's pixels back (its texture is CPU-visible) and makes a texture per shape.
    private func makeLayers(_ tex: MTLTexture) -> ItemLayers {
        let result = ItemLayers()
        let w = tex.width, h = tex.height
        guard w > 0, h > 0, w * h <= 4096 * 4096, tex.storageMode != .private else { return result }
        var rgba = [UInt8](repeating: 0, count: w * h * 4)
        rgba.withUnsafeMutableBytes { buf in
            tex.getBytes(buf.baseAddress!, bytesPerRow: w * 4, from: MTLRegionMake2D(0, 0, w, h), mipmapLevel: 0)
        }
        let split = LogoLayers.split(rgba, width: w, height: h)
        guard split.layers.count > 1 else { return result }
        let storage: MTLStorageMode = device.hasUnifiedMemory ? .shared : .managed
        for l in 0..<split.layers.count {
            let piece = split.extractLayer(rgba, l)
            let d = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: .rgba8Unorm, width: piece.width,
                                                             height: piece.height, mipmapped: true)
            d.usage = [.shaderRead]
            d.storageMode = storage
            guard let lt = device.makeTexture(descriptor: d) else { return ItemLayers() }
            piece.pixels.withUnsafeBytes { buf in
                lt.replace(region: MTLRegionMake2D(0, 0, piece.width, piece.height), mipmapLevel: 0,
                           withBytes: buf.baseAddress!, bytesPerRow: piece.width * 4)
            }
            result.textures.append(lt)
            result.uv.append(split.uv(l))
            result.nx.append(split.layers[l].cx / Float(w) * 2 - 1)
            result.ny.append(1 - split.layers[l].cy / Float(h) * 2)
        }
        if let cb = queue.makeCommandBuffer(), let blit = cb.makeBlitCommandEncoder() {
            for lt in result.textures { blit.generateMipmaps(for: lt) }
            blit.endEncoding()
            cb.commit()
        }
        return result
    }

    // MARK: Pipelines

    private func buildPipelines(pixelFormat: MTLPixelFormat) throws {
        let library = try device.makeLibrary(source: ShaderSource.metal, options: nil)
        func fn(_ name: String) throws -> MTLFunction {
            guard let f = library.makeFunction(name: name) else {
                throw NSError(domain: "Dropocalypse", code: 1,
                              userInfo: [NSLocalizedDescriptionKey: "Missing shader function \(name)"])
            }
            return f
        }

        enum Blend { case none, additive, premultiplied }
        func make(_ v: String, _ f: String, _ format: MTLPixelFormat, _ blend: Blend) throws -> MTLRenderPipelineState {
            let d = MTLRenderPipelineDescriptor()
            d.vertexFunction = try fn(v)
            d.fragmentFunction = try fn(f)
            let att = d.colorAttachments[0]!
            att.pixelFormat = format
            switch blend {
            case .none:
                att.isBlendingEnabled = false
            case .additive:
                att.isBlendingEnabled = true
                att.rgbBlendOperation = .add
                att.alphaBlendOperation = .add
                att.sourceRGBBlendFactor = .one
                att.destinationRGBBlendFactor = .one
                att.sourceAlphaBlendFactor = .one
                att.destinationAlphaBlendFactor = .one
            case .premultiplied:
                att.isBlendingEnabled = true
                att.rgbBlendOperation = .add
                att.alphaBlendOperation = .add
                att.sourceRGBBlendFactor = .one
                att.destinationRGBBlendFactor = .oneMinusSourceAlpha
                att.sourceAlphaBlendFactor = .one
                att.destinationAlphaBlendFactor = .oneMinusSourceAlpha
            }
            return try device.makeRenderPipelineState(descriptor: d)
        }

        warpPipeline = try make("vs_fullscreen", "fs_warp", feedbackFormat, .none)
        geomPipeline = try make("vs_geom", "fs_geom", feedbackFormat, .additive)
        geomOverPipeline = try make("vs_geom", "fs_geom", feedbackFormat, .premultiplied)
        logoTrailPipeline = try make("vs_logo", "fs_logo", feedbackFormat, .premultiplied)
        presentPipeline = try make("vs_fullscreen", "fs_present", pixelFormat, .none)
        logoGlowPipeline = try make("vs_logo", "fs_logo", pixelFormat, .additive)
        logoInstancedGlowPipeline = try make("vs_logo_instanced", "fs_logo_instanced", pixelFormat, .additive)
        logoPipeline = try make("vs_logo", "fs_logo", pixelFormat, .premultiplied)
        signalPipeline = try make("vs_signal", "fs_geom", feedbackFormat, .additive)
    }

    // MARK: Feedback textures

    private func ensureFeedback(for drawableSize: CGSize) {
        // Cap the feedback buffer so 4K/5K displays stay smooth; it's upscaled when presented.
        let maxDim: CGFloat = 1920
        let scale = min(1, maxDim / max(drawableSize.width, drawableSize.height))
        let w = max(16, Int(drawableSize.width * scale))
        let h = max(16, Int(drawableSize.height * scale))
        if let t = feedback.first, t.width == w, t.height == h { return }

        let d = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: feedbackFormat, width: w, height: h, mipmapped: false)
        d.usage = [.renderTarget, .shaderRead]
        d.storageMode = .private
        feedback = (0..<2).compactMap { _ in device.makeTexture(descriptor: d) }
        feedbackIndex = 0

        // Clear both to black.
        if let cb = queue.makeCommandBuffer() {
            for t in feedback {
                let rp = MTLRenderPassDescriptor()
                rp.colorAttachments[0].texture = t
                rp.colorAttachments[0].loadAction = .clear
                rp.colorAttachments[0].storeAction = .store
                rp.colorAttachments[0].clearColor = MTLClearColor(red: 0, green: 0, blue: 0, alpha: 1)
                cb.makeRenderCommandEncoder(descriptor: rp)?.endEncoding()
            }
            cb.commit()
        }
    }

    // MARK: MTKViewDelegate

    func mtkView(_ view: MTKView, drawableSizeWillChange size: CGSize) {
        let content = FrameLayout.contentRect(viewWidth: Double(size.width), viewHeight: Double(size.height),
                                              portrait: settings.pictureOrientation != 0)
        ensureFeedback(for: CGSize(width: content.width, height: content.height))
    }

    func draw(in view: MTKView) {
        guard shaderError == nil, warpPipeline != nil else { return }
        let size = view.drawableSize
        guard size.width > 0, size.height > 0 else { return }
        let content = FrameLayout.contentRect(viewWidth: Double(size.width), viewHeight: Double(size.height),
                                              portrait: settings.pictureOrientation != 0)
        guard content.width >= 1, content.height >= 1 else { return }
        ensureFeedback(for: CGSize(width: content.width, height: content.height))
        guard feedback.count == 2, !vertexBuffers.isEmpty else { return }

        inflight.wait()

        // Timing (clamped so hitches/sleep never invert particle damping).
        let now = CACurrentMediaTime()
        let dt = min(max(Float(now - lastTime), 0), 0.05)
        lastTime = now
        let t = Float(now - startTime)
        advanceAnimations(now - startTime)

        // Audio: read the newest features right before drawing (lowest latency path).
        let analysis = capture.analysis
        analysis.sensitivity = Float(settings.sensitivity)
        analysis.beatThreshold = Float(settings.beatThreshold)
        let audio = analysis.snapshot()
        // The bars' frequency bands follow the input's real sample rate (44.1, 48 or 96 kHz).
        let rate = capture.sampleRate
        if rate > 0 && rate != spectrumRate {
            spectrumRate = rate
            spectrum.configure(sampleRate: rate)
        }
        spectrum.update(from: analysis, dt: dt)

        updateScene(now: now, dt: dt, audio: audio)
        let scene = blendedScene()

        // ---- MilkDrop: fade its picture in and out with the style blend; projectM itself blends
        // from one preset to the next.
        var milkMix: Float = 0
        var milkTexture: MTLTexture?
        if model.milkCatalog.presets.count > 0 || currentScene.milk >= 0 {
            if milkGeneration != model.milkGeneration {
                milkGeneration = model.milkGeneration
                milkLoaded = -1 // the list changed: load the current preset again
            }
            let k = sceneBlend * sceneBlend * (3 - 2 * sceneBlend)
            let a: Float = previousScene.milk >= 0 ? 1 : 0, b: Float = currentScene.milk >= 0 ? 1 : 0
            milkMix = a + (b - a) * k
            let catalog = model.milkCatalog
            if milk.available, currentScene.milk >= 0, currentScene.milk != milkLoaded,
               currentScene.milk < catalog.presets.count {
                milk.setPreset(catalog.presets[currentScene.milk], userFolder: model.milkFolder, smooth: milkLoaded >= 0)
                milkLoaded = currentScene.milk
            }
            if milk.available, milkMix > 0.001, let fb = feedback.first {
                let count = max(64, min(2048, Int(Double(capture.sampleRate) * Double(max(dt, 0)))))
                milkSamples.withUnsafeMutableBufferPointer { buf in
                    analysis.copyRecentSamples(into: buf.baseAddress!, count: count)
                }
                let scale = min(1, 1280 / Float(max(fb.width, fb.height)))
                milkTexture = milkSamples.withUnsafeBufferPointer { buf in
                    milk.render(width: max(16, Int(Float(fb.width) * scale)), height: max(16, Int(Float(fb.height) * scale)),
                                samples: buf.baseAddress!, count: count)
                }
            }
            if milkTexture == nil { milkMix = 0 }
            if currentScene.milk < 0, milkMix <= 0 { milkLoaded = -1 }
        }

        // Beat flash.
        if audio.beatCount != lastFlashBeat {
            if lastFlashBeat != 0 { flash = max(flash, audio.beatStrength) }
            lastFlashBeat = audio.beatCount
        }
        flash *= pow(0.02, dt) // fast fade
        // Contour Tunnel: mids, highs and transients only. Runs all the time so it never restarts.
        tunnelMotion.update(dt: dt, mid: audio.mid, treble: audio.treble)
        if audio.beatCount != lastGlitchBeat {
            if lastGlitchBeat != 0 { glitchPulse = max(glitchPulse, min(audio.beatStrength, 1)) }
            lastGlitchBeat = audio.beatCount
        }
        glitchPulse *= pow(0.004, max(dt, 0))

        // Kinetic Text fades in and out with the style blend, like MilkDrop.
        let kineticMix: Float = {
            let k = sceneBlend * sceneBlend * (3 - 2 * sceneBlend)
            let a: Float = previousScene.wave == .kineticText ? 1 : 0
            let b: Float = currentScene.wave == .kineticText ? 1 : 0
            return sceneBlend >= 1 ? b : a + (b - a) * k
        }()

        let aspect = Float(content.aspect)
        let src = feedback[feedbackIndex]
        let dst = feedback[1 - feedbackIndex]

        // ---- Logos and text: a row in landscape, a column in portrait, each with its own motion.
        let amounts = LogoMotion.Amounts(pulse: Float(settings.pulse), squash: Float(settings.squash),
                                         bounce: Float(settings.bounce), slide: Float(settings.slide),
                                         wobble: Float(settings.wobble))
        let color = hsv(scene.baseHue + t * scene.hueSpeed + 0.5, 0.8, 1)
        let textures = itemTextures
        itemsScratch.removeAll(keepingCapacity: true)
        var firstRadius: Float = 0
        let layerAmounts = settings.layerAmounts
        let layersOn = layerAmounts.any
        if layersOn { ensureItemLayers() }
        let scales = itemScales
        weightsScratch.removeAll(keepingCapacity: true)
        for i in 0..<textures.count {
            weightsScratch.append(i < scales.count ? scales[i] : 1)
        }
        for (i, tex) in textures.enumerated() {
            let slot = OverlayLayout.slot(index: i, count: textures.count, aspect: aspect, weights: weightsScratch)
            let ext = OverlayLayout.extent(imageAspect: Float(tex.width) / Float(max(tex.height, 1)),
                                           size: Float(settings.logoSize) * OverlayLayout.clampItemScale(weightsScratch[i]),
                                           slot: slot)
            let pose = motions[i].update(dt: dt, audio: audio, amounts: amounts,
                                         variant: OverlayLayout.motionVariant(i))
            var lu = LogoUniforms()
            lu.hx = ext.halfW * pose.scaleX
            lu.hy = ext.halfH * pose.scaleY
            lu.cx = slot.cx + pose.x
            lu.cy = slot.cy + pose.y - 0.08 * Float(settings.bounce)
            lu.rotation = pose.rotation
            lu.aspect = aspect
            lu.r = color.0; lu.g = color.1; lu.b = color.2
            itemsScratch.append(lu)
            if i == 0 { firstRadius = max(ext.halfW, ext.halfH) * 0.9 }
            if i < itemLayers.count, let layers = itemLayers[i] {
                layers.motion.update(dt: dt, amounts: layerAmounts, nx: layers.nx, ny: layers.ny,
                                     bass: audio.bass, mid: audio.mid, treble: audio.treble,
                                     beatCount: audio.beatCount, beatStrength: audio.beatStrength)
            }
        }
        let items = itemsScratch
        let itemLayersNow = itemLayers
        let cornerTexNow = cornerTextures, cornerOnNow = cornerOn, cornerSizeNow = cornerSizes
        /// Draws one item: whole, or shape by shape when logo layers are on.
        func drawItem(_ enc: MTLRenderCommandEncoder, _ i: Int, _ u: LogoUniforms, _ logo: MTLTexture) {
            if layersOn, i < itemLayersNow.count, let layers = itemLayersNow[i] {
                for l in 0..<layers.textures.count {
                    let uv = layers.uv[l]
                    let q = LayerQuad(itemCx: u.cx, itemCy: u.cy, itemHx: u.hx, itemHy: u.hy, itemRotation: u.rotation,
                                      u0: uv.u0, v0: uv.v0, u1: uv.u1, v1: uv.v1, pose: layers.motion.pose(l))
                    var lu = u
                    lu.cx = q.cx; lu.cy = q.cy; lu.hx = q.hx; lu.hy = q.hy; lu.rotation = q.rotation
                    enc.setVertexBytes(&lu, length: MemoryLayout<LogoUniforms>.stride, index: 0)
                    enc.setFragmentBytes(&lu, length: MemoryLayout<LogoUniforms>.stride, index: 0)
                    enc.setFragmentTexture(layers.textures[l], index: 0)
                    enc.drawPrimitives(type: .triangleStrip, vertexStart: 0, vertexCount: 4)
                }
                return
            }
            var lu = u
            enc.setVertexBytes(&lu, length: MemoryLayout<LogoUniforms>.stride, index: 0)
            enc.setFragmentBytes(&lu, length: MemoryLayout<LogoUniforms>.stride, index: 0)
            enc.setFragmentTexture(logo, index: 0)
            enc.drawPrimitives(type: .triangleStrip, vertexStart: 0, vertexCount: 4)
        }
        let firstCenter = items.first.map { SIMD2($0.cx, $0.cy) } ?? SIMD2<Float>(0, 0)

        // Acquire screen drawable and/or recording frame up front so an occluded window can still
        // record, and an occluded non-recording window skips GPU work cleanly.
        let drawable = view.currentDrawable
        let screenPassDesc = drawable != nil ? view.currentRenderPassDescriptor : nil
        let recordFrame = model.recorder?.nextFrameTarget(now: now)
        guard (drawable != nil && screenPassDesc != nil) || recordFrame != nil else {
            inflight.signal()
            return
        }

        guard let cb = queue.makeCommandBuffer() else { inflight.signal(); return }
        let sem = inflight
        cb.addCompletedHandler { _ in sem.signal() }

        let slotIndex = bufferIndex
        bufferIndex = (bufferIndex + 1) % vertexBuffers.count

        // ---- Pass 1+2: warp previous frame, then draw new shapes on top.
        // Skipped completely when MilkDrop is at full opacity (the feedback texture isn't sampled).
        let runFeedbackPass = milkMix < 0.999
        if runFeedbackPass {
            feedbackPassDesc.colorAttachments[0].texture = dst
            feedbackPassDesc.colorAttachments[0].loadAction = .dontCare
            feedbackPassDesc.colorAttachments[0].storeAction = .store

            if let enc = cb.makeRenderCommandEncoder(descriptor: feedbackPassDesc) {
                // Frame-rate independent feedback: tuned for 60 fps, scaled for others.
                let frames = max(0.25, min(4, dt * 60))
                var wu = WarpUniforms()
                wu.aspect = aspect
                wu.time = t
                wu.zoom = pow(scene.zoom + scene.zoomBass * audio.bass, frames)
                let rotation = (scene.rotation + scene.rotationBass * audio.bass) * frames
                wu.rotCos = cos(rotation)
                wu.rotSin = sin(rotation)
                wu.warpAmount = scene.warpAmount * (1 + audio.mid * 0.8)
                wu.warpScale = scene.warpScale
                wu.warpSpeed = scene.warpSpeed
                wu.decay = pow(scene.decay, frames)
                wu.driftX = scene.driftX * frames
                wu.driftY = scene.driftY * frames
                wu.kaleido = scene.kaleido
                wu.mirror = scene.mirror
                wu.generative = scene.generative
                wu.chrome = scene.chrome
                wu.chromeHue = scene.baseHue + t * scene.hueSpeed
                wu.tunnel = scene.tunnel
                wu.tunnelTravel = tunnelMotion.travel
                wu.tunnelTwist = tunnelMotion.twist
                wu.tunnelHit = tunnelMotion.hit
                wu.tunnelColor = tunnelMotion.color
                let hueShift = scene.hueShift * frames
                wu.hueCos = cos(hueShift)
                wu.hueSin = sin(hueShift)
                wu.plasma = scene.plasma
                wu.bass = audio.bass
                wu.mid = audio.mid
                wu.treble = audio.treble
                wu.texelX = 1 / Float(src.width)
                wu.texelY = 1 / Float(src.height)

                enc.setRenderPipelineState(warpPipeline)
                enc.setFragmentTexture(src, index: 0)
                enc.setFragmentBytes(&wu, length: MemoryLayout<WarpUniforms>.stride, index: 0)
                enc.drawPrimitives(type: .triangle, vertexStart: 0, vertexCount: 3)

                // Shapes: solid "over" shapes first, then glowing additive ones.
                let vb = vertexBuffers[slotIndex]
                var builder = GeometryBuilder(buffer: vb, capacity: Self.additiveCapacity, aspect: aspect)
                var overBuilder = GeometryBuilder(buffer: vb, start: Self.additiveCapacity,
                                                  capacity: Self.maxVertices - Self.additiveCapacity, aspect: aspect)
                // Styles built around the logo (Bass Ring, Particle Storm, Lightning) follow the first item.
                let logoRadius = settings.showLogo ? firstRadius : 0
                WaveDrawer.draw(scene: scene, audio: audio, spectrum: spectrum, time: t, dt: dt,
                                logoCenter: firstCenter, logoRadius: logoRadius, fx: fx,
                                into: &builder, over: &overBuilder)
                enc.setVertexBuffer(vb, offset: 0, index: 0)
                if overBuilder.count > 0 {
                    enc.setRenderPipelineState(geomOverPipeline)
                    enc.drawPrimitives(type: .triangle, vertexStart: Self.additiveCapacity, vertexCount: overBuilder.count)
                }
                if builder.count > 0 {
                    enc.setRenderPipelineState(geomPipeline)
                    enc.drawPrimitives(type: .triangle, vertexStart: 0, vertexCount: builder.count)
                }
                drawGpuSignal(enc, scene: scene, audio: audio, time: t, aspect: aspect)

                // Optional logo trail into the feedback buffer, in the same pass (a second pass on
                // the same texture would make the GPU store and reload it).
                if settings.showLogo, settings.logoTrails, !textures.isEmpty {
                    enc.setRenderPipelineState(logoTrailPipeline)
                    for (i, logo) in textures.enumerated() {
                        var tu = items[i]
                        tu.opacity = 0.18
                        tu.tintAmount = 0.6
                        drawItem(enc, i, tu, logo)
                    }
                }
                enc.endEncoding()
            }
        }

        // Fill Kinetic Text instances once per frame (reused for both screen and recording passes).
        var kineticCount = 0
        let kineticBuf: MTLBuffer? = kineticBuffers.isEmpty ? nil : kineticBuffers[slotIndex % kineticBuffers.count]
        if kineticMix > 0.001, let first = textures.first, let kb = kineticBuf {
            let rows = KineticText.layout(time: t, aspect: aspect,
                                          itemAspect: Float(first.width) / Float(max(first.height, 1)),
                                          beatCount: audio.beatCount, pulse: glitchPulse, bass: audio.bass)
            let ptr = kb.contents().bindMemory(to: LogoUniforms.self, capacity: Self.maxKineticInstances)
            for (r, row) in rows.enumerated() {
                let rc = hsv(scene.baseHue + t * scene.hueSpeed + Float(r) * 0.07, 0.75, 1)
                var kc = LogoUniforms()
                kc.cy = row.y
                kc.hx = row.hx
                kc.hy = row.hy
                kc.aspect = aspect
                kc.r = rc.0; kc.g = rc.1; kc.b = rc.2
                kc.tintAmount = 0.85
                kc.mipBias = 0.5
                kc.opacity = row.opacity * kineticMix
                for c in 0..<row.copies where kineticCount < Self.maxKineticInstances {
                    kc.cx = row.x0 + Float(c) * row.spacing
                    ptr[kineticCount] = kc
                    kineticCount += 1
                }
            }
        }

        // The final picture: feedback image + logo. Drawn to the screen, and again into the
        // recording (at its own resolution) so the screen's drawable never has to be read back.
        // In portrait the viewport is the centered 9:16 frame; the bars stay black.
        let glowAmount = Float(settings.glow)
        let logoTintAmount = Float(settings.logoTint)
        let glowOpacity = glowAmount * (0.35 + min(audio.bass, 1.2) * 0.9)
        // The bass beat flash is left out of Contour Tunnel, which ignores the bass.
        var presentU = PresentUniforms(flash: flash * Float(settings.beatFlash) * (1 - min(1, scene.tunnel)),
                                       vignette: scene.vignette,
                                       brightness: Float(settings.brightness), milkMix: milkMix,
                                       glitch: scene.glitch, glitchTime: fmod(t, 1000), glitchPulse: glitchPulse)
        func composite(_ enc: MTLRenderCommandEncoder) {
            enc.setRenderPipelineState(presentPipeline)
            enc.setFragmentTexture(dst, index: 0)
            enc.setFragmentTexture(milkTexture ?? dst, index: 1)
            enc.setFragmentBytes(&presentU, length: MemoryLayout<PresentUniforms>.stride, index: 0)
            enc.drawPrimitives(type: .triangle, vertexStart: 0, vertexCount: 3)

            // Kinetic Text: all copies in a single instanced draw call.
            if kineticCount > 0, let first = textures.first, let kb = kineticBuf {
                enc.setRenderPipelineState(logoInstancedGlowPipeline)
                enc.setVertexBuffer(kb, offset: 0, index: 0)
                enc.setFragmentTexture(first, index: 0)
                enc.drawPrimitives(type: .triangleStrip, vertexStart: 0, vertexCount: 4, instanceCount: kineticCount)
            }

            if settings.showLogo, !textures.isEmpty {
                // Batch all glows first, then all solid logos, avoiding pipeline ping-pong.
                if glowAmount > 0.01 {
                    enc.setRenderPipelineState(logoGlowPipeline)
                    for (i, logo) in textures.enumerated() {
                        var gu = items[i]
                        gu.hx *= 1.18
                        gu.hy *= 1.18
                        gu.mipBias = 5
                        gu.tintAmount = 1
                        gu.opacity = glowOpacity
                        drawItem(enc, i, gu, logo)
                    }
                }
                enc.setRenderPipelineState(logoPipeline)
                for (i, logo) in textures.enumerated() {
                    var lu = items[i]
                    lu.opacity = 1
                    lu.tintAmount = logoTintAmount
                    drawItem(enc, i, lu, logo)
                }
            }

            // Corner logos: drawn last, still and untinted, so they sit on top like a watermark.
            var boundCornerPipe = settings.showLogo && !textures.isEmpty
            for c in 0..<OverlayLayout.cornerCount where cornerOnNow[c] {
                guard let tex = cornerTexNow[c] else { continue }
                if !boundCornerPipe {
                    enc.setRenderPipelineState(logoPipeline)
                    boundCornerPipe = true
                }
                let r = OverlayLayout.cornerRect(corner: c, aspect: aspect,
                                                 imageAspect: Float(tex.width) / Float(max(tex.height, 1)),
                                                 size: cornerSizeNow[c])
                var cu = LogoUniforms()
                cu.cx = r.cx; cu.cy = r.cy; cu.hx = r.hx; cu.hy = r.hy
                cu.aspect = aspect
                cu.opacity = 1
                cu.tintAmount = 0
                enc.setVertexBytes(&cu, length: MemoryLayout<LogoUniforms>.stride, index: 0)
                enc.setFragmentBytes(&cu, length: MemoryLayout<LogoUniforms>.stride, index: 0)
                enc.setFragmentTexture(tex, index: 0)
                enc.drawPrimitives(type: .triangleStrip, vertexStart: 0, vertexCount: 4)
            }
        }

        // ---- Pass 3: composite to screen.
        if let drawable, let srp = screenPassDesc {
            srp.colorAttachments[0].loadAction = .clear
            srp.colorAttachments[0].clearColor = MTLClearColor(red: 0, green: 0, blue: 0, alpha: 1)
            if let enc = cb.makeRenderCommandEncoder(descriptor: srp) {
                enc.setViewport(MTLViewport(originX: content.x, originY: content.y,
                                            width: content.width, height: content.height, znear: 0, zfar: 1))
                composite(enc)
                enc.endEncoding()
            }
            cb.present(drawable)
        }

        // Recording: draw the same picture (no toolbar) into the video frame, letterboxed.
        if let recorder = model.recorder, let frame = recordFrame {
            recordPassDesc.colorAttachments[0].texture = frame.texture
            recordPassDesc.colorAttachments[0].loadAction = .clear
            recordPassDesc.colorAttachments[0].storeAction = .store
            recordPassDesc.colorAttachments[0].clearColor = MTLClearColor(red: 0, green: 0, blue: 0, alpha: 1)
            if let enc = cb.makeRenderCommandEncoder(descriptor: recordPassDesc) {
                let tw = Double(frame.width), th = Double(frame.height)
                let sa = content.aspect, ta = tw / th
                let vw = sa > ta ? tw : th * sa
                let vh = sa > ta ? tw / sa : th
                enc.setViewport(MTLViewport(originX: (tw - vw) / 2, originY: (th - vh) / 2,
                                            width: vw, height: vh, znear: 0, zfar: 1))
                composite(enc)
                enc.endEncoding()
                cb.addCompletedHandler { _ in recorder.appendFrame(frame) }
            }
        }

        cb.commit()
        if runFeedbackPass { feedbackIndex = 1 - feedbackIndex }
    }

    // MARK: GPU waveforms

    private struct SignalUniforms {
        var aspect: Float = 0, radius: Float = 0, amplitude: Float = 0, rotation: Float = 0
        var halfWidth: Float = 0, hue0: Float = 0, saturation: Float = 0, alpha: Float = 0
        var p0: Float = 0, p1: Float = 0, p2: Float = 0, p3: Float = 0
        var mode: Int32 = 0, count: Int32 = 0, stride: Int32 = 0, sampleOffset: Int32 = 0
        var closed: Int32 = 0, side: Int32 = 0, pad0: Int32 = 0, pad1: Int32 = 0
    }

    private func drawGpuSignal(_ enc: MTLRenderCommandEncoder, scene: VisualScene,
                               audio: AudioAnalysis.Snapshot, time t: Float, aspect: Float) {
        guard let pipeline = signalPipeline else { return }
        let gpu: Bool
        switch scene.wave {
        case .circle, .twinRings, .line, .verticalLine, .bars, .radialBars, .spiralDots, .lissajous:
            gpu = true
        default:
            gpu = false
        }
        guard gpu else { return }
        signalScratch.withUnsafeMutableBufferPointer { dst in
            spectrum.wave.withUnsafeBufferPointer { w in
                dst.baseAddress!.update(from: w.baseAddress!, count: Spectrum.waveCount)
            }
            spectrum.bands.withUnsafeBufferPointer { b in
                (dst.baseAddress! + Spectrum.waveCount).update(from: b.baseAddress!, count: Spectrum.bandCount)
            }
        }
        let sampleBytes = Self.signalSampleCount * MemoryLayout<Float>.stride
        enc.setRenderPipelineState(pipeline)
        signalScratch.withUnsafeBytes { enc.setVertexBytes($0.baseAddress!, length: sampleBytes, index: 1) }

        let bass = min(audio.bass, 1.4)
        let width = 0.0065 * scene.thickness * (1 + bass * 0.6)
        let alpha = 0.55 + 0.45 * min(1, max(bass, audio.mid))
        let hue0 = scene.baseHue + t * scene.hueSpeed
        let scale = scene.waveScale

        func verts(_ mode: Int32, _ count: Int, _ closed: Bool) -> Int {
            switch mode {
            case 1, 4:
                let segs = closed ? count : count - 1
                return segs > 0 ? segs * 6 : 0
            case 2, 3: return count * 6
            case 5: return count * 24
            default: return 0
            }
        }
        func issue(_ cb: inout SignalUniforms, mode: Int32, count: Int, closed: Bool) {
            let n = verts(mode, count, closed)
            guard n > 0 else { return }
            cb.mode = mode
            cb.count = Int32(count)
            cb.closed = closed ? 1 : 0
            enc.setVertexBytes(&cb, length: MemoryLayout<SignalUniforms>.stride, index: 0)
            enc.drawPrimitives(type: .triangle, vertexStart: 0, vertexCount: n)
        }

        var base = SignalUniforms()
        base.aspect = aspect
        base.hue0 = hue0
        base.saturation = scene.saturation
        base.alpha = alpha
        base.halfWidth = width * 0.5

        switch scene.wave {
        case .circle, .twinRings:
            var cb = base
            cb.radius = scene.centerRadius * scale * (1 + (scene.wave == .circle ? 0.25 : 0.3) * bass)
            cb.amplitude = (scene.wave == .circle ? 0.12 : 0.07) * scale
            cb.rotation = t * (scene.wave == .circle ? 0.2 : 0.5)
            cb.stride = 2
            issue(&cb, mode: 1, count: 256, closed: true)
            if scene.wave == .twinRings {
                cb.radius = max(0.42 * scale, scene.centerRadius * scale + 0.22) * (1 + 0.15 * bass)
                cb.amplitude = 0.1 * scale
                cb.rotation = -t * 0.4
                cb.sampleOffset = 1
                cb.hue0 = hue0 + 0.5 * 0.35
                issue(&cb, mode: 1, count: 256, closed: true)
            }
        case .line:
            var cb = base
            cb.p0 = -0.94 * aspect
            cb.p1 = 1.88 * aspect
            cb.p2 = 0.3 * scale
            cb.stride = 2
            issue(&cb, mode: 1, count: 256, closed: false)
        case .verticalLine:
            for side: Int32 in [-1, 1] {
                var cb = base
                cb.p0 = -0.94
                cb.p1 = 1.88
                cb.p2 = 0.35 * aspect * 0.5
                cb.p3 = 0.22 * scale
                cb.stride = 2
                cb.side = side
                if side > 0 { cb.hue0 = hue0 + 0.5 * 0.35 }
                issue(&cb, mode: 1, count: 256, closed: false)
            }
        case .bars:
            var cb = base
            cb.alpha = alpha * 0.9
            cb.p0 = 1.9 * aspect
            cb.p1 = 1.15 * scale
            issue(&cb, mode: 2, count: 48, closed: false)
        case .radialBars:
            let inner = scene.centerRadius > 0 ? scene.centerRadius + 0.06 * bass : 0
            for side: Int32 in [0, 1] {
                var cb = base
                cb.radius = inner
                cb.p1 = 0.65 * scale
                cb.rotation = t * 0.1
                cb.halfWidth = width * 1.2 * 0.5
                cb.side = side
                issue(&cb, mode: 3, count: 48, closed: false)
            }
        case .lissajous:
            var cb = base
            cb.p0 = 0.5 * scale
            cb.halfWidth = width * 0.8 * 0.5
            issue(&cb, mode: 4, count: (512 - 23) / 2, closed: false)
        case .spiralDots:
            var cb = base
            cb.p0 = scene.centerRadius
            cb.p1 = 0.85 * scale
            cb.p2 = 0.032 * scene.thickness
            cb.rotation = t * 1.2
            issue(&cb, mode: 5, count: 144, closed: false)
        default:
            break
        }
    }

    // MARK: Scenes

    private func updateScene(now: CFTimeInterval, dt: Float, audio: AudioAnalysis.Snapshot) {
        let scenes = VisualScene.all
        var requested = ((settings.sceneIndex % scenes.count) + scenes.count) % scenes.count

        if settings.autoCycle, now - sceneStartTime > max(5, settings.cycleSeconds) {
            requested = settings.nextCycleIndex(after: requested)
            sceneStartTime = now
            settings.sceneIndex = requested // draw(in:) runs on the main thread
        }

        if requested != activeSceneIndex {
            previousScene = activeSceneIndex < 0 ? scenes[requested] : blendedScene()
            currentScene = scenes[requested]
            sceneBlend = activeSceneIndex < 0 ? 1 : 0
            activeSceneIndex = requested
            sceneStartTime = now
            model.currentSceneName = currentScene.name
        }
        sceneBlend = min(1, sceneBlend + dt / 2.5) // 2.5 s crossfade
    }

    private func blendedScene() -> VisualScene {
        if sceneBlend >= 1 { return currentScene }
        let k = sceneBlend * sceneBlend * (3 - 2 * sceneBlend)
        let a = previousScene, b = currentScene
        func mix(_ x: Float, _ y: Float) -> Float { x + (y - x) * k }
        var s = k < 0.5 ? a : b // discrete fields switch at the midpoint
        s.zoom = mix(a.zoom, b.zoom)
        s.zoomBass = mix(a.zoomBass, b.zoomBass)
        s.rotation = mix(a.rotation, b.rotation)
        s.rotationBass = mix(a.rotationBass, b.rotationBass)
        s.warpAmount = mix(a.warpAmount, b.warpAmount)
        s.warpScale = mix(a.warpScale, b.warpScale)
        s.warpSpeed = mix(a.warpSpeed, b.warpSpeed)
        s.decay = mix(a.decay, b.decay)
        s.driftX = mix(a.driftX, b.driftX)
        s.driftY = mix(a.driftY, b.driftY)
        s.hueShift = mix(a.hueShift, b.hueShift)
        s.plasma = mix(a.plasma, b.plasma)
        s.generative = mix(a.generative, b.generative)
        s.chrome = mix(a.chrome, b.chrome)
        s.tunnel = mix(a.tunnel, b.tunnel)
        s.glitch = mix(a.glitch, b.glitch)
        s.vignette = mix(a.vignette, b.vignette)
        s.saturation = mix(a.saturation, b.saturation)
        s.centerRadius = mix(a.centerRadius, b.centerRadius)
        return s
    }
}

// MARK: - Color helper

func hsv(_ h: Float, _ s: Float, _ v: Float) -> (Float, Float, Float) {
    let hh = (h - floor(h)) * 6
    let i = Int(hh) % 6
    let f = hh - floor(hh)
    let p = v * (1 - s), q = v * (1 - s * f), t = v * (1 - s * (1 - f))
    switch i {
    case 0: return (v, t, p)
    case 1: return (q, v, p)
    case 2: return (p, v, t)
    case 3: return (p, q, v)
    case 4: return (t, p, v)
    default: return (v, p, q)
    }
}
