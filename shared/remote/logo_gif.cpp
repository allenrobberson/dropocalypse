// Animated GIF logos (see include/logo_gif.h): a small, careful GIF decoder that composes every
// frame the way browsers show it, so a DJ's animated moniker plays the same in all three apps.

#include "logo_gif.h"
#include "logo_background.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {

struct Reader {
    const uint8_t* p;
    size_t n, pos = 0;
    bool ok() const { return pos <= n; }
    int u8() { return pos < n ? p[pos++] : (pos = n + 1, 0); }
    int u16() { int a = u8(); return a | (u8() << 8); }
    void skip(size_t k) { pos = (pos + k <= n) ? pos + k : n + 1; }
    /// Skips a chain of data sub-blocks (ends at a zero-length block).
    void skipBlocks() {
        while (ok()) {
            int len = u8();
            if (len == 0 || !ok()) return;
            skip((size_t)len);
        }
    }
};

/// Decodes one image's LZW data into palette indexes (w*h of them, in file order).
bool lzwDecode(Reader& r, int minCode, std::vector<uint8_t>& out, size_t want) {
    out.assign(want, 0);
    if (minCode < 2 || minCode > 11) return false;
    // Gather the sub-blocks into one buffer.
    std::vector<uint8_t> data;
    while (r.ok()) {
        int len = r.u8();
        if (len == 0 || !r.ok()) break;
        if (r.pos + (size_t)len > r.n) { r.pos = r.n + 1; break; }
        data.insert(data.end(), r.p + r.pos, r.p + r.pos + len);
        r.pos += (size_t)len;
    }
    const int clear = 1 << minCode, end = clear + 1;
    int codeSize = minCode + 1, next = end + 1;
    static thread_local std::vector<uint16_t> prefix(4096);
    static thread_local std::vector<uint8_t> suffix(4096), first(4096);
    static thread_local std::vector<uint8_t> stack(4097);
    for (int i = 0; i < clear; ++i) { prefix[i] = 0xFFFF; suffix[i] = (uint8_t)i; first[i] = (uint8_t)i; }
    int prev = -1;
    size_t written = 0, bitPos = 0;
    const size_t totalBits = data.size() * 8;
    while (written < want && bitPos + (size_t)codeSize <= totalBits) {
        int code = 0;
        for (int b = 0; b < codeSize; ++b, ++bitPos)
            code |= ((data[bitPos >> 3] >> (bitPos & 7)) & 1) << b;
        if (code == clear) { codeSize = minCode + 1; next = end + 1; prev = -1; continue; }
        if (code == end) break;
        if (prev < 0) {
            if (code >= clear) return written > 0;   // broken stream: keep what we have
            out[written++] = (uint8_t)code;
            prev = code;
            continue;
        }
        int cur = code, sp = 0;
        uint8_t firstOfCur;
        if (code < next) {
            firstOfCur = first[code];
        } else if (code == next) {   // the KwKwK case
            firstOfCur = first[prev];
            stack[sp++] = firstOfCur;
            cur = prev;
        } else {
            return written > 0;
        }
        while (cur >= clear && sp < 4096) { stack[sp++] = suffix[cur]; cur = prefix[cur]; }
        stack[sp++] = (uint8_t)cur;
        while (sp > 0 && written < want) out[written++] = stack[--sp];
        if (next < 4096) {
            prefix[next] = (uint16_t)prev;
            suffix[next] = firstOfCur;
            first[next] = first[prev];
            ++next;
            if (next == (1 << codeSize) && codeSize < 12) ++codeSize;
        }
        prev = code;
    }
    return written > 0;
}

/// Area-averaged downscale of straight RGBA (averaged with alpha weighting so edges stay clean).
void downscale(const uint8_t* src, int sw, int sh, uint8_t* dst, int dw, int dh) {
    const double fx = (double)sw / dw, fy = (double)sh / dh;
    for (int y = 0; y < dh; ++y) {
        const int y0 = (int)(y * fy), y1 = std::max(y0 + 1, std::min(sh, (int)std::ceil((y + 1) * fy)));
        for (int x = 0; x < dw; ++x) {
            const int x0 = (int)(x * fx), x1 = std::max(x0 + 1, std::min(sw, (int)std::ceil((x + 1) * fx)));
            double r = 0, g = 0, b = 0, a = 0;
            int cnt = 0;
            for (int yy = y0; yy < y1; ++yy)
                for (int xx = x0; xx < x1; ++xx, ++cnt) {
                    const uint8_t* s = src + ((size_t)yy * sw + xx) * 4;
                    const double al = s[3];
                    r += s[0] * al; g += s[1] * al; b += s[2] * al; a += al;
                }
            uint8_t* d = dst + ((size_t)y * dw + x) * 4;
            if (a > 0) {
                d[0] = (uint8_t)std::lround(r / a); d[1] = (uint8_t)std::lround(g / a); d[2] = (uint8_t)std::lround(b / a);
            } else {
                d[0] = d[1] = d[2] = 0;
            }
            d[3] = (uint8_t)std::lround(a / std::max(1, cnt));
        }
    }
}

} // namespace

