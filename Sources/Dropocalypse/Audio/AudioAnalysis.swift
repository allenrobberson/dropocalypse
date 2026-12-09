import DropocalypseCore
import DropoRemote
import Foundation

/// Shared state between the real-time audio thread (writer) and the render thread (reader).
///
/// Everything here is plain memory with single-writer semantics so the audio thread never
/// takes a lock or allocates. Word-sized loads/stores are atomic on Apple hardware, and the
/// visualizer tolerates reading a value that is one audio block old.
final class AudioAnalysis: @unchecked Sendable {
    static let ringSize = AudioTuning.ringSize // must be a power of two
    private static let ringMask = ringSize - 1

    // Raw mono samples for waveform + spectrum drawing.
    let ring: UnsafeMutablePointer<Float>
    private let writeIndex: UnsafeMutablePointer<Int>

    // Published features.
    private let features: UnsafeMutablePointer<Float>
    private let beatCounter: UnsafeMutablePointer<Int>

    // Settings written by the UI, read by the audio thread.
    private let settings: UnsafeMutablePointer<Float>

    private enum F: Int, CaseIterable { case bass, bassNorm, mid, midNorm, treble, trebleNorm, level, beatStrength }
    private enum S: Int, CaseIterable { case sensitivity, beatThreshold }

    init() {
        ring = .allocate(capacity: Self.ringSize)
        ring.initialize(repeating: 0, count: Self.ringSize)
        writeIndex = .allocate(capacity: 1)
        writeIndex.initialize(to: 0)
        features = .allocate(capacity: F.allCases.count)
        features.initialize(repeating: 0, count: F.allCases.count)
        beatCounter = .allocate(capacity: 1)
        beatCounter.initialize(to: 0)
        settings = .allocate(capacity: S.allCases.count)
        settings.initialize(repeating: 1, count: S.allCases.count)
        settings[S.sensitivity.rawValue] = Float(AudioTuning.defaultSensitivity)
        settings[S.beatThreshold.rawValue] = Float(AudioTuning.defaultBeatThreshold)
    }

    deinit {
        ring.deallocate(); writeIndex.deallocate(); features.deallocate()
        beatCounter.deallocate(); settings.deallocate()
    }

    // MARK: Settings (UI thread)

    var sensitivity: Float {
        get { settings[S.sensitivity.rawValue] }
        set { settings[S.sensitivity.rawValue] = max(AudioTuning.minSensitivity, newValue) }
    }

    /// How far above its recent average the bass must jump to count as a beat (1.1 – 2.0).
    var beatThreshold: Float {
        get { settings[S.beatThreshold.rawValue] }
        set { settings[S.beatThreshold.rawValue] = newValue }
    }

    // MARK: Reader API (render thread)

    struct Snapshot {
        var bass: Float = 0        // normalized 0…~1.5, instant attack
        var mid: Float = 0
        var treble: Float = 0
        var level: Float = 0       // raw RMS-ish level, 0…1
        var beatCount: Int = 0     // increments on every detected beat
        var beatStrength: Float = 0
    }

    func snapshot() -> Snapshot {
        let count = beatCounter.pointee
        rt_fence_acquire()
        return Snapshot(bass: features[F.bassNorm.rawValue],
                        mid: features[F.midNorm.rawValue],
                        treble: features[F.trebleNorm.rawValue],
                        level: features[F.level.rawValue],
                        beatCount: count,
                        beatStrength: features[F.beatStrength.rawValue])
    }

    /// Copies the most recent `count` samples (oldest first) into `out`.
    func copyRecentSamples(into out: UnsafeMutablePointer<Float>, count: Int) {
        let n = min(count, Self.ringSize)
        guard n > 0 else { return }
        let end = writeIndex.pointee
        rt_fence_acquire()
        let start = (end - n) & Self.ringMask
        let first = min(n, Self.ringSize - start)
        out.update(from: ring + start, count: first)
        if n > first {
            (out + first).update(from: ring, count: n - first)
        }
    }

    // MARK: Writer API (audio thread)

