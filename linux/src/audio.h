// Dropocalypse for Linux - audio capture (PulseAudio).
// The analysis itself (AudioAnalysis, FeatureExtractor) is shared: shared/core/audio_analysis.h.
#pragma once

#include "audio_analysis.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// ---------------------------------------------------------------------------------------------
// PulseAudio capture (works with PipeWire through pipewire-pulse).
// ---------------------------------------------------------------------------------------------

struct AudioSource {
    std::wstring id;      // empty = system default
    std::wstring name;
    bool loopback = false; // true = capture what an output device is playing
    std::string key() const; // "loop:<id>" or "mic:<id>" - stored in settings
};

class AudioCapture {
public:
    AudioCapture();
    ~AudioCapture();

    AudioAnalysis analysis;

    static std::vector<AudioSource> listSources();

    /// key: "loop:" (default output, i.e. what the PC is playing), "mic:" (default mic),
    /// or "loop:<device id>" / "mic:<device id>".
    void start(const std::string& key);
    void stop();

    bool isRunning() const { return running_.load(); }

    /// Recording: while set, every captured block is also passed on as interleaved stereo float
    /// samples (frames, sample rate). Called on the audio thread.
    void setRecordSink(std::function<void(const float*, uint32_t, uint32_t)> sink) {
        std::lock_guard<std::mutex> lock(recordMutex_);
        recordSink_ = std::move(sink);
        recordActive_ = (bool)recordSink_;
    }
    std::atomic<int> sampleRate{48000};
    std::wstring status() const;

private:
    void run(std::wstring id, bool loopback);
    void setStatus(const std::wstring& s);

    std::mutex recordMutex_;
    std::function<void(const float*, uint32_t, uint32_t)> recordSink_;
    std::atomic<bool> recordActive_{false};

    std::thread thread_;
    std::atomic<bool> stopRequested_{false};
    std::atomic<bool> running_{false};
    mutable std::mutex statusMutex_;
    std::wstring status_ = L"Starting audio…";
};

std::wstring widen(const std::string& s);
std::string narrow(const std::wstring& s);
