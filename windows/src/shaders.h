// Dropocalypse for Windows - HLSL shaders (port of the macOS Metal shaders).
// Compiled at startup with D3DCompile. CI extracts the text between the HLSL-BEGIN / HLSL-END
// markers and compiles every entry point with fxc so shader errors fail the build.
#pragma once

static const char* kShaderSource = R"HLSL(
// HLSL-BEGIN
struct FSOut {
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0; // (0,0) = top-left
};

FSOut vs_fullscreen(uint vid : SV_VertexID) {
    float2 p = float2((vid << 1) & 2, vid & 2);
    FSOut o;
    o.pos = float4(p * 2.0 - 1.0, 0.0, 1.0);
    o.uv = float2(p.x, 1.0 - p.y);
    return o;
}

Texture2D tex0 : register(t0);
Texture2D tex1 : register(t1);  // final composite: the MilkDrop picture
SamplerState sampZero : register(s0);  // linear, border = transparent black
SamplerState sampClamp : register(s1); // linear, clamp
SamplerState sampMip : register(s2);   // trilinear, border = transparent black

// ---------------------------------------------------------------- feedback warp

cbuffer WarpCB : register(b0) {
    float aspect;
    float time;
    float zoom;
    float rotation;
    float warpAmount;
    float warpScale;
    float warpSpeed;
    float decay;
    float driftX;
    float driftY;
    float kaleido;
    float hueShift;
    float plasma;
    float bass;
    float mid;
    float treble;
    float texelX;
    float texelY;
    int   mirror;
    float generative; // 0 off, 1 = Full Kaleidoscope field mixed over the feedback
    float chrome;     // 0 off, 1 = Liquid Chrome field replaces the feedback
    float chromeHue;
    float tunnel;       // 0 off, 1 = Contour Tunnel field replaces the feedback
    float tunnelTravel; // TunnelMotion (shared/core/tunnel_motion.h)
    float tunnelTwist;
    float tunnelHit;
    float tunnelColor;
    float warpPad0;
};

// Liquid Chrome: a flowing height field shaded like polished metal reflecting a studio sky.
float chromeHeight(float2 p, float t) {
    float2 q = p + 0.35 * float2(sin(p.y * 1.7 + t * 1.3), cos(p.x * 1.4 - t * 1.1));
    float h = sin(q.x * 2.1 + t) * cos(q.y * 1.8 - t * 0.8)
            + 0.5 * sin(length(q) * 3.2 - t * 2.0 - bass * 1.5)
            + 0.25 * sin((q.x - q.y) * 4.0 + t * 1.7 + mid * 2.0);
    return h * (0.55 + bass * 0.6);
}

float3 chromeField(float2 uv) {
    float2 p = (uv - 0.5) * float2(max(aspect, 0.05), 1.0) * 2.2;
    float t = time * 0.35;
    const float e = 0.01;
    float h = chromeHeight(p, t);
    float hx = chromeHeight(p + float2(e, 0.0), t);
    float hy = chromeHeight(p + float2(0.0, e), t);
    float3 n = normalize(float3((h - hx) / e * 0.35, (h - hy) / e * 0.35, 1.0));
    float3 r = reflect(float3(0.0, 0.0, -1.0), n);
    float3 tint = 0.5 + 0.5 * cos(6.2831853 * (chromeHue + float3(0.0, 0.33, 0.67)));
    float3 sky = lerp(float3(0.03, 0.03, 0.05), float3(0.92, 0.95, 1.0), smoothstep(-0.15, 0.7, r.y));
    float horizon = exp(-pow((r.y - 0.08) * 8.0, 2.0));
    float3 col = sky * lerp(float3(1.0, 1.0, 1.0), tint, 0.35) + horizon * lerp(float3(1.0, 1.0, 1.0), tint, 0.6) * 1.2;
    col += pow(1.0 - saturate(n.z), 1.5) * tint * 0.8;
    col += pow(saturate(r.x * 0.5 + r.y * 0.8), 24.0) * 1.5;
    return col * (0.85 + bass * 0.3);
}

// Full Kaleidoscope: a mandala that fills the frame. Four-way mirror always;
// a diagonal fold fades in and out so the same picture sometimes reads as eight-way.
// Bass pulses and turns it. Mids and highs raise the detail. Keep in step with ShaderSource.swift.
float hash21(float2 p) {
    float3 p3 = frac(float3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return frac((p3.x + p3.y) * p3.z);
}

float vnoise(float2 p) {
    float2 i = floor(p);
    float2 f = frac(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + float2(1.0, 0.0));
    float c = hash21(i + float2(0.0, 1.0));
    float d = hash21(i + float2(1.0, 1.0));
    return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y);
}