    @inline(__always) func push(samples: UnsafePointer<Float>, count: Int) {
        guard count > 0 else { return }
        let src: UnsafePointer<Float>
        let n: Int
        if count >= Self.ringSize {
            src = samples + (count - Self.ringSize)
            n = Self.ringSize
        } else {
            src = samples
            n = count
        }
        let start = writeIndex.pointee
        let first = min(n, Self.ringSize - start)
        (ring + start).update(from: src, count: first)
        if n > first {
            ring.update(from: src + first, count: n - first)
        }
        rt_fence_release()
        writeIndex.pointee = (start + n) & Self.ringMask
    }

    @inline(__always) func publish(bass: Float, bassNorm: Float, mid: Float, midNorm: Float,
                                   treble: Float, trebleNorm: Float, level: Float) {
        features[F.bass.rawValue] = bass
        features[F.bassNorm.rawValue] = bassNorm
        features[F.mid.rawValue] = mid
        features[F.midNorm.rawValue] = midNorm
        features[F.treble.rawValue] = treble
        features[F.trebleNorm.rawValue] = trebleNorm
        features[F.level.rawValue] = level
        rt_fence_release()
    }

    @inline(__always) func publishBeat(strength: Float) {
        features[F.beatStrength.rawValue] = strength
        rt_fence_release()
        beatCounter.pointee &+= 1
    }
}

// MARK: - DSP building blocks

/// RBJ cookbook biquad (transposed direct form II).
struct Biquad {
    private var b0: Float = 1, b1: Float = 0, b2: Float = 0, a1: Float = 0, a2: Float = 0
    private var z1: Float = 0, z2: Float = 0

    static func lowPass(cutoff: Double, sampleRate: Double, q: Double = AudioTuning.filterQ) -> Biquad {
        var f = Biquad()
        let w0 = 2 * Double.pi * cutoff / sampleRate
        let alpha = sin(w0) / (2 * q)
        let cosw = cos(w0)
        let a0 = 1 + alpha
        f.b0 = Float(((1 - cosw) / 2) / a0)
        f.b1 = Float((1 - cosw) / a0)
        f.b2 = f.b0
        f.a1 = Float((-2 * cosw) / a0)
        f.a2 = Float((1 - alpha) / a0)
        return f
    }

    @inline(__always) mutating func process(_ x: Float) -> Float {
        let y = b0 * x + z1
        z1 = b1 * x - a1 * y + z2
        z2 = b2 * x - a2 * y
        return y
    }

    @inline(__always) mutating func flushDenormals() {
        if abs(z1) < 1e-20 { z1 = 0 }
        if abs(z2) < 1e-20 { z2 = 0 }
    }
}

/// Peak envelope follower with near-instant attack and a smooth release.
struct EnvelopeFollower {
    private var env: Float = 0
    private let attack: Float
    private let release: Float

    init(attackMs: Double, releaseMs: Double, sampleRate: Double) {
        attack = Float(1 - exp(-1 / (attackMs * 0.001 * sampleRate)))
        release = Float(1 - exp(-1 / (releaseMs * 0.001 * sampleRate)))
    }

    @inline(__always) mutating func process(_ x: Float) -> Float {
        let r = abs(x)
        env += (r - env) * (r > env ? attack : release)
        return env
    }

    var value: Float { env }
}

/// Slow automatic gain control so quiet rooms and loud line-ins both drive the full range.
struct AutoGain {
    private var peak: Float = AudioTuning.autoGainInitialPeak
    private let decay: Float

    init(halfLifeSeconds: Double, sampleRate: Double) {
        decay = Float(pow(0.5, 1 / (halfLifeSeconds * sampleRate)))
    }

    @inline(__always) mutating func track(_ env: Float) {
        peak = max(env, peak * decay)
    }

    @inline(__always) func value(for env: Float, floor: Float) -> Float {
        env / max(peak, floor)
    }
}

/// Per-sample feature extractor that runs entirely on the audio thread. No allocations.
///
/// Bass is isolated with a 4th-order low-pass at ~140 Hz and tracked with a sample-accurate
/// envelope follower, so a kick drum shows up in the published value within a few
/// milliseconds instead of waiting for an FFT window to fill.
struct FeatureExtractor {
    private var bassLP1: Biquad, bassLP2: Biquad
    private var midLP1: Biquad, midLP2: Biquad
    private var bassEnv: EnvelopeFollower
    private var midEnv: EnvelopeFollower
    private var trebleEnv: EnvelopeFollower
    private var levelEnv: EnvelopeFollower
    private var bassAGC: AutoGain, midAGC: AutoGain, trebleAGC: AutoGain

