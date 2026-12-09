// Animated GIF logos for the Windows and Linux apps (platform-free; Linux includes it too).
// The GIF is decoded by shared/remote/logo_gif.cpp into whole frames; this trims them all to the
// same box, pads them like still logos, optionally makes the background transparent, and
// premultiplies them for the renderer.
#pragma once

#include "logo_background.h"
#include "logo_gif.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

/// The frames of an animated logo, premultiplied RGBA, all the same size.
struct LogoAnim {
    int width = 0, height = 0;
    std::vector<std::vector<uint8_t>> frames;
    std::vector<int> delaysMs;
    int frameAt(double ms) const { return logo_gif_frame_at(delaysMs.data(), (int)delaysMs.size(), ms); }
};

/// Animated logos whose background was made transparent keep the original GIF, renamed with
/// ".clear1.gif" (background only) or ".clear2.gif" (also enclosed areas), and are cleared again
/// each time they load. GIF itself can't store soft edges, so the original is the safest copy.
inline int gifClearModeFromPath(const std::string& path) {
    auto ends = [&](const char* s) {
        const size_t n = std::char_traits<char>::length(s);
        if (path.size() < n) return false;
        for (size_t i = 0; i < n; ++i)
            if (std::tolower((unsigned char)path[path.size() - n + i]) != s[i]) return false;
        return true;
    };
    if (ends(".clear1.gif")) return 1;
    if (ends(".clear2.gif")) return 2;
    return 0;
}

/// What to tell people when a GIF is too large to use (sizes from logo_gif.h).
inline std::string gifTooLargeMessage(size_t fileBytes, int allowedFrames, int w, int h) {
    if (fileBytes > (size_t)LOGO_GIF_MAX_FILE)
        return "That GIF is too large (" + std::to_string((fileBytes + (1 << 20) - 1) >> 20) +
               " MB). Animated GIFs can be up to " + std::to_string(LOGO_GIF_MAX_FILE >> 20) + " MB.";
    return "That GIF is too large to use as a logo: at its size (" + std::to_string(w) + " x " + std::to_string(h) +
           ") an animated logo can have up to " + std::to_string(allowedFrames) +
           " frames, and this one has more. Try a shorter GIF, or a smaller one.";
}

/// Decodes an animated GIF. Returns 1 with the frames, 0 when the data isn't a GIF with at least
/// two frames (then the caller loads it as a still picture), or LOGO_GIF_TOO_LARGE with `error`
/// set (then nothing is added). `frame0` gets the first frame, premultiplied.
/// clearMode: 0 as is, 1 transparent background, 2 also enclosed areas.
inline int decodeAnimatedLogo(const uint8_t* data, size_t size, int maxSide, int clearMode, int& outW, int& outH,
                              std::vector<uint8_t>& frame0, std::shared_ptr<const LogoAnim>& anim, std::string& error) {
    if (!logo_is_gif(data, size)) return 0;
    if (size > (size_t)LOGO_GIF_MAX_FILE) {
        error = gifTooLargeMessage(size, 0, 0, 0);
        return LOGO_GIF_TOO_LARGE;
    }
    logo_gif g;
    const int rc = logo_gif_decode(data, size, maxSide, LOGO_GIF_MAX_FRAMES, (size_t)LOGO_GIF_MAX_BYTES, &g);
    if (rc == LOGO_GIF_TOO_LARGE) {
        error = gifTooLargeMessage(size, g.frame_count, g.width, g.height);
        return LOGO_GIF_TOO_LARGE;
    }
    if (rc != 1) return 0;
    if (g.frame_count < 2) { logo_gif_free(&g); return 0; }
    if (!logo_gif_prepare(&g, clearMode, 0.06f)) { logo_gif_free(&g); return 0; }   // 6%: room for the glow
    const int ow = g.width, oh = g.height, n = g.frame_count;
    const size_t fb = (size_t)ow * oh * 4;
    auto a = std::make_shared<LogoAnim>();
    a->width = ow;
    a->height = oh;
    a->delaysMs.assign(g.delays_ms, g.delays_ms + n);
    a->frames.resize(n);
    for (int f = 0; f < n; ++f) a->frames[f].assign(g.rgba + fb * f, g.rgba + fb * (f + 1));
    logo_gif_free(&g);
    outW = ow;
    outH = oh;
    frame0 = a->frames[0];
    anim = a;
    return 1;
}

/// The new name for a kept "transparent background" animated logo (see gifClearModeFromPath).
inline std::string gifClearName(std::string path, bool holes) {
    const int old = gifClearModeFromPath(path);
    if (old) path.resize(path.size() - 11);   // drop ".clearN.gif"
    else {
        const size_t dot = path.find_last_of('.');
        const size_t slash = path.find_last_of("/\\");
        if (dot != std::string::npos && (slash == std::string::npos || dot > slash)) path.resize(dot);
    }
    return path + (holes ? ".clear2.gif" : ".clear1.gif");
}