float fbm(float2 p) {
    float v = 0.0;
    float a = 0.5;
    v += a * vnoise(p); p = p * 2.02 + float2(1.7, 9.2); a *= 0.5;
    v += a * vnoise(p); p = p * 2.02 + float2(1.7, 9.2); a *= 0.5;
    v += a * vnoise(p); p = p * 2.02 + float2(1.7, 9.2); a *= 0.5;
    v += a * vnoise(p);
    return v;
}

float3 neonPalette(float t) {
    t = frac(t) * 5.0;
    float i = floor(t);
    float f = smoothstep(0.0, 1.0, frac(t));
    float3 a = float3(0.0, 0.96, 1.0);
    float3 b = float3(1.0, 0.04, 0.58);
    if (i < 1.0) { a = float3(0.0, 0.96, 1.0); b = float3(1.0, 0.04, 0.58); }
    else if (i < 2.0) { a = float3(1.0, 0.04, 0.58); b = float3(0.12, 0.28, 1.0); }
    else if (i < 3.0) { a = float3(0.12, 0.28, 1.0); b = float3(1.0, 0.68, 0.05); }
    else if (i < 4.0) { a = float3(1.0, 0.68, 0.05); b = float3(0.48, 1.0, 0.10); }
    else { a = float3(0.48, 1.0, 0.10); b = float3(0.0, 0.96, 1.0); }
    return lerp(a, b, f);
}

float3 kaleidoField(float2 uv) {
    float2 p = (uv - 0.5) * float2(max(aspect, 0.05), 1.0);
    float spin = time * 0.07 + bass * 0.22;
    float cs = cos(spin);
    float sn = sin(spin);
    p = float2(cs * p.x - sn * p.y, sn * p.x + cs * p.y) / (1.0 + bass * 0.28);

    float2 p4 = abs(p);
    float2 p8 = float2(min(p4.x, p4.y), max(p4.x, p4.y));
    float eight = saturate(0.5 + 0.5 * sin(time * 0.19) + mid * 0.45);
    p = lerp(p4, p8, smoothstep(0.2, 0.85, eight));

    float2 q = p;
    float wt = time * (0.32 + mid * 0.25);
    float amp = 0.07 + treble * 0.09;
    q += amp * float2(sin(p.y * (3.1 + mid * 4.0) + wt), cos(p.x * (2.6 + treble * 5.0) - wt * 0.85));

    float detail = 2.1 + mid * 2.8 + treble * 4.2;
    float n = fbm(q * detail + time * 0.06);
    float n2 = fbm(q.yx * (detail * 1.85) - time * 0.09 + 3.7);

    float cells = 3.2 + mid * 4.5 + treble * 3.5;
    float2 cell = abs(frac(q * cells) - 0.5);
    float tile = smoothstep(0.48, 0.16, max(cell.x, cell.y));
    float grid = smoothstep(0.08, 0.0, min(cell.x, cell.y));
    float r = length(p4);
    float rings = pow(abs(sin(r * (7.5 + treble * 10.0) - time * (0.55 + bass * 0.8))), 10.0);

    float hueT = n * 0.62 + n2 * 0.28 + time * 0.02 + r * 0.06 + mid * 0.12;
    float3 col = neonPalette(hueT);
    float3 alt = neonPalette(hueT + 0.38 + treble * 0.1);
    col = lerp(col, alt, saturate(tile * 0.9 + rings * 0.65));
    col *= 0.42 + n * 0.85 + n2 * 0.45 + tile * 0.55;
    col += alt * rings * 0.9;
    col += neonPalette(0.02 + bass * 0.04) * grid * 0.35;
    float axis = exp(-min(p4.x, p4.y) * (7.0 - bass * 2.0));
    col += neonPalette(0.52) * axis * (0.22 + bass * 0.18) * (1.0 - eight * 0.65);

    float2 centered = (uv - 0.5) * float2(max(aspect, 0.05), 1.0);
    float edge = length(centered) / max(length(float2(max(aspect, 0.05), 1.0) * 0.5), 0.001);
    col *= lerp(1.2, 0.22, smoothstep(0.22, 1.0, edge));
    return col * (0.9 + bass * 0.45);
}