    // Beat detection state (evaluated once per audio block).
    private var bassAverage: Float = 0
    private let averageCoef: Float
    private var lastBass: Float = 0
    private var samplesSinceBeat: Int = 0
    private let refractorySamples: Int
    private let sampleRate: Double

    init(sampleRate: Double) {
        self.sampleRate = sampleRate
        typealias T = AudioTuning
        bassLP1 = .lowPass(cutoff: T.bassCutoffHz, sampleRate: sampleRate)
        bassLP2 = .lowPass(cutoff: T.bassCutoffHz, sampleRate: sampleRate)
        midLP1 = .lowPass(cutoff: T.midCutoffHz, sampleRate: sampleRate)
        midLP2 = .lowPass(cutoff: T.midCutoffHz, sampleRate: sampleRate)
        bassEnv = EnvelopeFollower(attackMs: T.bassAttackMs, releaseMs: T.bassReleaseMs, sampleRate: sampleRate)
        midEnv = EnvelopeFollower(attackMs: T.midAttackMs, releaseMs: T.midReleaseMs, sampleRate: sampleRate)
        trebleEnv = EnvelopeFollower(attackMs: T.trebleAttackMs, releaseMs: T.trebleReleaseMs, sampleRate: sampleRate)
        levelEnv = EnvelopeFollower(attackMs: T.levelAttackMs, releaseMs: T.levelReleaseMs, sampleRate: sampleRate)
        bassAGC = AutoGain(halfLifeSeconds: T.autoGainHalfLifeSeconds, sampleRate: sampleRate)
        midAGC = AutoGain(halfLifeSeconds: T.autoGainHalfLifeSeconds, sampleRate: sampleRate)
        trebleAGC = AutoGain(halfLifeSeconds: T.autoGainHalfLifeSeconds, sampleRate: sampleRate)
        averageCoef = Float(1 - exp(-1 / (T.beatAverageSeconds * sampleRate))) // running bass average
        refractorySamples = Int(T.beatRefractorySeconds * sampleRate)            // max ~7 beats/sec
        samplesSinceBeat = refractorySamples
    }

    /// Processes one block of mono samples and publishes features.
    mutating func process(_ samples: UnsafePointer<Float>, count: Int, into out: AudioAnalysis) {
        guard count > 0 else { return }
        out.push(samples: samples, count: count)

        let sens = out.sensitivity
        let floor = AudioTuning.noiseFloor / sens // noise floor: below this, things stay calm
        var b: Float = 0, m: Float = 0, t: Float = 0, l: Float = 0

        for i in 0..<count {
            let x = samples[i]
            let low = bassLP2.process(bassLP1.process(x))
            let belowMid = midLP2.process(midLP1.process(x))
            let midBand = belowMid - low
            let highBand = x - belowMid

            b = bassEnv.process(low)
            m = midEnv.process(midBand)
            t = trebleEnv.process(highBand)
            l = levelEnv.process(x)

            bassAGC.track(b)
            midAGC.track(m)
            trebleAGC.track(t)

            // Running average for beat detection, per sample so it is block-size independent.
            bassAverage += (b - bassAverage) * averageCoef
        }
        bassLP1.flushDenormals(); bassLP2.flushDenormals()
        midLP1.flushDenormals(); midLP2.flushDenormals()

        let bn = bassAGC.value(for: b, floor: floor)
        let mn = midAGC.value(for: m, floor: floor * AudioTuning.midFloorScale)
        let tn = trebleAGC.value(for: t, floor: floor * AudioTuning.trebleFloorScale)

        out.publish(bass: b, bassNorm: bn, mid: m, midNorm: mn, treble: t, trebleNorm: tn,
                    level: min(1, l * AudioTuning.levelGain))

        // Onset detection: bass jumps well above its recent average and is still rising.
        samplesSinceBeat += count
        let threshold = out.beatThreshold
        if samplesSinceBeat >= refractorySamples,
           b > floor,
           b > bassAverage * threshold,
           b > lastBass {
            let strength = min(1, max(AudioTuning.beatStrengthMin,
                                     (b / max(bassAverage, 1e-6) - 1) / AudioTuning.beatStrengthRange))
            out.publishBeat(strength: strength)
            samplesSinceBeat = 0
        }
        lastBass = b
    }
}
