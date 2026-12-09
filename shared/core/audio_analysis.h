// audio_analysis.h: real-time bass / mid / treble and beat detection, shared by the Windows and
// Linux apps. Platform capture code (WASAPI, PulseAudio) feeds samples to FeatureExtractor on the
// audio thread; the renderer reads AudioAnalysis from the render thread. Nothing here touches the
// operating system, so it can be unit tested on its own (shared/core/tests).
#pragma once

#include "audio_tuning.h"

#include <atomic>
#include <cmath>

// ---------------------------------------------------------------------------------------------
// Shared state between the audio thread (single writer) and the render thread (reader).
// ---------------------------------------------------------------------------------------------

struct AudioSnapshot {
    float bass = 0;        // normalized 0..~1.5, instant attack
    float mid = 0;
    float treble = 0;
    float level = 0;       // 0..1
    int beatCount = 0;     // increments on every detected beat
    float beatStrength = 0;
};

class AudioAnalysis {
public:
    static constexpr int RingSize = audio_tuning::kRingSize; // power of two
    static constexpr int RingMask = RingSize - 1;

    AudioAnalysis();

    // Settings written by the UI, read by the audio thread.
    std::atomic<float> sensitivity{audio_tuning::kDefaultSensitivity};
    std::atomic<float> beatThreshold{audio_tuning::kDefaultBeatThreshold};

    // Reader API.
    AudioSnapshot snapshot() const;
    void copyRecent(float* out, int count) const;

    // Writer API (audio thread).
    void push(float s) {
        int i = writeIndex_.load(std::memory_order_relaxed);
        ring_[i].store(s, std::memory_order_relaxed);
        writeIndex_.store((i + 1) & RingMask, std::memory_order_release);
    }
    void pushBlock(const float* samples, int count) {
        if (count <= 0) return;
        int i = writeIndex_.load(std::memory_order_relaxed);
        for (int k = 0; k < count; ++k) {
            ring_[i].store(samples[k], std::memory_order_relaxed);
            i = (i + 1) & RingMask;
        }
        writeIndex_.store(i, std::memory_order_release);
    }
    void publish(float bass, float mid, float treble, float level) {
        bass_.store(bass, std::memory_order_relaxed);
        mid_.store(mid, std::memory_order_relaxed);
        treble_.store(treble, std::memory_order_relaxed);
        level_.store(level, std::memory_order_relaxed);
    }
    void publishBeat(float strength) {
        beatStrength_.store(strength, std::memory_order_relaxed);
        beatCount_.fetch_add(1, std::memory_order_release);
    }

private:
    std::atomic<float> ring_[RingSize];
    std::atomic<int> writeIndex_{0};
    std::atomic<float> bass_{0}, mid_{0}, treble_{0}, level_{0}, beatStrength_{0};
    std::atomic<int> beatCount_{0};
};

// ---------------------------------------------------------------------------------------------
// DSP building blocks (identical in behavior to the macOS version).
// ---------------------------------------------------------------------------------------------

struct Biquad {
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    static Biquad lowPass(double cutoff, double sampleRate, double q = audio_tuning::kFilterQ);
    float process(float x) {
        float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
};

struct EnvelopeFollower {
    float env = 0, attack = 1, release = 1;
    EnvelopeFollower() = default;
    EnvelopeFollower(double attackMs, double releaseMs, double sampleRate);
    float process(float x) {
        float r = std::fabs(x);
        env += (r - env) * (r > env ? attack : release);
        return env;
    }
};

struct AutoGain {
    float peak = audio_tuning::kAutoGainInitialPeak, decay = 0.9999f;
    AutoGain() = default;
    AutoGain(double halfLifeSeconds, double sampleRate);
    float normalize(float env, float floorLevel) {
        peak = std::fmax(env, peak * decay);
        return env / std::fmax(peak, floorLevel);
    }
};

/// Per-sample feature extractor; runs on the audio thread and never allocates.
class FeatureExtractor {
public:
    explicit FeatureExtractor(double sampleRate);
    void process(const float* samples, int count, AudioAnalysis& out);

private:
    Biquad bassLP1_, bassLP2_, midLP1_, midLP2_;
    EnvelopeFollower bassEnv_, midEnv_, trebleEnv_, levelEnv_;
    AutoGain bassAGC_, midAGC_, trebleAGC_;
    float bassAverage_ = 0, averageCoef_ = 0, lastBass_ = 0;
    int samplesSinceBeat_ = 0, refractorySamples_ = 0;
};