float tmod(float x, float y) { return x - y * floor(x / y); }

// Contour Tunnel: nested, warped contour bands with thick black outlines, flying toward a
// wandering vanishing point. It always travels forward and twists. Mids bend the walls, highs
// add fine ripples, transients (tunnelHit) kick it and every few hits step the colors.
// The bass is never used. tunnelTravel / tunnelTwist / tunnelColor come from TunnelMotion.
float3 tunnelPalette(float fam, float i) {
    if (fam < 0.5) {         // candy: pink, blue, orange, violet, gold, red
        if (i < 0.5) return float3(1.0, 0.06, 0.55);
        if (i < 1.5) return float3(0.10, 0.32, 1.0);
        if (i < 2.5) return float3(1.0, 0.45, 0.0);
        if (i < 3.5) return float3(0.58, 0.12, 1.0);
        if (i < 4.5) return float3(1.0, 0.84, 0.0);
        return float3(1.0, 0.10, 0.18);
    } else if (fam < 1.5) {  // acid: lime, yellow, cyan, green, teal, chartreuse
        if (i < 0.5) return float3(0.55, 1.0, 0.0);
        if (i < 1.5) return float3(1.0, 0.95, 0.0);
        if (i < 2.5) return float3(0.0, 0.88, 1.0);
        if (i < 3.5) return float3(0.05, 1.0, 0.38);
        if (i < 4.5) return float3(0.0, 0.72, 0.62);
        return float3(0.82, 1.0, 0.18);
    }
    // neon: cyan, magenta, lime, blue, purple, sky
    if (i < 0.5) return float3(0.0, 1.0, 0.92);
    if (i < 1.5) return float3(1.0, 0.0, 0.78);
    if (i < 2.5) return float3(0.6, 1.0, 0.0);
    if (i < 3.5) return float3(0.12, 0.3, 1.0);
    if (i < 4.5) return float3(0.66, 0.1, 1.0);
    return float3(0.0, 0.66, 1.0);
}

float3 tunnelBandColor(float band, float famT, float colorStep) {
    // Neighbouring bands never share a color: the step is 1 plus a jitter of 0 or 2 (mod 6).
    float jitter = floor(hash21(float2(band, 7.31)) * 2.0) * 2.0;
    float i = tmod(band + jitter + floor(colorStep), 6.0);
    float fam = tmod(floor(famT), 3.0);
    // Changing palettes: bands flip one by one to the next palette (never a muddy mix).
    float next = step(hash21(float2(band, 3.17)), (frac(famT) - 0.8) / 0.2);
    return tunnelPalette(tmod(fam + next, 3.0), i);
}

// Where along the tunnel the point q (relative to the vanishing point) is, in bands.
// Whole numbers are the outlines; it grows toward the vanishing point. depth = -log(radius).
float tunnelDepthV(float2 q, float t, float m, float h, float travel, float twist, float hitAmt) {
    float r = max(length(q), 1e-4);
    float depth = -log(r);
    const float dens = 5.5;                        // bands per unit of depth
    float w0 = depth * dens + travel;              // this point's place along the tunnel
    // The tunnel turns as a whole and corkscrews: deeper rings are turned further.
    float ang = atan2(q.y, q.x) + twist + depth * (0.6 + 0.4 * sin(t * 0.11));
    float2 ring = float2(cos(ang), sin(ang));
    // Wall shape: squarish lobes, a slow bend (mids), fine ripples (highs), lumpy noise.
    float shape = 0.17 * cos(ang * 4.0)
                + (0.06 + m * 0.22) * sin(ang * 3.0 + w0 * 0.45 + t * 0.6)
                + (0.012 + h * 0.07) * sin(ang * 9.0 - w0 * 1.3 + t * 2.4)
                + (vnoise(ring * 1.7 + float2(w0 * 0.23, w0 * -0.17)) - 0.5) * (0.3 + m * 0.25)
                + hitAmt * 0.1 * sin(ang * 5.0 + w0 * 0.8);
    return (depth + shape) * dens + travel;
}