extern "C" {

int logo_is_gif(const uint8_t* data, size_t size) {
    return data && size >= 6 && std::memcmp(data, "GIF8", 4) == 0 && (data[4] == '7' || data[4] == '9') && data[5] == 'a';
}

int logo_gif_decode(const uint8_t* data, size_t size, int maxSide, int maxFrames, size_t maxBytes, logo_gif* out) {
    if (!out) return 0;
    *out = logo_gif{};
    if (!logo_is_gif(data, size) || maxFrames < 1) return 0;
    Reader r{data, size};
    r.skip(6);
    const int W = r.u16(), H = r.u16();
    const int flags = r.u8();
    r.u8();   // background color index: browsers show transparent, so do we
    r.u8();   // pixel aspect ratio
    if (!r.ok() || W <= 0 || H <= 0 || W > 16384 || H > 16384) return 0;
    std::vector<uint8_t> global;
    if (flags & 0x80) {
        const int n = 2 << (flags & 7);
        if (r.pos + (size_t)n * 3 > r.n) return 0;
        global.assign(r.p + r.pos, r.p + r.pos + n * 3);
        r.skip((size_t)n * 3);
    }

    int ow = W, oh = H;
    if (maxSide > 0 && std::max(W, H) > maxSide) {
        const double s = (double)maxSide / std::max(W, H);
        ow = std::max(1, (int)std::lround(W * s));
        oh = std::max(1, (int)std::lround(H * s));
    }
    const size_t frameBytes = (size_t)ow * oh * 4;

    std::vector<uint8_t> canvas((size_t)W * H * 4, 0), saved;
    std::vector<uint8_t> frames;
    std::vector<int> delays;
    std::vector<uint8_t> indexes;
    int gceDisposal = 0, gceDelay = 0, gceTransparent = -1;

    const size_t fitByBytes = frameBytes ? maxBytes / frameBytes : 0;
    const int allowed = (int)std::min<size_t>((size_t)maxFrames, fitByBytes);
    auto tooLarge = [&]() {
        out->width = ow;
        out->height = oh;
        out->frame_count = allowed;
        return LOGO_GIF_TOO_LARGE;
    };
    while (r.ok() && r.pos < r.n) {
        const int block = r.u8();
        if (block == 0x3B) break;   // trailer
        if (block == 0x21) {
            const int label = r.u8();
            if (label == 0xF9) {
                const int len = r.u8();
                const size_t start = r.pos;
                const int f = r.u8();
                gceDelay = r.u16();
                const int ti = r.u8();
                gceDisposal = (f >> 2) & 7;
                gceTransparent = (f & 1) ? ti : -1;
                r.pos = start + (size_t)len;
                r.skipBlocks();
            } else {
                r.skipBlocks();
            }
            continue;
        }
        if (block != 0x2C) break;   // unknown: stop with what we have
        if ((int)delays.size() >= allowed) return tooLarge();

        const int fx = r.u16(), fy = r.u16(), fw = r.u16(), fh = r.u16();
        const int iflags = r.u8();
        std::vector<uint8_t> local;
        if (iflags & 0x80) {
            const int n = 2 << (iflags & 7);
            if (r.pos + (size_t)n * 3 > r.n) break;
            local.assign(r.p + r.pos, r.p + r.pos + n * 3);
            r.skip((size_t)n * 3);
        }
        const std::vector<uint8_t>& pal = local.empty() ? global : local;
        const int minCode = r.u8();
        if (!r.ok() || fw <= 0 || fh <= 0) break;
        if (!lzwDecode(r, minCode, indexes, (size_t)fw * fh)) break;

        if (gceDisposal == 3) saved = canvas;
        // Interlaced images store rows 0,8,16.. then 4,12.. then 2,6.. then 1,3..
        std::vector<int> rowOrder(fh);
        if (iflags & 0x40) {
            int k = 0;
            for (int y = 0; y < fh; y += 8) rowOrder[k++] = y;
            for (int y = 4; y < fh; y += 8) rowOrder[k++] = y;
            for (int y = 2; y < fh; y += 4) rowOrder[k++] = y;
            for (int y = 1; y < fh; y += 2) rowOrder[k++] = y;
        } else {
            for (int y = 0; y < fh; ++y) rowOrder[y] = y;
        }
        const int palCount = (int)pal.size() / 3;
        for (int row = 0; row < fh; ++row) {
            const int cy = fy + rowOrder[row];
            if (cy < 0 || cy >= H) continue;
            for (int x = 0; x < fw; ++x) {
                const int cx = fx + x;
                if (cx < 0 || cx >= W) continue;
                const int ci = indexes[(size_t)row * fw + x];
                if (ci == gceTransparent || ci >= palCount) continue;
                uint8_t* c = &canvas[((size_t)cy * W + cx) * 4];
                c[0] = pal[ci * 3]; c[1] = pal[ci * 3 + 1]; c[2] = pal[ci * 3 + 2]; c[3] = 255;
            }
        }

        const size_t at = frames.size();
        frames.resize(at + frameBytes);
        if (ow == W && oh == H) std::memcpy(&frames[at], canvas.data(), frameBytes);
        else downscale(canvas.data(), W, H, &frames[at], ow, oh);
        // Browsers treat 0 and 1 hundredths as "too fast" and show 100 ms instead.
        delays.push_back(gceDelay <= 1 ? 100 : gceDelay * 10);

        if (gceDisposal == 2) {   // back to transparent where this frame was
            for (int y = std::max(0, fy); y < std::min(H, fy + fh); ++y)
                for (int x = std::max(0, fx); x < std::min(W, fx + fw); ++x)
                    std::memset(&canvas[((size_t)y * W + x) * 4], 0, 4);
        } else if (gceDisposal == 3 && !saved.empty()) {
            canvas.swap(saved);
        }
        gceDisposal = 0; gceDelay = 0; gceTransparent = -1;
    }
    if (delays.empty()) return 0;

    out->width = ow;
    out->height = oh;
    out->frame_count = (int)delays.size();
    out->rgba = (uint8_t*)std::malloc(frames.size());
    out->delays_ms = (int*)std::malloc(delays.size() * sizeof(int));
    if (!out->rgba || !out->delays_ms) { logo_gif_free(out); return 0; }
    std::memcpy(out->rgba, frames.data(), frames.size());
    std::memcpy(out->delays_ms, delays.data(), delays.size() * sizeof(int));
    return 1;
}

void logo_gif_free(logo_gif* gif) {
    if (!gif) return;
    std::free(gif->rgba);
    std::free(gif->delays_ms);
    *gif = logo_gif{};
}

int logo_gif_prepare(logo_gif* g, int clearMode, float padFraction) {
    if (!g || !g->rgba || g->width <= 0 || g->height <= 0 || g->frame_count <= 0) return 0;
    const int w = g->width, h = g->height, n = g->frame_count;
    const size_t fb = (size_t)w * h * 4;
    if (clearMode > 0) logo_remove_background_frames(g->rgba, g->rgba, w, h, n, clearMode == 2 ? 1 : 0);
    // One box around what's visible in any frame, so the logo doesn't jump around.
    int minX = w, minY = h, maxX = -1, maxY = -1;
    for (int f = 0; f < n; ++f) {
        const uint8_t* px = g->rgba + fb * f;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                if (px[((size_t)y * w + x) * 4 + 3] > 8) {
                    minX = std::min(minX, x); maxX = std::max(maxX, x);
                    minY = std::min(minY, y); maxY = std::max(maxY, y);
                }
    }
    if (maxX < minX) { minX = 0; minY = 0; maxX = w - 1; maxY = h - 1; }
    const int cw = maxX - minX + 1, ch = maxY - minY + 1;
    const int pad = (int)(std::max(cw, ch) * std::max(0.0f, padFraction));
    const int ow = cw + pad * 2, oh = ch + pad * 2;
    const size_t ob = (size_t)ow * oh * 4;
    uint8_t* out = (uint8_t*)std::calloc((size_t)n, ob);
    if (!out) return 0;
    for (int f = 0; f < n; ++f) {
        const uint8_t* px = g->rgba + fb * f;
        uint8_t* fo = out + ob * f;
        for (int y = 0; y < ch; ++y) {
            const uint8_t* s = px + ((size_t)(y + minY) * w + minX) * 4;
            uint8_t* d = fo + ((size_t)(y + pad) * ow + pad) * 4;
            for (int x = 0; x < cw; ++x, s += 4, d += 4) {
                const unsigned al = s[3];
                d[0] = (uint8_t)((s[0] * al + 127) / 255);
                d[1] = (uint8_t)((s[1] * al + 127) / 255);
                d[2] = (uint8_t)((s[2] * al + 127) / 255);
                d[3] = (uint8_t)al;
            }
        }
    }
    std::free(g->rgba);
    g->rgba = out;
    g->width = ow;
    g->height = oh;
    return 1;
}

int logo_gif_frame_at(const int* delays, int count, double ms) {
    if (!delays || count <= 1) return 0;
    double total = 0;
    for (int i = 0; i < count; ++i) total += delays[i];
    if (total <= 0) return 0;
    double t = std::fmod(std::max(0.0, ms), total);
    for (int i = 0; i < count; ++i) {
        if (t < delays[i]) return i;
        t -= delays[i];
    }
    return count - 1;
}

} // extern "C"
