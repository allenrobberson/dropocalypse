// audio_tuning.h: every number that shapes how Dropocalypse hears music, in one place.
//
// Shared by the Windows and Linux apps. The Mac app has the same values in
// Sources/DropocalypseCore/AudioTuning.swift; scripts/check-tuning.py fails CI if the two drift.
// Changing a value here changes how every style reacts, so test with real music afterwards.
#pragma once

namespace audio_tuning {

// ---- Frequency bands (two cascaded 2nd-order low-pass filters each, Q = 1/sqrt(2)).
constexpr double kBassCutoffHz = 140;   // below this is "bass"
constexpr double kMidCutoffHz = 2500;   // bass..this is "mid", above is "treble"
constexpr double kFilterQ = 0.7071;

// ---- Envelope followers: how fast each band rises (attack) and falls (release).
constexpr double kBassAttackMs = 1, kBassReleaseMs = 110;
constexpr double kMidAttackMs = 1, kMidReleaseMs = 90;
constexpr double kTrebleAttackMs = 0.5, kTrebleReleaseMs = 70;
constexpr double kLevelAttackMs = 2, kLevelReleaseMs = 200;

// ---- Automatic gain: each band is divided by its recent peak, which halves every few seconds.
constexpr double kAutoGainHalfLifeSeconds = 3;
constexpr float kAutoGainInitialPeak = 0.02f;

// ---- Noise floor: below this level things stay calm. Divided by the Sensitivity setting.
constexpr float kNoiseFloor = 0.004f;
constexpr float kMidFloorScale = 0.6f;     // mid and treble are quieter, so their floor is lower
constexpr float kTrebleFloorScale = 0.4f;
constexpr float kMinSensitivity = 0.05f;   // guards the division above
constexpr float kLevelGain = 2;            // overall level is doubled, then capped at 1

// ---- Beat detection: bass jumps well above its recent average and is still rising.
constexpr double kBeatAverageSeconds = 0.6;  // length of the running bass average
constexpr double kBeatRefractorySeconds = 0.14; // at most ~7 beats a second
constexpr float kBeatStrengthMin = 0.25f;
constexpr float kBeatStrengthRange = 1.5f;   // bass at (1 + this) x average = full strength

// ---- User settings: defaults and slider ranges (toolbar, phone remote and settings file).
constexpr float kDefaultSensitivity = 1.0f;
constexpr float kSensitivitySliderMin = 0.2f, kSensitivitySliderMax = 4.0f;
constexpr float kDefaultBeatThreshold = 1.35f;
constexpr float kBeatThresholdSliderMin = 1.1f, kBeatThresholdSliderMax = 2.2f;

// ---- Sample ring the visuals read waveforms from.
constexpr int kRingSize = 4096; // must be a power of two

}  // namespace audio_tuning