float3 tunnelField(float2 uv, float asp, float t, float midIn, float trebleIn, float texY, float hue,
                 float travel, float twist, float hitAmt, float colorStep) {
    asp = max(asp, 0.05);
    float2 p = (uv - 0.5) * float2(asp, 1.0);
    float m = clamp(midIn, 0.0, 1.5);
    float h = clamp(trebleIn, 0.0, 1.5);

    // The vanishing point wanders around the middle.
    float2 vp = float2(sin(t * 0.21) * 0.10 + sin(t * 0.53 + 1.3) * 0.04,
                   cos(t * 0.17) * 0.07 + sin(t * 0.47) * 0.03);
    float2 q = p - vp;
    float v = tunnelDepthV(q, t, m, h, travel, twist, hitAmt);
    float band = floor(v);
    float f = v - band;
    float fw = max(fwidth(v), 1e-4);
    float famT = hue * 3.0;
    float px = 1.0 / max(720.0 * texY, 1e-3);      // one pixel at 720p, in screen units

    float3 col = tunnelBandColor(band, famT, colorStep);

    // Each band is a layer under the one outside it (closer to the viewer). That closer layer
    // casts a soft drop shadow down and to the right onto this one, wider for nearer layers.
    float off = 0.04 * min(1.0, 0.2 + length(q) * 1.3);
    float vs = tunnelDepthV(q + float2(-0.6, -0.8) * off, t, m, h, travel, twist, hitAmt);
    float lit = smoothstep(band - 0.6, band + 0.02, vs);
    // Fade the shadows out where the bands get too thin to show them (near the vanishing point).
    col *= lerp(0.3, 1.0, max(lit, smoothstep(0.08, 0.3, fw)));
    // A little extra darkness tucked right under every outline, and toward the far end.
    col *= 0.78 + 0.22 * smoothstep(0.0, 0.3, f);
    col *= 1.0 - 0.25 * smoothstep(1.2, 3.2, -log(max(length(q), 1e-4)));

    // Thick black outlines, the same width on screen at any distance (about 5 px at 720p).
    float lineV = 2.6 * px * fw;
    float d = min(f, 1.0 - f);
    float ink = 1.0 - smoothstep(lineV - fw * 0.7, lineV + fw * 0.7, d);

    // Near the vanishing point the bands get thinner than a few pixels: melt them into a glow.
    float dense = smoothstep(0.18, 0.5, fw);
    float3 core = tunnelBandColor(floor(travel) + 3.0, famT, colorStep) * 0.9;
    col = lerp(col, core, dense);
    ink *= 1.0 - dense;

    // Soft diagonal light and shadow sweeping across the whole frame.
    float s = dot(p, float2(0.85, -0.53)) * 2.2 + t * 0.16;
    col *= 1.0 - 0.22 * smoothstep(0.25, 1.0, sin(s * 3.14159));
    col *= 1.0 + 0.16 * smoothstep(0.6, 1.0, sin(s * 1.9 + 2.1));

    col = lerp(col, float3(0.012, 0.01, 0.02), ink);
    return col * (1.0 + hitAmt * 0.18);
}

float3 hueRotate(float3 c, float a) {
    const float3 k = float3(0.57735027, 0.57735027, 0.57735027);
    float ca = cos(a);
    return c * ca + cross(k, c) * sin(a) + k * dot(k, c) * (1.0 - ca);
}

