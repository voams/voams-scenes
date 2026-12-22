// @title Fractal Explorer (Infinite Deep Zoom)
// @desc Continuous deep-zoom Mandelbrot, Julia & Burning Ship (G: auto-dive, M: mode, drag: pan, scroll: zoom)
// @transparent false
// @feedback false
// @zoom true
// @deep_zoom true
// @pan true
// @modes Mandelbrot | Julia | Burning Ship
// @audio true

vec4 effect(vec2 uv) {
    vec2 p = (gl_FragCoord.xy - 0.5 * uResolution) / uResolution.y;

    // Smooth exponential deep-zoom dive controlled by G (uOrbit.z)
    // Stays inside float32 crispness range (1x -> 1800x) and gently orbits boundary detail
    float autoWave = 0.5 - 0.5 * cos(uOrbit.z * 0.22);
    float autoZoom = pow(1800.0, autoWave);
    float totalZoom = clamp(uZoom * autoZoom, 0.35, 60000.0);

    // Subtle slow spiral rotation during auto-dive (pauses cleanly when G is off)
    vec2 pr = p * rot2(uOrbit.z * 0.06);

    // High-contrast boundary spiral targets (never zooms into a flat single-color interior!)
    vec2 drift = vec2(cos(uOrbit.z * 0.14), sin(uOrbit.z * 0.11)) * (0.00018 * (1.0 - autoWave));
    vec2 target = (uSceneMode == 0) ? vec2(-0.743643887, 0.131825904) + drift  // Mandelbrot Seahorse Spiral
                : (uSceneMode == 1) ? vec2( 0.118000000, 0.562000000) + drift  // Julia Filament Spiral Boundary
                                    : vec2(-1.762015000, -0.028100000) + drift; // Burning Ship Armada

    float scale = 2.6 / totalZoom;
    vec2 c_coord = target + uPan * 2.6 + pr * scale;

    vec2 z, c;
    if (uSceneMode == 1) {
        // Classic intricate Dendrite/Spiral Julia constant with ultra-subtle breathing (no wobbling!)
        z = c_coord;
        c = vec2(-0.74543 + 0.0006 * sin(uTime * 0.35),
                  0.11301 + 0.0006 * cos(uTime * 0.29));
    } else {
        z = vec2(0.0);
        c = c_coord;
    }

    // Dynamic iteration budget scales smoothly with zoom depth
    int maxIter = int(clamp(110.0 + log2(max(totalZoom, 1.0)) * 22.0, 110.0, 320.0));
    float iter = 0.0;
    float trap = 1e5;
    bool escaped = false;

    for (int i = 0; i < 320; ++i) {
        if (i >= maxIter) break;
        if (uSceneMode == 2) {
            z = abs(z);
        }
        float x2 = z.x * z.x;
        float y2 = z.y * z.y;
        float r2 = x2 + y2;
        trap = min(trap, abs(r2 - 0.5));
        if (r2 > 256.0) {
            float log_zn = log(r2) * 0.5;
            float nu = log(log_zn / log(2.0)) / log(2.0);
            iter = float(i) + 1.0 - nu;
            escaped = true;
            break;
        }
        z = vec2(x2 - y2 + c.x, 2.0 * z.x * z.y + c.y);
    }

    vec3 col;
    if (!escaped) {
        float inner = exp(-trap * 8.0);
        col = vec3(0.012, 0.016, 0.032) + vec3(0.16, 0.42, 0.72) * inner * (0.25 + 0.30 * uBeat);
    } else {
        float t = iter * 0.028 + uTime * 0.035 + uMid * 0.05;
        vec3 pal = (uSceneMode == 2)
            ? palette(t, vec3(0.50, 0.28, 0.18), vec3(0.50, 0.42, 0.35), vec3(1.0, 0.9, 0.8), vec3(0.00, 0.15, 0.35))
            : palette(t, vec3(0.45, 0.45, 0.58), vec3(0.48, 0.44, 0.48), vec3(1.0, 1.0, 1.0), vec3(0.05, 0.36, 0.72));

        float rim = smoothstep(0.0, 10.0, iter);
        float glow = exp(-trap * 12.0) * (0.30 + 0.35 * uBeat);
        col = pal * (0.35 + 0.85 * rim) + vec3(0.75, 0.95, 1.0) * glow;
    }

    col = col / (1.0 + col * 0.25);
    col *= uParams.x;

    float alpha = uParams.z > 0.5 ? (escaped ? clamp(length(col) * 1.2, 0.0, 1.0) : 0.12) : 1.0;
    return vec4(col, alpha);
}
