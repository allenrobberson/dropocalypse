// Making a logo's plain background transparent (see include/logo_background.h). The same steps as
// removeBackground() in page.html, so a logo looks the same whether it was added on the phone or
// on the computer.

#include "logo_background.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

/// The box around the visible pixels. The apps pad logos with a fully transparent border, which
/// must not count as "already transparent" and isn't where the background color is.
struct Box { int x0, y0, x1, y1; };   // x1 / y1 exclusive

Box visibleBox(const uint8_t* rgba, int w, int h) {
    Box b{w, h, 0, 0};
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (rgba[((size_t)y * w + x) * 4 + 3] > 0) {
                b.x0 = std::min(b.x0, x); b.y0 = std::min(b.y0, y);
                b.x1 = std::max(b.x1, x + 1); b.y1 = std::max(b.y1, y + 1);
            }
    return b;
}

} // namespace

extern "C" {

int logo_has_transparency(const uint8_t* rgba, int width, int height) {
    if (!rgba || width <= 0 || height <= 0) return 0;
    const Box b = visibleBox(rgba, width, height);
    if (b.x1 <= b.x0 || b.y1 <= b.y0) return 1;
    size_t sampled = 0, clear = 0, k = 0;
    for (int y = b.y0; y < b.y1; ++y)
        for (int x = b.x0; x < b.x1; ++x, ++k)
            if (k % 7 == 0) {
                ++sampled;
                if (rgba[((size_t)y * width + x) * 4 + 3] < 250) ++clear;
            }
    return clear > sampled * 0.005 ? 1 : 0;
}

} // extern "C"