float4 fs_warp(FSOut i) : SV_Target {
    if (chrome >= 0.999) {
        return float4(max(chromeField(float2(i.uv.x, 1.0 - i.uv.y)), float3(0.0, 0.0, 0.0)), 1.0);
    }
    if (tunnel >= 0.999) {
        return float4(max(tunnelField(i.uv, aspect, time, mid, treble, texelY, chromeHue, tunnelTravel, tunnelTwist, tunnelHit, tunnelColor), float3(0.0, 0.0, 0.0)), 1.0);
    }

    float2 p = i.uv - 0.5;
    p.x *= aspect;

    if (mirror == 1) {
        p.x = abs(p.x);
    } else if (mirror == 2) {
        p = abs(p);
    }

    if (kaleido > 0.5) {
        float r = length(p);
        float a = atan2(p.y, p.x);
        float seg = 6.2831853 / kaleido;
        a = fmod(a + 25.1327412, seg);
        a = abs(a - seg * 0.5);
        p = r * float2(cos(a), sin(a));
    }

    if (abs(rotation) > 1e-5) {
        float ca = cos(rotation);
        float sa = sin(rotation);
        p = float2(ca * p.x - sa * p.y, sa * p.x + ca * p.y);
    }
    p /= zoom;

    if (warpAmount != 0.0) {
        float t = time * warpSpeed;
        p += warpAmount * float2(sin(p.y * warpScale + t), cos(p.x * warpScale * 1.13 - t * 0.87));
    }
    p -= float2(driftX, driftY);

    p.x /= aspect;
    float2 uv = p + 0.5;

    float2 tx = float2(texelX, texelY);
    float3 c = tex0.Sample(sampZero, uv).rgb * 0.6
             + (tex0.Sample(sampZero, uv + float2(tx.x, 0.0)).rgb
              + tex0.Sample(sampZero, uv - float2(tx.x, 0.0)).rgb
              + tex0.Sample(sampZero, uv + float2(0.0, tx.y)).rgb
              + tex0.Sample(sampZero, uv - float2(0.0, tx.y)).rgb) * 0.1;

    c = (abs(hueShift) > 1e-5 ? hueRotate(c, hueShift) : c) * decay;

    if (plasma > 0.0) {
        float2 q = (i.uv - 0.5) * float2(aspect, 1.0) * 3.0;
        float v = sin(q.x + time)
                + sin(q.y * 1.3 - time * 0.7)
                + sin((q.x + q.y) * 0.8 + time * 1.1)
                + sin(length(q) * 2.0 - time * 1.5);
        float3 pc = 0.5 + 0.5 * cos(float3(0.0, 2.1, 4.2) + v * 1.2 + time * 0.3);
        c += pc * plasma * (0.15 + bass) * 0.04;
    }

    if (generative > 0.001) {
        float3 gen = kaleidoField(i.uv);
        c = lerp(c, max(c, float3(0.0, 0.0, 0.0)) * 0.42 + gen, saturate(generative));
    }

    // uv runs top to bottom; flip so the chrome's sky is up.
    if (chrome > 0.001) c = lerp(c, chromeField(float2(i.uv.x, 1.0 - i.uv.y)), saturate(chrome));
    if (tunnel > 0.001) c = lerp(c, tunnelField(i.uv, aspect, time, mid, treble, texelY, chromeHue, tunnelTravel, tunnelTwist, tunnelHit, tunnelColor), saturate(tunnel));

    return float4(max(c, float3(0.0, 0.0, 0.0)), 1.0);
}

// ---------------------------------------------------------------- waveforms, bars, dots

struct GeomIn {
    float2 pos : POSITION;
    float4 color : COLOR;
};

struct GeomOut {
    float4 pos : SV_Position;
    float4 color : COLOR;
};

GeomOut vs_geom(GeomIn v) {
    GeomOut o;
    o.pos = float4(v.pos, 0.0, 1.0);
    o.color = v.color;
    return o;
}

float4 fs_geom(GeomOut i) : SV_Target {
    return float4(i.color.rgb * i.color.a, i.color.a);
}

// GPU expansion of the simple wave styles. The CPU uploads the 512 wave samples
// and 48 band levels; this shader builds the same quads the CPU polyline used to.
cbuffer SignalCB : register(b3) {
    float sigAspect;
    float sigRadius;
    float sigAmplitude;
    float sigRotation;
    float sigHalfWidth;
    float sigHue0;
    float sigSaturation;
    float sigAlpha;
    float sigP0;
    float sigP1;
    float sigP2;
    float sigP3;
    int sigMode;
    int sigCount;
    int sigStride;
    int sigOffset;
    int sigClosed;
    int sigSide;
    int sigPad0;
    int sigPad1;
};
Buffer<float> sigSamples : register(t1);

float sigLoad(int i) { return sigSamples[clamp(i, 0, 559)]; }
float sigWave(int i) { return sigLoad(i); }
float sigBand(int i) { return sigLoad(512 + i); }

float3 sigHsv(float h, float s, float v) {
    float hh = frac(h) * 6.0;
    int i = (int)floor(hh) % 6;
    float f = frac(hh);
    float p = v * (1.0 - s);
    float q = v * (1.0 - s * f);
    float t = v * (1.0 - s * (1.0 - f));
    if (i <= 0) return float3(v, t, p);
    if (i == 1) return float3(q, v, p);
    if (i == 2) return float3(p, v, t);
    if (i == 3) return float3(p, q, v);
    if (i == 4) return float3(t, p, v);
    return float3(v, p, q);
}

float4 sigColor(float frac) {
    return float4(sigHsv(sigHue0 + frac * 0.35, sigSaturation, 1.0), sigAlpha);
}

