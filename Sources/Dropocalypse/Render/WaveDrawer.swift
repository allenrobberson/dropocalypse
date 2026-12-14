import Metal
import Foundation

/// Writes colored triangles straight into a shared Metal buffer. Coordinates are in
/// "height units": y runs −1…1 and x runs −aspect…aspect, so circles stay round.
struct GeometryBuilder {
    private let ptr: UnsafeMutablePointer<GeomVertex>
    private let capacity: Int
    let aspect: Float
    private let invAspect: Float
    private(set) var count = 0

    /// `start` is the first vertex slot this builder may write; `capacity` is how many it may use.
    init(buffer: MTLBuffer, start: Int = 0, capacity: Int, aspect: Float) {
        let base = buffer.contents().bindMemory(to: GeomVertex.self, capacity: start + capacity)
        ptr = base + start
        self.capacity = capacity
        self.aspect = aspect
        self.invAspect = 1 / aspect
    }

    // Unit-circle points for every dot size up to `maxTableSegments`, built once, so drawing a
    // dot needs no sin/cos. Point i of an n-segment circle is at angle i/n·2π, computed with the
    // same arithmetic the per-dot trig used, so the shapes are unchanged.
    private static let maxTableSegments = 64
    /// Where each segment count's points start in `unitTable` (point i of n is at unitBase[n] + i).
    private static let unitBase: [Int] = {
        var base = [Int](repeating: 0, count: maxTableSegments + 1)
        var next = 0
        for n in 1...maxTableSegments { base[n] = next - 1; next += n } // stores i = 1…n
        return base
    }()
    /// Allocated once for the life of the app, read through a raw pointer in the hot loops.
    private static let unitTable: UnsafePointer<SIMD2<Float>> = {
        let total = maxTableSegments * (maxTableSegments + 1) / 2
        let table = UnsafeMutablePointer<SIMD2<Float>>.allocate(capacity: total)
        var k = 0
        for n in 1...maxTableSegments {
            for i in 1...n {
                let a = Float(i) / Float(n) * 2 * .pi
                table[k] = SIMD2(cos(a), sin(a))
                k += 1
            }
        }
        return UnsafePointer(table)
    }()

    /// Point i (1…n) on an n-segment unit circle. `base` comes from `unitBase` (Int.min = not in the table).
    @inline(__always) private static func rimPoint(_ i: Int, of n: Int, base: Int,
                                                   table: UnsafePointer<SIMD2<Float>>) -> SIMD2<Float> {
        if base != Int.min { return table[base + i] }
        let a = Float(i) / Float(n) * 2 * .pi
        return SIMD2(cos(a), sin(a))
    }

    @inline(__always) private static func tableBase(_ n: Int) -> Int {
        n >= 1 && n <= maxTableSegments ? unitBase[n] : Int.min
    }

    typealias RGBA = (Float, Float, Float, Float)

    @inline(__always) private mutating func v(_ x: Float, _ y: Float, _ c: RGBA) {
        ptr[count] = GeomVertex(x: x * invAspect, y: y, r: c.0, g: c.1, b: c.2, a: c.3)
        count += 1
    }

    mutating func triangle(_ a: SIMD2<Float>, _ b: SIMD2<Float>, _ c: SIMD2<Float>, _ col: RGBA) {
        guard count + 3 <= capacity else { return }
        v(a.x, a.y, col); v(b.x, b.y, col); v(c.x, c.y, col)
    }

    /// Triangle with a separate color per corner (for gradients and soft edges).
    mutating func triangle(_ a: SIMD2<Float>, _ ca: RGBA, _ b: SIMD2<Float>, _ cb: RGBA, _ c: SIMD2<Float>, _ cc: RGBA) {
        guard count + 3 <= capacity else { return }
        v(a.x, a.y, ca); v(b.x, b.y, cb); v(c.x, c.y, cc)
    }

    /// Quad with per-corner colors, corners in order a-b-c-d around the edge.
    mutating func quad(_ a: SIMD2<Float>, _ ca: RGBA, _ b: SIMD2<Float>, _ cb: RGBA,
                       _ c: SIMD2<Float>, _ cc: RGBA, _ d: SIMD2<Float>, _ cd: RGBA) {
        triangle(a, ca, b, cb, c, cc)
        triangle(a, ca, c, cc, d, cd)
    }

    /// Disc that fades from `col` in the middle to transparent at the rim.
    mutating func softDot(_ center: SIMD2<Float>, radius: Float, _ col: RGBA, segments: Int = 16) {
        let rim: RGBA = (col.0, col.1, col.2, 0)
        guard segments > 0 else { return }
        let base = Self.tableBase(segments), table = Self.unitTable
        var prev = center + SIMD2(radius, 0)
        for i in 1...segments {
            let p = center + Self.rimPoint(i, of: segments, base: base, table: table) * radius
            triangle(center, col, prev, rim, p, rim)
            prev = p
        }
    }

