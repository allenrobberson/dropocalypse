// Unit tests for shared/core: audio analysis, keyboard shortcuts, logging.
// Built and run by the Windows (ctest) and Linux (CI step) builds.

#include "audio_analysis.h"
#include "key_bindings.h"
#include "log.h"
#include "tunnel_motion.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <vector>

static int gFailures = 0;

#define CHECK(cond)                                                                                          \
    do {                                                                                                     \
        if (!(cond)) {                                                                                       \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                            \
            ++gFailures;                                                                                     \
        }                                                                                                    \
    } while (0)

static constexpr double kPi = 3.14159265358979323846;

// ---- Audio analysis ---------------------------------------------------------------------------

/// Feeds `seconds` of a signal through a fresh extractor in 10 ms blocks. Returns the number of
/// beats and the shortest gap between two beats (in blocks).
struct RunResult {
    int beats = 0;
    int shortestGapBlocks = 1 << 30;
    AudioSnapshot last;
};

template <typename Signal>
static RunResult run(double sampleRate, double seconds, Signal signal, float sensitivity = 1,
                     float threshold = audio_tuning::kDefaultBeatThreshold) {
    AudioAnalysis analysis;
    analysis.sensitivity = sensitivity;
    analysis.beatThreshold = threshold;
    FeatureExtractor fx(sampleRate);
    const int block = (int)(sampleRate / 100);
    std::vector<float> buf(block);
    RunResult r;
    long n = 0;
    int lastBeatBlock = -1, beatCount = 0;
    const int blocks = (int)(seconds * 100);
    for (int b = 0; b < blocks; ++b) {
        for (int i = 0; i < block; ++i, ++n) buf[i] = signal(n / sampleRate);
        fx.process(buf.data(), block, analysis);
        AudioSnapshot s = analysis.snapshot();
        if (s.beatCount != beatCount) {
            beatCount = s.beatCount;
            if (lastBeatBlock >= 0 && b - lastBeatBlock < r.shortestGapBlocks) r.shortestGapBlocks = b - lastBeatBlock;
            lastBeatBlock = b;
        }
        r.last = s;
    }
    r.beats = beatCount;
    return r;
}

/// A 60 Hz kick drum every `period` seconds that decays in ~50 ms.
static auto kick(double period, float gain = 0.8f) {
    return [=](double t) {
        double ph = std::fmod(t, period);
        return (float)(std::exp(-ph * 20) * std::sin(2 * kPi * 60 * t)) * gain;
    };
}

static void testSilence() {
    RunResult r = run(48000, 3, [](double) { return 0.0f; });
    CHECK(r.beats == 0);
    CHECK(r.last.bass == 0 && r.last.mid == 0 && r.last.treble == 0 && r.last.level == 0);
}

static void testKickDrumBeats() {
    for (double sr : {44100.0, 48000.0}) {
        // 120 BPM for 10 s: about 20 beats (the first may be missed while the average settles).
        RunResult r = run(sr, 10, kick(0.5));
        CHECK(r.beats >= 18 && r.beats <= 21);
        CHECK(r.last.beatStrength >= audio_tuning::kBeatStrengthMin && r.last.beatStrength <= 1);
    }
}

static void testRefractoryLimit() {
    // A kick every 50 ms is faster than the refractory window allows: beats stay >= 140 ms apart.
    RunResult r = run(48000, 5, kick(0.05));
    CHECK(r.beats > 0);
    const int minGapBlocks = (int)std::floor(audio_tuning::kBeatRefractorySeconds * 100);
    CHECK(r.shortestGapBlocks >= minGapBlocks);
    CHECK(r.beats <= (int)(5 / audio_tuning::kBeatRefractorySeconds) + 1);
}

static void testThresholdMatters() {
    // A higher beat threshold never finds more beats in the same music.
    auto music = [](double t) { return kick(0.5)(t) + 0.3f * kick(0.25, 0.5f)(t + 0.1); };
    RunResult low = run(48000, 8, music, 1, audio_tuning::kBeatThresholdSliderMin);
    RunResult high = run(48000, 8, music, 1, audio_tuning::kBeatThresholdSliderMax);
    CHECK(low.beats >= high.beats);
}