float2 sigRing(int i) {
    int n = max(sigCount, 1);
    float w = sigWave(sigOffset + i * sigStride);
    if (sigClosed != 0 && i >= n - 24) {
        float k = float(i - (n - 24)) / 24.0;
        w += (sigWave(sigOffset) - w) * k;
    }
    float a = float(i) / float(n) * 6.28318530718 + sigRotation;
    float r = max(0.0, sigRadius + w * sigAmplitude);
    return float2(cos(a), sin(a)) * r;
}

float2 sigLine(int i) {
    float den = float(max(sigCount - 1, 1));
    float x = sigP0 + float(i) / den * sigP1;
    return float2(x, sigWave(sigOffset + i * sigStride) * sigP2);
}

float2 sigVertical(int i) {
    float den = float(max(sigCount - 1, 1));
    float y = sigP0 + float(i) / den * sigP1;
    float x = float(sigSide) * sigP2 + sigWave(sigOffset + i * sigStride) * sigP3;
    return float2(x, y);
}

float2 sigLissa(int j) {
    int i = j * 2;
    return float2(sigWave(i) * sigP0, sigWave(i + 23) * sigP0);
}

float2 sigPoint(int i) {
    if (sigMode == 4) return sigLissa(i);
    if (sigMode == 1 && sigSide != 0) return sigVertical(i);
    if (sigMode == 1 && sigClosed == 0) return sigLine(i);
    return sigRing(i);
}

int sigCorner(uint c) {
    if (c == 0 || c == 3) return 0;
    if (c == 1) return 1;
    if (c == 2 || c == 4) return 2;
    return 3;
}

GeomOut vs_signal(uint vid : SV_VertexID) {
    uint corner = vid % 6;
    uint seg = vid / 6;
    float2 q[4];
    float4 col;
    if (sigMode == 2) {
        float slot = sigP0 / float(max(sigCount, 1));
        float x0 = -sigP0 * 0.5 + float(seg) * slot + slot * 0.15;
        float x1 = x0 + slot * 0.7;
        float y0 = -0.98;
        float y1 = y0 + 0.02 + sigBand((int)seg) * sigP1;
        q[0] = float2(x0, y0); q[1] = float2(x1, y0); q[2] = float2(x1, y1); q[3] = float2(x0, y1);
        col = sigColor(float(seg) / float(max(sigCount, 1)));
    } else if (sigMode == 5) {
        uint dot = vid / 24;
        uint tri = (vid % 24) / 3;
        uint corn = (vid % 24) % 3;
        int arm = (int)dot / 48;
        int bi = (int)dot % 48;
        float frac = float(bi) / 48.0;
        float ang = float(bi) * 0.33 + float(arm) * 2.09439510239 + sigRotation;
        float rr = sigP0 + frac * sigP1;
        float rad = 0.006 + sigBand(bi) * sigP2;
        float2 c = float2(cos(ang), sin(ang)) * rr;
        float a0 = float(tri) / 8.0 * 6.28318530718;
        float a1 = float(tri + 1) / 8.0 * 6.28318530718;
        float2 p = corn == 0 ? c : (corn == 1 ? c + float2(cos(a0), sin(a0)) * rad
                                              : c + float2(cos(a1), sin(a1)) * rad);
        p.x /= sigAspect;
        GeomOut o;
        o.pos = float4(p, 0.0, 1.0);
        o.color = sigColor(frac + float(arm) * 0.2);
        return o;
    } else if (sigMode == 3) {
        float frac = float(seg) / float(max(sigCount, 1));
        float ang = (sigSide == 0 ? frac : -frac) * 3.14159265359 + 1.57079632679 + sigRotation;
        float2 dir = float2(cos(ang), sin(ang));
        float len = 0.03 + sigBand((int)seg) * sigP1;
        float2 a = dir * sigRadius;
        float2 b = dir * (sigRadius + len);
        float2 d = b - a;
        float L = max(length(d), 1e-6);
        float2 nrm = float2(-d.y, d.x) / L * sigHalfWidth;
        q[0] = a + nrm; q[1] = b + nrm; q[2] = b - nrm; q[3] = a - nrm;
        col = sigColor(frac);
    } else {
        int i0 = (int)seg;
        int i1 = (sigClosed != 0 && (int)seg == sigCount - 1) ? 0 : i0 + 1;
        float2 a = sigPoint(i0);
        float2 b = sigPoint(i1);
        float2 d = b - a;
        float L = max(length(d), 1e-6);
        float2 nrm = float2(-d.y, d.x) / L * sigHalfWidth;
        q[0] = a + nrm; q[1] = b + nrm; q[2] = b - nrm; q[3] = a - nrm;
        float denom = float(max(sigCount, 1));
        col = sigColor(float(i0) / denom);
    }
    float2 p = q[sigCorner(corner)];
    p.x /= sigAspect;
    GeomOut o;
    o.pos = float4(p, 0.0, 1.0);
    o.color = col;
    return o;
}