namespace {

/// The remover. With `fixed`, that background color is used instead of looking at this picture's
/// edge (so every frame of an animation loses the same color); `found` gets the color it used.
/// Returns false when there was nothing to clear.
bool removeBackground(const uint8_t* src, uint8_t* dst, int fullW, int fullH, int holes, const double* fixed,
                      double* found) {
    if (!src || !dst || fullW <= 0 || fullH <= 0) return false;
    if (dst != src) std::memcpy(dst, src, (size_t)fullW * fullH * 4);
    const Box box = visibleBox(src, fullW, fullH);
    if (box.x1 <= box.x0 || box.y1 <= box.y0) return false;
    // Work on the visible part only, then write it back into place.
    const int w = box.x1 - box.x0, h = box.y1 - box.y0;
    const size_t n = (size_t)w * h;
    std::vector<uint8_t> in(n * 4);
    for (int y = 0; y < h; ++y)
        std::memcpy(&in[(size_t)y * w * 4], src + ((size_t)(y + box.y0) * fullW + box.x0) * 4, (size_t)w * 4);
    std::vector<uint8_t> outAlpha(n);
    for (size_t p = 0; p < n; ++p) outAlpha[p] = in[p * 4 + 3];

    auto eachEdge = [&](auto&& fn) {
        for (int x = 0; x < w; ++x) { fn((size_t)x); fn((size_t)(h - 1) * w + x); }
        for (int y = 0; y < h; ++y) { fn((size_t)y * w); fn((size_t)y * w + w - 1); }
    };
    double R = 0, G = 0, B = 0;
    if (fixed) {
        R = fixed[0]; G = fixed[1]; B = fixed[2];
    } else {
        // The most common edge color (in 4-bit buckets), then the average of the real colors in it.
        auto bucket = [&](size_t p) {
            const uint8_t* c = &in[p * 4];
            return (c[0] >> 4) << 8 | (c[1] >> 4) << 4 | (c[2] >> 4);
        };
        std::vector<int> counts(4096, 0);
        eachEdge([&](size_t p) { ++counts[bucket(p)]; });
        int best = 0, bestN = -1;
        for (int i = 0; i < 4096; ++i)
            if (counts[i] > bestN) { bestN = counts[i]; best = i; }
        double N = 0;
        eachEdge([&](size_t p) {
            if (bucket(p) != best) return;
            R += in[p * 4]; G += in[p * 4 + 1]; B += in[p * 4 + 2]; ++N;
        });
        if (N == 0) return false;
        R /= N; G /= N; B /= N;
    }
    if (found) { found[0] = R; found[1] = G; found[2] = B; }

    const double T = 42;   // how far from the background color still counts as background
    const double T2 = T * T;
    const double T15_2 = (T * 1.5) * (T * 1.5);
    const double T25_2 = (T * 2.5) * (T * 2.5);
    const double T06_2 = (T * 0.6) * (T * 0.6);
    auto dist2 = [&](size_t p) {
        const double dr = in[p * 4] - R, dg = in[p * 4 + 1] - G, db = in[p * 4 + 2] - B;
        return dr * dr + dg * dg + db * db;
    };
    auto step = [&](size_t a, size_t b) {
        return std::abs(in[a * 4] - in[b * 4]) + std::abs(in[a * 4 + 1] - in[b * 4 + 1]) +
               std::abs(in[a * 4 + 2] - in[b * 4 + 2]);
    };
    std::vector<uint8_t> bg(n, 0);
    std::vector<uint32_t> queue;
    queue.reserve(n / 4);
    auto seed = [&](size_t p) {
        if (!bg[p] && dist2(p) < T15_2) { bg[p] = 1; queue.push_back((uint32_t)p); }
    };
    eachEdge(seed);
    for (size_t qh = 0; qh < queue.size(); ++qh) {
        const size_t p = queue[qh];
        const int x = (int)(p % w), y = (int)(p / w);
        auto tryN = [&](size_t q) {
            if (bg[q]) return;
            const double d2 = dist2(q);
            if (d2 < T2 || (d2 < T25_2 && step(p, q) < 18)) { bg[q] = 1; queue.push_back((uint32_t)q); }
        };
        if (x > 0) tryN(p - 1);
        if (x < w - 1) tryN(p + 1);
        if (y > 0) tryN(p - w);
        if (y < h - 1) tryN(p + w);
    }
    if (holes)
        for (size_t p = 0; p < n; ++p)
            if (!bg[p] && dist2(p) < T06_2) bg[p] = 1;
    for (size_t p = 0; p < n; ++p) {
        if (bg[p]) { outAlpha[p] = 0; continue; }
        // Soft edge: pixels touching the background fade by how close to its color they are.
        const int x = (int)(p % w), y = (int)(p / w);
        const bool touches = (x > 0 && bg[p - 1]) || (x < w - 1 && bg[p + 1]) || (y > 0 && bg[p - w]) ||
                             (y < h - 1 && bg[p + w]);
        if (touches) {
            const double a = std::min(1.0, std::max(0.15, (std::sqrt(dist2(p)) - T * 0.5) / (T * 2)));
            outAlpha[p] = (uint8_t)std::lround(in[p * 4 + 3] * a);
        }
    }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            dst[((size_t)(y + box.y0) * fullW + x + box.x0) * 4 + 3] = outAlpha[(size_t)y * w + x];
    return true;
}

} // namespace

extern "C" {

void logo_remove_background(const uint8_t* src, uint8_t* dst, int fullW, int fullH, int holes) {
    removeBackground(src, dst, fullW, fullH, holes, nullptr, nullptr);
}

void logo_remove_background_frames(const uint8_t* src, uint8_t* dst, int w, int h, int frames, int holes) {
    if (!src || !dst || w <= 0 || h <= 0 || frames <= 0) return;
    const size_t fb = (size_t)w * h * 4;
    double color[3];
    // The first frame decides the color; every frame then loses that same color, so the
    // background doesn't flicker when the moniker touches an edge in some frames.
    if (!removeBackground(src, dst, w, h, holes, nullptr, color)) {
        if (dst != src) std::memcpy(dst, src, fb * (size_t)frames);
        return;
    }
    for (int f = 1; f < frames; ++f)
        removeBackground(src + fb * f, dst + fb * f, w, h, holes, color, nullptr);
}

// ---- A small PNG writer: stored (uncompressed) deflate blocks, so no zlib is needed.
static uint32_t crc32Of(const uint8_t* d, size_t n, uint32_t c = 0xFFFFFFFFu) {
    static const std::array<uint32_t, 256> table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t k = i;
            for (int j = 0; j < 8; ++j) k = (k & 1) ? 0xEDB88320u ^ (k >> 1) : k >> 1;
            t[i] = k;
        }
        return t;
    }();
    for (size_t i = 0; i < n; ++i) c = table[(c ^ d[i]) & 255] ^ (c >> 8);
    return c;
}

