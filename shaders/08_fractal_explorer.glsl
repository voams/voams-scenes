// @title Fractal Explorer (Deep Zoom)
// @desc Crisp real-time Mandelbrot, Julia & Burning Ship with 1:1 mouse-locked pan (G: auto-dive, 0: restart, scroll: zoom, M: mode)
// @transparent false
// @feedback false
// @zoom true
// @deep_zoom true
// @pan true
// @modes Mandelbrot | Julia | Burning Ship
// @audio true

vec4 effect(vec2 uv) {
    vec2 p = (gl_FragCoord.xy - 0.5 * uResolution) / uResolution.y;

    // Single source of truth: uZoom & uPan come straight from the engine
    // so click-and-drag locks 1:1 to your cursor/finger at ANY zoom depth!
    float totalZoom = clamp(uZoom, 0.30, 45000.0);
    float scale = 2.6 / totalZoom;

    // High-contrast boundary spiral targets (avoid flat single-color interiors!)
    vec2 target = (uSceneMode == 0) ? vec2(-0.743643887,  0.131825904)  // Mandelbrot Seahorse Spiral
                : (uSceneMode == 1) ? vec2( 0.118000000,  0.562000000)  // Julia Filament Spiral Boundary
                                    : vec2(-1.755000000, -0.025000000); // Burning Ship Horizon

    vec2 c_coord = target + uPan + p * scale;

    vec2 z, c;
    if (uSceneMode == 1) {
        z = c_coord;
        c = vec2(-0.74543, 0.11301);
    } else {
        z = vec2(0.0);
        c = c_coord;
    }

    int maxIter = int(clamp(120.0 + log2(max(totalZoom, 1.0)) * 22.0, 120.0, 340.0));
    float iter = 0.0;
    float trap = 1e5;
    bool escaped = false;

    for (int i = 0; i < 340; ++i) {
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
        float t = iter * 0.028 + uTime * 0.03 + uMid * 0.04;
        vec3 pal = (uSceneMode == 2)
            ? palette(t, vec3(0.50, 0.28, 0.18), vec3(0.50, 0.42, 0.35), vec3(1.0, 0.9, 0.8), vec3(0.00, 0.15, 0.35))
            : palette(t, vec3(0.45, 0.45, 0.58), vec3(0.48, 0.44, 0.48), vec3(1.0, 1.0, 1.0), vec3(0.05, 0.36, 0.72));

        float rim = smoothstep(0.0, 10.0, iter);
        float glow = exp(-trap * 12.0) * (0.28 + 0.30 * uBeat);
        col = pal * (0.35 + 0.85 * rim) + vec3(0.75, 0.95, 1.0) * glow;
    }

    col *= uParams.x;
    return vec4(col, 1.0);
}