// ---------------------------------------------------------------- final composite

cbuffer PresentCB : register(b1) {
    float flash;
    float vignette;
    float brightness;
    float milkMix;     // 0 = our picture, 1 = the MilkDrop preset (tex1)
    float glitch;      // 0 off, 1 = VHS tape damage (Glitch VHS)
    float glitchTime;
    float glitchPulse; // jumps on the beat, then fades
    float presentPad;
};

float3 presentBase(float2 uv) {
    if (milkMix <= 0.001) return tex0.Sample(sampClamp, uv).rgb;
    if (milkMix >= 0.999) return tex1.Sample(sampClamp, uv).rgb;
    return lerp(tex0.Sample(sampClamp, uv).rgb, tex1.Sample(sampClamp, uv).rgb, milkMix);
}

float glitchHash(float2 p) { return frac(sin(dot(p, float2(127.1, 311.7))) * 43758.5453); }

float4 fs_present(FSOut i) : SV_Target {
    float3 base;
    if (glitch > 0.001) {
        // Tape wobble, torn bands that jump sideways on the beat, colour fringes, scanlines, grain.
        float2 uv = i.uv;
        uv.x += sin(uv.y * 28.0 + glitchTime * 5.0) * 0.0022 * glitch;
        float band = floor(uv.y * 36.0), tick = floor(glitchTime * 14.0);
        if (glitchHash(float2(band, tick)) > 1.0 - glitch * (0.05 + 0.35 * glitchPulse))
            uv.x += (glitchHash(float2(tick, band)) - 0.5) * 0.12 * (0.3 + glitchPulse) * glitch;
        float off = (0.0025 + 0.018 * glitchPulse) * glitch;
        base = float3(presentBase(uv + float2(off, 0.0)).r, presentBase(uv).g, presentBase(uv - float2(off, 0.0)).b);
        base *= 1.0 - 0.16 * glitch * (0.5 + 0.5 * sin(i.uv.y * 1100.0));
        base = max(base + (glitchHash(i.uv * 917.0 + glitchTime) - 0.5) * 0.07 * glitch, 0.0);
    } else {
        base = presentBase(i.uv);
    }
    float3 c = base * brightness;
    float2 p = i.uv - 0.5;
    c *= 1.0 - vignette * dot(p, p) * 2.0;
    c += flash * 0.18;
    c = c / (1.0 + c * 0.25);
    return float4(saturate(c), 1.0);
}

// ---------------------------------------------------------------- logo

cbuffer LogoCB : register(b2) {
    float cx;
    float cy;
    float hx;
    float hy;
    float logoRotation;
    float logoAspect;
    float opacity;
    float mipBias;
    float tintR;
    float tintG;
    float tintB;
    float tintAmount;
};

struct LogoOut {
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
};

LogoOut vs_logo(uint vid : SV_VertexID) {
    float2 corner = float2((vid & 1) ? 1.0 : -1.0, (vid & 2) ? 1.0 : -1.0);
    float2 local = corner * float2(hx, hy);
    float c = cos(logoRotation);
    float s = sin(logoRotation);
    float2 p = float2(c * local.x - s * local.y, s * local.x + c * local.y) + float2(cx, cy);
    LogoOut o;
    o.pos = float4(p.x / logoAspect, p.y, 0.0, 1.0);
    o.uv = float2(corner.x * 0.5 + 0.5, 0.5 - corner.y * 0.5);
    return o;
}

float4 fs_logo(LogoOut i) : SV_Target {
    float4 c = tex0.SampleBias(sampMip, i.uv, mipBias); // premultiplied alpha
    float3 tinted = lerp(c.rgb, float3(tintR, tintG, tintB) * c.a, tintAmount);
    return float4(tinted, c.a) * opacity;
}
// HLSL-END
)HLSL";
