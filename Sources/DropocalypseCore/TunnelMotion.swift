import Foundation

/// The Contour Tunnel style's running state (how far it has flown, how far it has twisted,
/// transient kicks). Mirrors shared/core/tunnel_motion.h, which the Windows and Linux apps use.
///
/// The style is driven by everything except the bass: mids and highs set the cruising speed and
/// twist rate, and a sudden jump in mids/highs (a snare, clap, hi-hat roll, vocal hit) is a
/// "transient" that kicks the speed and twist and, every few hits, steps the band colors.
/// The bass is deliberately not an input, so kicks and sub-bass never move it.
public struct TunnelMotion {
    /// Forward distance, in bands (the shader adds it to each pixel's depth).
    public private(set) var travel: Float = 0
    /// Radians the whole tunnel has turned.
    public private(set) var twist: Float = 0
    /// Transient envelope: 1 on a hit, fading over about 0.2 s.
    public private(set) var hit: Float = 0
    /// Palette step; the shader uses floor(color), +0.25 per transient.
    public private(set) var color: Float = 0
    /// Transients so far.
    public private(set) var hits = 0
    private var slow: Float = 0
    private var cooldown: Float = 0

    public static let transientRise: Float = 0.2   // jump above the recent average that counts
    public static let transientGap: Float = 0.12   // shortest time between two transients (s)

    public init() {}

    public mutating func update(dt: Float, mid: Float, treble: Float) {
        guard dt > 0 else { return }
        let dt = min(dt, 0.1)
        let mid = min(max(mid, 0), 1.5)
        let treble = min(max(treble, 0), 1.5)

        let mt = mid * 0.6 + treble * 0.4
        let rise = mt - slow
        // The baseline catches up with a rise in ~0.1 s and lets go slowly, so a held loud
        // passage is one transient but each new snare or clap after a dip is another.
        let rate = (mt > slow ? 20 : 3) * dt
        slow += (mt - slow) * min(rate, 1)
        cooldown -= dt
        if rise > Self.transientRise, cooldown <= 0 {
            hit = 1
            color += 0.25
            if color >= 6 { color -= 6 }
            cooldown = Self.transientGap
            hits += 1
        }
        hit *= exp(-dt * 5)

        // Always moving and always turning, even in silence; mids/highs and transients push harder.
        travel += dt * (0.5 + mid * 0.9 + treble * 0.6 + hit * 1.8)
        twist += dt * (0.28 + mid * 0.25 + treble * 0.55 + hit * 2.2)
        // Keep the numbers small so the shader's float math stays precise over a long set.
        if travel > 2048 { travel -= 2048 }
        if twist > 6.2831853 { twist -= 6.2831853 }
    }
}
