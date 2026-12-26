// Dropocalypse for the web - what the page (web/site/app.js) calls.
//
// The renderer, styles, logo loading and audio analysis are the desktop app's own code
// (linux/src and shared/). The page supplies the window, the controls and the sound.
#include "audio.h"
#include "renderer.h"
#include "logo_background.h"

#include <emscripten.h>
#include <emscripten/html5.h>

#include <cstdio>
#include <map>
#include <memory>

std::string narrow(const std::wstring& w) { return pathUtf8(std::filesystem::path(w)); }
std::wstring widen(const std::string& s) { return std::filesystem::u8path(s).wstring(); }

namespace {
constexpr const char* kUserPresets = "/user-presets";

struct App {
    AudioAnalysis analysis;
    std::unique_ptr<FeatureExtractor> features;
    double sampleRate = 48000;
    Renderer renderer;
    RenderSettings settings;
    MilkdropHost milk;
    MilkCatalog catalog;
    std::vector<LogoImage> items;
    std::string error;
};
App* g = nullptr;

void rebuildStyles() {
    if (g->milk.available()) {
        std::error_code ec;
        std::filesystem::create_directories(kUserPresets, ec);
        g->catalog.rebuild("/milkdrop/presets", kUserPresets);
    }
    setMilkdropScenes(g->catalog.names());
    g->settings.userPresetStart = kBuiltInSceneCount + g->catalog.bundledCount;
    g->renderer.setMilkdrop(&g->milk, &g->catalog, kUserPresets);
}

/// The sliders and switches, by the names app.js uses. Null if there is no such setting.
float* number(const std::string& name) {
    RenderSettings& s = g->settings;
    static const std::map<std::string, float*> fields = {
        {"cycleSeconds", &s.cycleSeconds}, {"logoSize", &s.logoSize},   {"pulse", &s.pulse},
        {"squash", &s.squash},             {"bounce", &s.bounce},       {"slide", &s.slide},
        {"wobble", &s.wobble},             {"glow", &s.glow},           {"logoTint", &s.logoTint},
        {"layerWave", &s.layers.wave},     {"layerExplode", &s.layers.explode},
        {"layerBands", &s.layers.bands},   {"layerScatter", &s.layers.scatter},
        {"beatFlash", &s.beatFlash},       {"brightness", &s.brightness},
    };
    auto it = fields.find(name);
    return it == fields.end() ? nullptr : it->second;
}
} // namespace

