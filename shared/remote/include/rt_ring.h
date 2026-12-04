#pragma once
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/// Lock-free single-producer, single-consumer (SPSC) stereo float ring buffer.
/// Safe for real-time audio callbacks: `rt_ring_write_strided` performs no locks,
/// no system calls, and no heap allocations.
typedef struct RtAudioRing RtAudioRing;

RtAudioRing* rt_ring_create(size_t capacityFloats);
void rt_ring_destroy(RtAudioRing* r);

void rt_ring_set_active(RtAudioRing* r, int active);
int rt_ring_is_active(const RtAudioRing* r);

size_t rt_ring_write_strided(RtAudioRing* r,
                             const float* left, size_t leftStride,
                             const float* right, size_t rightStride,
                             size_t frames, double sampleRate);

size_t rt_ring_drain(RtAudioRing* r, float* dst, size_t maxFloats, double* sampleRateOut);
void rt_ring_clear(RtAudioRing* r);

void rt_fence_release(void);
void rt_fence_acquire(void);

#ifdef __cplusplus
}
#endif
