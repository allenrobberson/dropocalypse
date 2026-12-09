// audio_analysis.cpp: see audio_analysis.h. Same rules as the Mac's AudioAnalysis.swift.
//
// Bass is tracked per sample with an IIR filter + envelope follower; nothing waits on an FFT.

#include "audio_analysis.h"

#include <algorithm>

namespace at = audio_tuning;

static constexpr double kPi = 3.14159265358979323846;

// ---------------------------------------------------------------------------------------------
// AudioAnalysis
// ---------------------------------------------------------------------------------------------

AudioAnalysis::AudioAnalysis() {
    for (auto& v : ring_) v.store(0.0f, std::memory_order_relaxed);
}

AudioSnapshot AudioAnalysis::snapshot() const {
    AudioSnapshot s;
    s.beatCount = beatCount_.load(std::memory_order_acquire);
    s.bass = bass_.load(std::memory_order_relaxed);
    s.mid = mid_.load(std::memory_order_relaxed);
    s.treble = treble_.load(std::memory_order_relaxed);
    s.level = level_.load(std::memory_order_relaxed);
    s.beatStrength = beatStrength_.load(std::memory_order_relaxed);
    return s;
}

void AudioAnalysis::copyRecent(float* out, int count) const {
    int end = writeIndex_.load(std::memory_order_acquire);
    int idx = (end - count) & RingMask;
    for (int i = 0; i < count; ++i) {
        out[i] = ring_[idx].load(std::memory_order_relaxed);
        idx = (idx + 1) & RingMask;
    }
}

// ---------------------------------------------------------------------------------------------
// DSP
// ---------------------------------------------------------------------------------------------

Biquad Biquad::lowPass(double cutoff, double sampleRate, double q) {
    Biquad f;
    double w0 = 2 * kPi * cutoff / sampleRate;
    double alpha = std::sin(w0) / (2 * q);
    double cosw = std::cos(w0);
    double a0 = 1 + alpha;
    f.b0 = (float)(((1 - cosw) / 2) / a0);
    f.b1 = (float)((1 - cosw) / a0);
    f.b2 = f.b0;
    f.a1 = (float)((-2 * cosw) / a0);
    f.a2 = (float)((1 - alpha) / a0);
    return f;
}

EnvelopeFollower::EnvelopeFollower(double attackMs, double releaseMs, double sr) {
    attack = (float)(1 - std::exp(-1 / (attackMs * 0.001 * sr)));
    release = (float)(1 - std::exp(-1 / (releaseMs * 0.001 * sr)));
}

AutoGain::AutoGain(double halfLifeSeconds, double sr) {
    decay = (float)std::pow(0.5, 1 / (halfLifeSeconds * sr));
}

FeatureExtractor::FeatureExtractor(double sr)
    : bassLP1_(Biquad::lowPass(at::kBassCutoffHz, sr)), bassLP2_(Biquad::lowPass(at::kBassCutoffHz, sr)),
      midLP1_(Biquad::lowPass(at::kMidCutoffHz, sr)), midLP2_(Biquad::lowPass(at::kMidCutoffHz, sr)),
      bassEnv_(at::kBassAttackMs, at::kBassReleaseMs, sr), midEnv_(at::kMidAttackMs, at::kMidReleaseMs, sr),
      trebleEnv_(at::kTrebleAttackMs, at::kTrebleReleaseMs, sr), levelEnv_(at::kLevelAttackMs, at::kLevelReleaseMs, sr),
      bassAGC_(at::kAutoGainHalfLifeSeconds, sr), midAGC_(at::kAutoGainHalfLifeSeconds, sr),
      trebleAGC_(at::kAutoGainHalfLifeSeconds, sr) {
    averageCoef_ = (float)(1 - std::exp(-1 / (at::kBeatAverageSeconds * sr)));
    refractorySamples_ = (int)(at::kBeatRefractorySeconds * sr);
    samplesSinceBeat_ = refractorySamples_;
}

void FeatureExtractor::process(const float* samples, int count, AudioAnalysis& out) {
    if (count <= 0) return;
    out.pushBlock(samples, count);
    float sens = std::max(at::kMinSensitivity, out.sensitivity.load(std::memory_order_relaxed));
    float floorLevel = at::kNoiseFloor / sens;
    float b = 0, m = 0, t = 0, l = 0;

    for (int i = 0; i < count; ++i) {
        float x = samples[i];
        float low = bassLP2_.process(bassLP1_.process(x));
        float belowMid = midLP2_.process(midLP1_.process(x));
        b = bassEnv_.process(low);
        m = midEnv_.process(belowMid - low);
        t = trebleEnv_.process(x - belowMid);
        l = levelEnv_.process(x);
        bassAGC_.peak = std::max(b, bassAGC_.peak * bassAGC_.decay);
        midAGC_.peak = std::max(m, midAGC_.peak * midAGC_.decay);
        trebleAGC_.peak = std::max(t, trebleAGC_.peak * trebleAGC_.decay);
        bassAverage_ += (b - bassAverage_) * averageCoef_;
    }
    auto flushDenorm = [](Biquad& f) {
        if (std::fabs(f.z1) < 1e-20f) f.z1 = 0;
        if (std::fabs(f.z2) < 1e-20f) f.z2 = 0;
    };
    flushDenorm(bassLP1_); flushDenorm(bassLP2_);
    flushDenorm(midLP1_);  flushDenorm(midLP2_);

    float bn = b / std::max(bassAGC_.peak, floorLevel);
    float mn = m / std::max(midAGC_.peak, floorLevel * at::kMidFloorScale);
    float tn = t / std::max(trebleAGC_.peak, floorLevel * at::kTrebleFloorScale);
    out.publish(bn, mn, tn, std::min(1.0f, l * at::kLevelGain));

    samplesSinceBeat_ += count;
    float threshold = out.beatThreshold.load(std::memory_order_relaxed);
    if (samplesSinceBeat_ >= refractorySamples_ && b > floorLevel &&
        b > bassAverage_ * threshold && b > lastBass_) {
        float strength = std::min(1.0f, std::max(at::kBeatStrengthMin,
                                                 (b / std::max(bassAverage_, 1e-6f) - 1) / at::kBeatStrengthRange));
        out.publishBeat(strength);
        samplesSinceBeat_ = 0;
    }
    lastBass_ = b;
}