extern "C" {

/// Starts drawing on the <canvas id="stage">. 1 = ready, 0 = see web_error().
EMSCRIPTEN_KEEPALIVE int web_init() {
    g = new App();
    EmscriptenWebGLContextAttributes attrs;
    emscripten_webgl_init_context_attributes(&attrs);
    attrs.majorVersion = 2;
    attrs.alpha = attrs.depth = attrs.stencil = attrs.antialias = false;
    attrs.powerPreference = EM_WEBGL_POWER_PREFERENCE_HIGH_PERFORMANCE;
    EMSCRIPTEN_WEBGL_CONTEXT_HANDLE ctx = emscripten_webgl_create_context("#stage", &attrs);
    if (ctx <= 0) {
        g->error = "This browser can't draw the visuals because WebGL 2 is off or missing.";
        return 0;
    }
    emscripten_webgl_make_context_current(ctx);
    // Drawing into the 16-bit float picture needs one of these. Every WebGL 2 phone and computer
    // in use has at least one.
    const bool full = emscripten_webgl_enable_extension(ctx, "EXT_color_buffer_float");
    const bool half = emscripten_webgl_enable_extension(ctx, "EXT_color_buffer_half_float");
    if (!full && !half) {
        g->error = "This device's graphics can't draw the visuals in a browser.";
        return 0;
    }
    g->features = std::make_unique<FeatureExtractor>(g->sampleRate);
    std::wstring error;
    if (!g->renderer.init(error)) {
        g->error = narrow(error);
        return 0;
    }
    if (!g->milk.init(nullptr, {}, "/milkdrop/textures")) std::printf("MilkDrop: %s\n", g->milk.error().c_str());
    rebuildStyles();
    return 1;
}

EMSCRIPTEN_KEEPALIVE const char* web_error() { return g ? g->error.c_str() : ""; }

EMSCRIPTEN_KEEPALIVE void web_frame(int width, int height) {
    g->renderer.render(0, width, height, g->analysis, g->sampleRate, g->settings);
}

// ---- Sound -----------------------------------------------------------------------------------

EMSCRIPTEN_KEEPALIVE void web_audio_rate(double rate) {
    if (rate < 8000 || rate == g->sampleRate) return;
    g->sampleRate = rate;
    g->features = std::make_unique<FeatureExtractor>(rate);
}

EMSCRIPTEN_KEEPALIVE void web_audio(const float* mono, int count) {
    g->features->process(mono, count, g->analysis);
}

EMSCRIPTEN_KEEPALIVE int web_beats() { return g->analysis.snapshot().beatCount; }
EMSCRIPTEN_KEEPALIVE float web_level() { return g->analysis.snapshot().level; }

// ---- Styles ----------------------------------------------------------------------------------

EMSCRIPTEN_KEEPALIVE int web_style_count() { return (int)allScenes().size(); }
EMSCRIPTEN_KEEPALIVE const char* web_style_name(int i) {
    return i >= 0 && i < (int)allScenes().size() ? allScenes()[i].name : "";
}
/// 0 = built in, 1 = MilkDrop preset that comes with the app, 2 = the visitor's own preset.
EMSCRIPTEN_KEEPALIVE int web_style_kind(int i) {
    if (i < kBuiltInSceneCount) return 0;
    return i < g->settings.userPresetStart ? 1 : 2;
}
EMSCRIPTEN_KEEPALIVE int web_style() { return g->settings.sceneIndex; }
EMSCRIPTEN_KEEPALIVE void web_set_style(int i) {
    if (i >= 0 && i < (int)allScenes().size()) g->settings.sceneIndex = i;
}
EMSCRIPTEN_KEEPALIVE int web_in_cycle(int i) { return g->settings.inCycle(i); }
EMSCRIPTEN_KEEPALIVE void web_set_in_cycle(int i, int on) {
    if (i >= g->settings.userPresetStart) g->settings.cycleUserPresets = on != 0;
    else g->settings.setInCycle(i, on != 0);
}
/// Looks for .milk files in /user-presets again.
EMSCRIPTEN_KEEPALIVE void web_reload_presets() { rebuildStyles(); }

// ---- Settings --------------------------------------------------------------------------------

EMSCRIPTEN_KEEPALIVE double web_get(const char* name) {
    const std::string n = name;
    if (n == "autoCycle") return g->settings.autoCycle;
    if (n == "showLogo") return g->settings.showLogo;
    if (n == "logoTrails") return g->settings.logoTrails;
    if (n == "sensitivity") return g->analysis.sensitivity.load();
    if (n == "beatThreshold") return g->analysis.beatThreshold.load();
    const float* f = number(n);
    return f ? *f : 0;
}

EMSCRIPTEN_KEEPALIVE void web_set(const char* name, double value) {
    const std::string n = name;
    if (value != value) return;
    if (n == "autoCycle") g->settings.autoCycle = value != 0;
    else if (n == "showLogo") g->settings.showLogo = value != 0;
    else if (n == "logoTrails") g->settings.logoTrails = value != 0;
    else if (n == "sensitivity") g->analysis.sensitivity = (float)value;
    else if (n == "beatThreshold") g->analysis.beatThreshold = (float)value;
    else if (float* f = number(n)) *f = (float)value;
}

// ---- Logos -----------------------------------------------------------------------------------

/// Reads the picture file the page wrote to `path` into place `slot`. 1 = fine, 0 = web_error().
EMSCRIPTEN_KEEPALIVE int web_load_item(int slot, const char* path) {
    if (slot < 0 || slot >= kMaxOverlayItems) return 0;
    LogoImage img;
    std::wstring error;
    if (!loadLogoImage(widen(path), img, error, 0)) {
        g->error = narrow(error);
        return 0;
    }
    if ((int)g->items.size() <= slot) g->items.resize(slot + 1);
    g->items[slot] = std::move(img);
    return 1;
}
EMSCRIPTEN_KEEPALIVE void web_item_scale(int slot, float scale) {
    if (slot >= 0 && slot < kMaxOverlayItems) g->settings.itemScale[slot] = clampItemScale(scale);
}
/// Shows the first `count` places.
EMSCRIPTEN_KEEPALIVE void web_show_items(int count) {
    g->items.resize(count < 0 ? 0 : (count > kMaxOverlayItems ? kMaxOverlayItems : count));
    g->renderer.setItems(g->items);
}
/// Clears a plain background from straight RGBA pixels, in place.
EMSCRIPTEN_KEEPALIVE void web_remove_background(uint8_t* rgba, int width, int height) {
    logo_remove_background(rgba, rgba, width, height, 1);
}
EMSCRIPTEN_KEEPALIVE int web_has_transparency(const uint8_t* rgba, int width, int height) {
    return logo_has_transparency(rgba, width, height);
}

} // extern "C"