uint8_t* logo_encode_png(const uint8_t* rgba, int w, int h, size_t* size) {
    if (!rgba || w <= 0 || h <= 0 || !size) return nullptr;
    const size_t rawSize = (size_t)h * ((size_t)w * 4 + 1);
    std::string raw;   // each row: filter byte 0, then the pixels
    raw.reserve(rawSize);
    for (int y = 0; y < h; ++y) {
        raw.push_back(0);
        raw.append((const char*)rgba + (size_t)y * w * 4, (size_t)w * 4);
    }
    const size_t blocks = (raw.size() + 65534) / 65535;
    std::string z;
    z.reserve(2 + raw.size() + blocks * 5 + 4);
    z.push_back(0x78); z.push_back(0x01);
    size_t pos = 0;
    do {
        const size_t len = std::min<size_t>(65535, raw.size() - pos);
        const bool last = pos + len >= raw.size();
        z.push_back(last ? 1 : 0);
        z.push_back((char)(len & 255)); z.push_back((char)(len >> 8));
        z.push_back((char)(~len & 255)); z.push_back((char)((~len >> 8) & 255));
        z.append(raw, pos, len);
        pos += len;
    } while (pos < raw.size());
    uint32_t a = 1, b = 0;   // Adler-32 (batched modulo: 5552 bytes fit before uint32 overflow)
    const uint8_t* rp = (const uint8_t*)raw.data();
    size_t rem = raw.size();
    while (rem > 0) {
        const size_t chunkLen = std::min<size_t>(rem, 5552);
        for (size_t i = 0; i < chunkLen; ++i) { a += rp[i]; b += a; }
        a %= 65521;
        b %= 65521;
        rp += chunkLen;
        rem -= chunkLen;
    }
    const uint32_t adler = b << 16 | a;
    for (int i = 3; i >= 0; --i) z.push_back((char)(adler >> (i * 8)));

    std::string png;
    png.reserve(8 + 25 + 12 + z.size() + 12);
    png.append("\x89PNG\r\n\x1a\n", 8);
    auto chunk = [&](const char* type, const std::string& data) {
        const uint32_t len = (uint32_t)data.size();
        for (int i = 3; i >= 0; --i) png.push_back((char)(len >> (i * 8)));
        png.append(type, 4);
        png.append(data);
        uint32_t crc = crc32Of((const uint8_t*)type, 4);
        crc = crc32Of((const uint8_t*)data.data(), data.size(), crc) ^ 0xFFFFFFFFu;
        for (int i = 3; i >= 0; --i) png.push_back((char)(crc >> (i * 8)));
    };
    std::string ihdr;
    for (uint32_t v : {(uint32_t)w, (uint32_t)h})
        for (int i = 3; i >= 0; --i) ihdr.push_back((char)(v >> (i * 8)));
    ihdr += std::string("\x08\x06\x00\x00\x00", 5);   // 8-bit RGBA, no interlace
    chunk("IHDR", ihdr);
    chunk("IDAT", z);
    chunk("IEND", "");
    uint8_t* out = (uint8_t*)std::malloc(png.size());
    if (!out) return nullptr;
    std::memcpy(out, png.data(), png.size());
    *size = png.size();
    return out;
}

void logo_free(void* p) { std::free(p); }

} // extern "C"
