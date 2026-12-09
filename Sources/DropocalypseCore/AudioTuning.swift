// Every number that shapes how Dropocalypse hears music, in one place.
//
// The Windows and Linux apps have the same values in shared/core/audio_tuning.h;
// scripts/check-tuning.py fails CI if the two drift. Changing a value here changes how every
// style reacts, so test with real music afterwards.

public enum AudioTuning {
    // MARK: Frequency bands (two cascaded 2nd-order low-pass filters each, Q = 1/sqrt(2))
    public static let bassCutoffHz: Double = 140    // below this is "bass"
    public static let midCutoffHz: Double = 2500    // bass..this is "mid", above is "treble"
    public static let filterQ: Double = 0.7071

    // MARK: Envelope followers: how fast each band rises (attack) and falls (release)
    public static let bassAttackMs: Double = 1, bassReleaseMs: Double = 110
    public static let midAttackMs: Double = 1, midReleaseMs: Double = 90
    public static let trebleAttackMs: Double = 0.5, trebleReleaseMs: Double = 70
    public static let levelAttackMs: Double = 2, levelReleaseMs: Double = 200

    // MARK: Automatic gain: each band is divided by its recent peak, which halves every few seconds
    public static let autoGainHalfLifeSeconds: Double = 3
    public static let autoGainInitialPeak: Float = 0.02

    // MARK: Noise floor: below this level things stay calm. Divided by the Sensitivity setting
    public static let noiseFloor: Float = 0.004
    public static let midFloorScale: Float = 0.6      // mid and treble are quieter, so lower floors
    public static let trebleFloorScale: Float = 0.4
    public static let minSensitivity: Float = 0.05    // guards the division above
    public static let levelGain: Float = 2            // overall level is doubled, then capped at 1

    // MARK: Beat detection: bass jumps well above its recent average and is still rising
    public static let beatAverageSeconds: Double = 0.6     // length of the running bass average
    public static let beatRefractorySeconds: Double = 0.14 // at most ~7 beats a second
    public static let beatStrengthMin: Float = 0.25
    public static let beatStrengthRange: Float = 1.5       // bass at (1 + this) x average = full

    // MARK: User settings: defaults and slider ranges (toolbar, phone remote, saved settings)
    public static let defaultSensitivity: Double = 1.0
    public static let sensitivityRange: ClosedRange<Double> = 0.2...4.0
    public static let defaultBeatThreshold: Double = 1.35
    public static let beatThresholdRange: ClosedRange<Double> = 1.1...2.2

    // MARK: Sample ring the visuals read waveforms from
    public static let ringSize = 4096 // must be a power of two
}