    /// Cheap 4-sided dot for large particle counts.
    mutating func spark(_ c: SIMD2<Float>, radius r: Float, _ col: RGBA) {
        quad(c + SIMD2(r, 0), c + SIMD2(0, r), c + SIMD2(-r, 0), c + SIMD2(0, -r), col)
    }

    mutating func quad(_ a: SIMD2<Float>, _ b: SIMD2<Float>, _ c: SIMD2<Float>, _ d: SIMD2<Float>, _ col: RGBA) {
        triangle(a, b, c, col)
        triangle(a, c, d, col)
    }

    mutating func line(_ a: SIMD2<Float>, _ b: SIMD2<Float>, width: Float, _ col: RGBA) {
        let d = b - a
        let len = max((d.x * d.x + d.y * d.y).squareRoot(), 1e-6)
        let n = SIMD2<Float>(-d.y / len, d.x / len) * (width * 0.5)
        quad(a + n, b + n, b - n, a - n, col)
    }

    mutating func rect(x0: Float, y0: Float, x1: Float, y1: Float, _ col: RGBA) {
        quad(SIMD2(x0, y0), SIMD2(x1, y0), SIMD2(x1, y1), SIMD2(x0, y1), col)
    }

    mutating func dot(_ center: SIMD2<Float>, radius: Float, _ col: RGBA) {
        let segments = 8
        let base = Self.tableBase(segments), table = Self.unitTable
        var prev = center + SIMD2(radius, 0)
        for i in 1...segments {
            let p = center + Self.rimPoint(i, of: segments, base: base, table: table) * radius
            triangle(center, prev, p, col)
            prev = p
        }
    }

    mutating func polyline(_ points: [SIMD2<Float>], closed: Bool, width: Float, color: (Int) -> RGBA) {
        guard points.count > 1 else { return }
        for i in 0..<(points.count - 1) {
            line(points[i], points[i + 1], width: width, color(i))
        }
        if closed, let first = points.first, let last = points.last {
            line(last, first, width: width, color(points.count - 1))
        }
    }
}

/// Draws the foreground shape for each scene's wave style.
enum WaveDrawer {
    /// `g` is blended additively (glowing light); `over` is drawn first with normal alpha blending,
    /// for solid shapes that need to hide what's behind them.
    static func draw(scene: VisualScene, audio: AudioAnalysis.Snapshot, spectrum: Spectrum,
                     time t: Float, dt: Float, logoCenter: SIMD2<Float>, logoRadius: Float, fx: StyleFX,
                     into g: inout GeometryBuilder, over: inout GeometryBuilder) {
        fx.begin(beatCount: audio.beatCount, beatStrength: audio.beatStrength)
        // These styles are expanded on the GPU in vs_signal or drawn directly by shaders/projectM.
        switch scene.wave {
        case .circle, .twinRings, .line, .verticalLine, .bars, .radialBars, .spiralDots, .lissajous,
             .liquidChrome, .kineticText, .contourTunnel, .milkdrop:
            return
        default:
            break
        }

        let bass = min(audio.bass, 1.4)
        let alpha = 0.55 + 0.45 * min(1, max(bass, audio.mid))
        let hue0 = scene.baseHue + t * scene.hueSpeed
        let frame = FXFrame(scene: scene, audio: audio, bands: spectrum.bands, wave: spectrum.wave,
                            t: t, dt: dt, aspect: g.aspect, logoCenter: logoCenter, logoRadius: logoRadius,
                            color: { frac, boost in
                                let c = hsv(hue0 + frac * 0.35, scene.saturation, 1)
                                return (c.0, c.1, c.2, min(1, alpha * boost))
                            })

        switch scene.wave {
        case .bassRing: fx.bassRing(frame, &g)
        case .neonEqualizer: fx.neonEqualizer(frame, &g)
        case .pulsarRidges: fx.pulsarRidges(frame, &over)
        case .outrunGrid: fx.outrunGrid(frame, &g, &over)
        case .hyperspace: fx.hyperspace(frame, &g)
        case .particleStorm: fx.particleStorm(frame, &g)
        case .lightning: fx.lightning(frame, &g)
        case .digitalRain: fx.digitalRain(frame, &g)
        case .lavaLamp: fx.lavaLamp(frame, &g)
        case .inferno: fx.inferno(frame, &g)
        case .mirrorEqualizer: fx.mirrorEqualizer(frame, &g)
        case .ledMeter: fx.ledMeter(frame, &g)
        case .rainbowPeaks: fx.rainbowPeaks(frame, &g)
        case .tesseract: fx.tesseract(frame, &g)
        case .fullKaleidoscope: fx.fullKaleidoscope(frame, &g)
        case .mainStage: fx.mainStage(frame, &g, &over)
        case .monstercatBars: fx.monstercatBars(frame, &over)
        case .lofiChill: fx.lofiChill(frame, &g, &over)
        case .glitchVHS: fx.glitchVHS(frame, &g)
        default: break
        }
    }
}