static void testBandsSeparate() {
    // A low tone drives the bass band; a high tone drives treble and leaves bass at rest. (Each band
    // is scaled by its own recent peak, so a bass tone's small treble leak still reads as ~1.)
    auto bassTone = [](double t) { return 0.5f * (float)std::sin(2 * kPi * 50 * t); };
    auto highTone = [](double t) { return 0.5f * (float)std::sin(2 * kPi * 8000 * t); };
    AudioSnapshot b = run(48000, 2, bassTone).last;
    AudioSnapshot h = run(48000, 2, highTone).last;
    CHECK(b.bass > 0.5f);
    CHECK(h.treble > 0.5f && h.bass < 0.05f);
    CHECK(b.level > 0 && b.level <= 1);
}

static void testRingBuffer() {
    AudioAnalysis a;
    std::vector<float> in(AudioAnalysis::RingSize + 10);
    for (size_t i = 0; i < in.size(); ++i) in[i] = (float)i;
    a.pushBlock(in.data(), (int)in.size());
    float out[16];
    a.copyRecent(out, 16);
    for (int i = 0; i < 16; ++i) CHECK(out[i] == in[in.size() - 16 + i]);
}

static void testTuningSanity() {
    using namespace audio_tuning;
    CHECK(kBassCutoffHz < kMidCutoffHz);
    CHECK((kRingSize & (kRingSize - 1)) == 0);
    CHECK(kSensitivitySliderMin <= kDefaultSensitivity && kDefaultSensitivity <= kSensitivitySliderMax);
    CHECK(kBeatThresholdSliderMin <= kDefaultBeatThreshold && kDefaultBeatThreshold <= kBeatThresholdSliderMax);
    CHECK(kMinSensitivity > 0 && kMinSensitivity <= kSensitivitySliderMin);
}

// ---- Keyboard shortcuts -----------------------------------------------------------------------

static bool is(int key, bool ctrl, KeyAction action) {
    const KeyBinding* b = findKeyBinding(key, ctrl);
    return b && b->action == action;
}

static void testKeyBindings() {
    // The shortcuts the apps had before the table, one by one.
    CHECK(is(kKeyRight, false, KeyAction::NextStyle) && is(kKeyRight, true, KeyAction::NextStyle));
    CHECK(is(kKeyLeft, false, KeyAction::PreviousStyle) && is(kKeyLeft, true, KeyAction::PreviousStyle));
    CHECK(is(kKeyF11, false, KeyAction::ToggleFullscreen) && is(kKeyF11, true, KeyAction::ToggleFullscreen));
    CHECK(is(kKeyEscape, false, KeyAction::Escape) && is(kKeyEscape, true, KeyAction::Escape));
    CHECK(is('F', false, KeyAction::ToggleFullscreen) && !findKeyBinding('F', true));
    for (int k : {(int)'T', (int)'S', (int)'H'}) CHECK(is(k, false, KeyAction::ToggleToolbar) && !findKeyBinding(k, true));
    CHECK(is('D', false, KeyAction::ToggleDetach) && !findKeyBinding('D', true));
    CHECK(is('R', false, KeyAction::ToggleRecording) && !findKeyBinding('R', true));
    CHECK(is('L', false, KeyAction::ChooseLogo) && !findKeyBinding('L', true));
    CHECK(is('O', true, KeyAction::ChooseLogo) && !findKeyBinding('O', false));
    CHECK(is('Q', true, KeyAction::Quit) && !findKeyBinding('Q', false));
    CHECK(is('G', false, KeyAction::ToggleLogo) && !findKeyBinding('G', true));
    CHECK(is('A', false, KeyAction::ToggleAutoCycle) && !findKeyBinding('A', true));
    // Everything else does nothing.
    for (int k : {(int)'B', (int)'C', (int)'E', (int)'I', (int)'J', (int)'K', (int)'M', (int)'N', (int)'P', (int)'U',
                  (int)'V', (int)'W', (int)'X', (int)'Y', (int)'Z', (int)kKeyNone})
        CHECK(!findKeyBinding(k, false) && !findKeyBinding(k, true));

    // No key is bound twice for the same Ctrl state.
    for (const KeyBinding& a : kKeyBindings)
        for (const KeyBinding& b : kKeyBindings)
            if (&a != &b && a.key == b.key) CHECK(a.ctrl != b.ctrl && a.ctrl != CtrlRule::Any && b.ctrl != CtrlRule::Any);

    // The help panel lists every action that has a key (Quit is Linux-only and not listed),
    // and every help row's action has a key.
    std::set<KeyAction> bound, helped;
    for (const KeyBinding& b : kKeyBindings) bound.insert(b.action);
    for (const KeyHelp& h : kKeyHelp) helped.insert(h.action);
    for (KeyAction a : bound)
        if (a != KeyAction::Quit && a != KeyAction::PreviousStyle) CHECK(helped.count(a) == 1);
    for (KeyAction a : helped) CHECK(bound.count(a) == 1);
}

