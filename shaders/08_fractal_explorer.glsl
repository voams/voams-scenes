// @title Fractal Explorer (Double-Float Deep Zoom)
// @desc Continuous 100,000,000x double-float deep zoom (G: auto-dive, 0: restart, scroll: zoom, drag: pan, M: mode)
// @transparent false
// @feedback false
// @zoom true
// @deep_zoom true
// @pan true
// @modes Mandelbrot | Julia | Burning Ship
// @audio true

// Emulated FP64 ("double-float") arithmetic: vec2(hi, lo) gives ~14 decimal digits of precision!
// This avoids blocky FP32 quantization past ~100,000x and stays 100% compatible with GL 3.3 Core.
vec2 df_quick_two_sum(float a, float b) {
    float s = a + b;
    float e = b - (s - a);
    return vec2(s, e);
}

vec2 df_two_sum(float a, float b) {
    float s = a + b;
    float v = s - a;
    float e = (a - (s - v)) + (b - v);
    return vec2(s, e);
}

vec2 df_split(float a) {
    const float SPLIT = 4097.0; // 2^12 + 1
    float t = a * SPLIT;
    float hi = t - (t - a);
    float lo = a - hi;
    return vec2(hi, lo);
}

vec2 df_two_prod(float a, float b) {
    float p = a * b;
    vec2 sa = df_split(a);
    vec2 sb = df_split(b);
    float err = ((sa.x * sb.x - p) + sa.x * sb.y + sa.y * sb.x) + sa.y * sb.y;
    return vec2(p, err);
}

vec2 df_add(vec2 a, vec2 b) {
    vec2 s = df_two_sum(a.x, b.x);
    vec2 t = df_two_sum(a.y, b.y);
    s.y += t.x;
    s = df_quick_two_sum(s.x, s.y);
    s.y += t.y;
    return df_quick_two_sum(s.x, s.y);
}

vec2 df_sub(vec2 a, vec2 b) {
    return df_add(a, vec2(-b.x, -b.y));
}

vec2 df_mul(vec2 a, vec2 b) {
    vec2 p = df_two_prod(a.x, b.x);
    p.y += a.x * b.y + a.y * b.x;
    return df_quick_two_sum(p.x, p.y);
}

vec2 df_abs(vec2 a) {
    return (a.x < 0.0 || (a.x == 0.0 && a.y < 0.0)) ? -a : a;
}

vec4 effect(vec2 uv) {
    vec2 p = (gl_FragCoord.xy - 0.5 * uResolution) / uResolution.y;

    // One-way continuous exponential deep zoom (1x -> 10^8x) controlled by G; press 0 to restart!
    // Loops smoothly with a quick dissolve at the seam so it feels endless.
    float cycle = fract(uOrbit.z * 0.022);
    float autoZoom = pow(1.0e8, cycle);
    float totalZoom = clamp(uZoom * autoZoom, 0.35, 1.0e8);
    float scale = 2.6 / totalZoom;

    // Slow spiral rotation during auto-dive (pauses cleanly when G is off)
    vec2 pr = p * rot2(uOrbit.z * 0.05);

    // High-precision split (hi, lo) target coordinates on fractal boundary spirals
    vec2 tx, ty;
    if (uSceneMode == 0) {
        // Mandelbrot Seahorse Valley spiral: -0.7436438870371587, +0.1318259042053120
        tx = vec2(-0.743643887, -3.71587e-10);
        ty = vec2( 0.131825904,  2.05312e-10);
    } else if (uSceneMode == 1) {
        // Julia filament spiral boundary (never zooms into a flat interior!)
        tx = vec2(0.118000000, 0.0);
        ty = vec2(0.562000000, 0.0);
    } else {
        // Burning Ship Armada
        tx = vec2(-1.762015000, 0.0);
        ty = vec2(-0.028100000, 0.0);
    }

    vec2 cx = df_add(tx, df_add(vec2(uPan.x * 2.6, 0.0), vec2(pr.x * scale, 0.0)));
    vec2 cy = df_add(ty, df_add(vec2(uPan.y * 2.6, 0.0), vec2(pr.y * scale, 0.0)));

    vec2 zx, zy;
    if (uSceneMode == 1) {
        zx = cx;
        zy = cy;
        cx = vec2(-0.74543, 0.0);
        cy = vec2( 0.11301, 0.0);
    } else {
        zx = vec2(0.0);
        zy = vec2(0.0);
    }

    int maxIter = int(clamp(120.0 + log2(max(totalZoom, 1.0)) * 20.0, 120.0, 380.0));
    float iter = 0.0;
    float trap = 1e5;
    bool escaped = false;

    for (int i = 0; i < 380; ++i) {
        if (i >= maxIter) break;
        if (uSceneMode == 2) {
            zx = df_abs(zx);
            zy = df_abs(zy);
        }
        vec2 x2 = df_mul(zx, zx);
        vec2 y2 = df_mul(zy, zy);
        float r2 = x2.x + y2.x;
        trap = min(trap, abs(r2 - 0.5));
        if (r2 > 256.0) {
            float log_zn = log(r2) * 0.5;
            float nu = log(log_zn / log(2.0)) / log(2.0);
            iter = float(i) + 1.0 - nu;
            escaped = true;
            break;
        }
        vec2 xy = df_mul(zx, zy);
        vec2 nzx = df_add(df_sub(x2, y2), cx);
        vec2 nzy = df_add(xy + xy, cy);
        zx = nzx;
        zy = nzy;
    }

    vec3 col;
    if (!escaped) {
        float inner = exp(-trap * 8.0);
        col = vec3(0.012, 0.016, 0.032) + vec3(0.16, 0.42, 0.72) * inner * (0.25 + 0.30 * uBeat);
    } else {
        float t = iter * 0.026 + uTime * 0.03 + uMid * 0.04;
        vec3 pal = (uSceneMode == 2)
            ? palette(t, vec3(0.50, 0.28, 0.18), vec3(0.50, 0.42, 0.35), vec3(1.0, 0.9, 0.8), vec3(0.00, 0.15, 0.35))
            : palette(t, vec3(0.45, 0.45, 0.58), vec3(0.48, 0.44, 0.48), vec3(1.0, 1.0, 1.0), vec3(0.05, 0.36, 0.72));

        float rim = smoothstep(0.0, 10.0, iter);
        float glow = exp(-trap * 12.0) * (0.28 + 0.30 * uBeat);
        col = pal * (0.35 + 0.85 * rim) + vec3(0.75, 0.95, 1.0) * glow;
    }

    // Subtle fade only at the loop wrap seam (97%..100%)
    float seamFade = 1.0 - smoothstep(0.95, 1.0, cycle) * (1.0 - smoothstep(0.0, 0.03, cycle));
    col *= seamFade * uParams.x;
    return vec4(col, 1.0);
}
