#include "rt_ring.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <new>

struct RtAudioRing {
    float* buf = nullptr;
    size_t capacity = 0;   // power of two, in floats (always even)
    size_t mask = 0;

    alignas(64) std::atomic<uint64_t> writeIdx{0};
    alignas(64) std::atomic<uint64_t> readIdx{0};
    alignas(64) std::atomic<int> active{0};
    alignas(64) std::atomic<double> sampleRate{0.0};

    ~RtAudioRing() { delete[] buf; }
};

extern "C" {

RtAudioRing* rt_ring_create(size_t capacityFloats) {
    size_t cap = 4096;
    while (cap < capacityFloats && cap < (size_t(1) << 24)) cap <<= 1;
    auto* r = new (std::nothrow) RtAudioRing();
    if (!r) return nullptr;
    r->buf = new (std::nothrow) float[cap];
    if (!r->buf) { delete r; return nullptr; }
    r->capacity = cap;
    r->mask = cap - 1;
    return r;
}

void rt_ring_destroy(RtAudioRing* r) {
    delete r;
}

void rt_ring_set_active(RtAudioRing* r, int active) {
    if (!r) return;
    r->active.store(active ? 1 : 0, std::memory_order_release);
}

int rt_ring_is_active(const RtAudioRing* r) {
    if (!r) return 0;
    return r->active.load(std::memory_order_acquire);
}

size_t rt_ring_write_strided(RtAudioRing* r,
                             const float* left, size_t leftStride,
                             const float* right, size_t rightStride,
                             size_t frames, double sampleRate) {
    if (!r || !left || !right || frames == 0) return 0;
    if (!r->active.load(std::memory_order_acquire)) return 0;

    const uint64_t w = r->writeIdx.load(std::memory_order_relaxed);
    const uint64_t rd = r->readIdx.load(std::memory_order_acquire);
    const uint64_t used = w - rd;
    if (used >= r->capacity) return 0;

    const size_t availFrames = (size_t)((r->capacity - used) / 2);
    const size_t n = std::min(frames, availFrames);
    if (n == 0) return 0;

    r->sampleRate.store(sampleRate, std::memory_order_relaxed);
    const size_t mask = r->mask;
    float* dst = r->buf;
    if (leftStride == 2 && rightStride == 2 && right == left + 1) {
        // Fast path: already interleaved stereo — copy in 1 or 2 contiguous memcpy calls.
        const size_t floats = n * 2;
        const size_t start = (size_t)(w & mask);
        const size_t first = std::min(floats, r->capacity - start);
        std::memcpy(dst + start, left, first * sizeof(float));
        if (floats > first) {
            std::memcpy(dst, left + first, (floats - first) * sizeof(float));
        }
    } else {
        uint64_t pos = w;
        for (size_t i = 0; i < n; ++i) {
            dst[(size_t)(pos & mask)] = left[i * leftStride];
            dst[(size_t)((pos + 1) & mask)] = right[i * rightStride];
            pos += 2;
        }
    }
    r->writeIdx.store(w + (uint64_t)(n * 2), std::memory_order_release);
    return n;
}

size_t rt_ring_drain(RtAudioRing* r, float* dst, size_t maxFloats, double* sampleRateOut) {
    if (!r || !dst || maxFloats < 2) return 0;
    const uint64_t rd = r->readIdx.load(std::memory_order_relaxed);
    const uint64_t w = r->writeIdx.load(std::memory_order_acquire);
    const uint64_t avail = w - rd;
    if (avail < 2) return 0;

    const size_t want = (size_t)std::min<uint64_t>(avail, maxFloats) & ~size_t(1);
    if (want == 0) return 0;

    if (sampleRateOut) *sampleRateOut = r->sampleRate.load(std::memory_order_relaxed);
    const size_t start = (size_t)(rd & r->mask);
    const size_t first = std::min(want, r->capacity - start);
    std::memcpy(dst, r->buf + start, first * sizeof(float));
    if (want > first) {
        std::memcpy(dst + first, r->buf, (want - first) * sizeof(float));
    }
    r->readIdx.store(rd + want, std::memory_order_release);
    return want;
}

void rt_ring_clear(RtAudioRing* r) {
    if (!r) return;
    const uint64_t w = r->writeIdx.load(std::memory_order_acquire);
    r->readIdx.store(w, std::memory_order_release);
}

void rt_fence_release(void) { std::atomic_thread_fence(std::memory_order_release); }
void rt_fence_acquire(void) { std::atomic_thread_fence(std::memory_order_acquire); }

} // extern "C"