// ---- Logging ----------------------------------------------------------------------------------

static std::vector<std::string> gLines;
static void captureLine(LogLevel, const char* line) { gLines.emplace_back(line); }

static void testLogging() {
    const LogLevel before = logLevel();
    setLogSink(captureLine);
    setLogLevel(LogLevel::Info);
    logDebug("hidden %d", 1);
    logInfo("shown %d", 2);
    logError("bad %s", "thing");
    CHECK(gLines.size() == 2);
    CHECK(gLines.size() == 2 && gLines[0].find("[info] shown 2\n") != std::string::npos);
    CHECK(gLines.size() == 2 && gLines[1].find("[error] bad thing\n") != std::string::npos);

    gLines.clear();
    setLogLevel(LogLevel::Debug);
    logDebug("now shown");
    CHECK(gLines.size() == 1);

    // A very long message is cut, not overflowed.
    gLines.clear();
    std::string longText(5000, 'x');
    logInfo("%s", longText.c_str());
    CHECK(gLines.size() == 1 && gLines[0].size() < 1100);

    // The log file gets the same lines.
    const char* path = "shared_core_test.log";
    CHECK(setLogFile(path));
    logWarning("into the file");
    closeLogFile();
    std::FILE* f = std::fopen(path, "rb");
    CHECK(f != nullptr);
    if (f) {
        char buf[256] = {};
        size_t n = std::fread(buf, 1, sizeof buf - 1, f);
        std::fclose(f);
        CHECK(n > 0 && std::strstr(buf, "[warning] into the file") != nullptr);
    }
    std::remove(path);

    setLogSink(nullptr);
    setLogLevel(before);
}

// ---- Contour Tunnel motion ---------------------------------------------------------------------

static void testTunnelMotion() {
    // Silence: it still flies forward and twists, and nothing counts as a transient.
    TunnelMotion quiet;
    for (int i = 0; i < 120; ++i) quiet.update(1.0f / 60, 0, 0);
    CHECK(quiet.travel > 0.4f && quiet.twist > 0.2f);
    CHECK(quiet.hits == 0 && quiet.hit < 1e-6f);

    // Busy mids and highs make it faster than silence.
    TunnelMotion busy;
    for (int i = 0; i < 120; ++i) busy.update(1.0f / 60, 0.8f, 0.8f);
    CHECK(busy.travel > quiet.travel * 1.5f && busy.twist > quiet.twist * 1.5f);

    // A sudden snare-like jump fires one transient that kicks and then fades.
    TunnelMotion snare;
    for (int i = 0; i < 60; ++i) snare.update(1.0f / 60, 0.1f, 0.1f);
    snare.update(1.0f / 60, 0.9f, 0.9f);
    CHECK(snare.hits == 1 && snare.hit > 0.9f && snare.color > 0.2f);
    for (int i = 0; i < 30; ++i) snare.update(1.0f / 60, 0.9f, 0.9f);
    CHECK(snare.hits == 1 && snare.hit < 0.2f);   // steady loud mids are not new transients

    // Long sets: travel and twist wrap so the shader never sees huge numbers.
    TunnelMotion longSet;
    for (int i = 0; i < 60 * 60 * 30; ++i) longSet.update(1.0f / 60, 1.5f, 1.5f);
    CHECK(longSet.travel >= 0 && longSet.travel <= 2048 && longSet.twist >= 0 && longSet.twist <= 6.3f);
}

int main() {
    testSilence();
    testKickDrumBeats();
    testRefractoryLimit();
    testThresholdMatters();
    testBandsSeparate();
    testRingBuffer();
    testTuningSanity();
    testKeyBindings();
    testLogging();
    testTunnelMotion();
    if (gFailures) {
        std::fprintf(stderr, "%d shared_core check(s) failed\n", gFailures);
        return 1;
    }
    std::printf("shared_core tests passed\n");
    return 0;
}
