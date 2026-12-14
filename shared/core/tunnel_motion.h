// tunnel_motion.h: the Contour Tunnel style's running state (how far it has flown, how far it has
// twisted, transient kicks). Mirrored in Sources/DropocalypseCore/TunnelMotion.swift.
//
// The style is driven by everything except the bass: mids and highs set the cruising speed and
// twist rate, and a sudden jump in mids/highs (a snare, clap, hi-hat roll, vocal hit) is a
// "transient" that kicks the speed and twist and, every few hits, steps the band colors.
// The bass is deliberately not an input, so kicks and sub-bass never move it.
#pragma once

#include <cmath>

struct TunnelMotion {
    float travel = 0;   // forward distance, in bands (the shader adds it to each pixel's depth)
    float twist = 0;    // radians the whole tunnel has turned
    float hit = 0;      // transient envelope, 1 on a hit, fading over ~0.2 s
    float color = 0;    // palette step; the shader uses floor(color), +0.25 per transient
    float slow = 0;     // baseline of mids/highs, for spotting transients
    float cooldown = 0; // seconds until another transient can fire
    int hits = 0;       // transients so far (for tests and the log)

    static constexpr float kTransientRise = 0.2f;   // jump above the recent average that counts
    static constexpr float kTransientGap = 0.12f;   // shortest time between two transients (s)

    void update(float dt, float mid, float treble) {
        if (!(dt > 0)) return;
        if (dt > 0.1f) dt = 0.1f;
        mid = mid < 0 ? 0 : (mid > 1.5f ? 1.5f : mid);
        treble = treble < 0 ? 0 : (treble > 1.5f ? 1.5f : treble);

        const float mt = mid * 0.6f + treble * 0.4f;
        const float rise = mt - slow;
        // The baseline catches up with a rise in ~0.1 s and lets go slowly, so a held loud
        // passage is one transient but each new snare or clap after a dip is another.
        const float rate = (mt > slow ? 20.0f : 3.0f) * dt;
        slow += (mt - slow) * (rate < 1 ? rate : 1);
        cooldown -= dt;
        if (rise > kTransientRise && cooldown <= 0) {
            hit = 1;
            color += 0.25f;
            if (color >= 6) color -= 6;
            cooldown = kTransientGap;
            ++hits;
        }
        hit *= std::exp(-dt * 5);

        // Always moving and always turning, even in silence; mids/highs and transients push harder.
        travel += dt * (0.5f + mid * 0.9f + treble * 0.6f + hit * 1.8f);
        twist += dt * (0.28f + mid * 0.25f + treble * 0.55f + hit * 2.2f);
        // Keep the numbers small so the shader's float math stays precise over a long set.
        if (travel > 2048) travel -= 2048;
        if (twist > 6.2831853f) twist -= 6.2831853f;
    }
};
