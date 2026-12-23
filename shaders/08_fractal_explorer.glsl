// @title Fractal Explorer (Native FP64 dvec2)
// @desc Native GLSL 4.0 double-precision Mandelbrot/Julia/Burning Ship (1:1 drag, scroll zoom, G auto-dive, 0 reset, M mode)
// @transparent false
// @feedback false
// @zoom true
// @deep_zoom true
// @pan true
// @modes Mandelbrot | Julia | Burning Ship
// @audio true
// @scale 0.85

#version 400 core
out vec4 fragColor;

uniform vec2  uResolution;
uniform float uTime;
uniform float uZoom;
uniform vec2  uPan;
uniform int   uSceneMode;
uniform vec4  uParams;
uniform float uMid;
uniform float uBeat;

vec3 palette(float t, vec3 a, vec3 b, vec3 c, vec3 d) {
    return a + b * cos(6.2831853 * (c * t + d));
}

void main() {
    vec2 p = (gl_FragCoord.xy - 0.5 * uResolution) / max(1.0, uResolution.y);

    // Native hardware FP64 (double) gives ~10^13x zoom with ZERO rounding-trick artifacts!
    double totalZoom = clamp(double(uZoom), 0.30, 1.0e12);
    double scale = 2.6 / totalZoom;

    dvec2 target = (uSceneMode == 0) ? dvec2(-0.7436438870371587,  0.1318259042053120)
                 : (uSceneMode == 1) ? dvec2( 0.1180000000000000,  0.5620000000000000)
                                     : dvec2(-1.7550000000000000, -0.0250000000000000);

    dvec2 c_coord = target + dvec2(uPan) + dvec2(p) * scale;

    dvec2 z, c;
    if (uSceneMode == 1) {
        z = c_coord;
        c = dvec2(-0.74543, 0.11301);
    } else {
        z = dvec2(0.0);
        c = c_coord;
    }

    int maxIter = int(clamp(120.0 + log2(max(float(totalZoom), 1.0)) * 24.0, 120.0, 420.0));
    float iter = 0.0;
    double trap = 1e6;
    bool escaped = false;

    for (int i = 0; i < 420; ++i) {
        if (i >= maxIter) break;
        if (uSceneMode == 2) {
            z = abs(z);
        }
        double x2 = z.x * z.x;
        double y2 = z.y * z.y;
        double r2 = x2 + y2;
        trap = min(trap, abs(r2 - 0.5));
        if (r2 > 256.0) {
            float log_zn = log(float(r2)) * 0.5;
            float nu = log(log_zn / log(2.0)) / log(2.0);
            iter = float(i) + 1.0 - nu;
            escaped = true;
            break;
        }
        z = dvec2(x2 - y2 + c.x, 2.0 * z.x * z.y + c.y);
    }

    vec3 col;
    if (!escaped) {
        float inner = exp(-float(trap) * 8.0);
        col = vec3(0.010, 0.016, 0.032) + vec3(0.14, 0.42, 0.78) * inner * (0.28 + 0.28 * uBeat);
    } else {
        // Deep oceanic-gold palette (clean contrast, zero eye-burning neon rainbow!)
        float t = log(1.0 + iter) * 0.55 + uTime * 0.025 + uMid * 0.03;
        vec3 pal = (uSceneMode == 2)
            ? palette(t, vec3(0.45, 0.24, 0.16), vec3(0.48, 0.36, 0.26), vec3(1.0, 0.9, 0.8), vec3(0.02, 0.18, 0.38))
            : palette(t, vec3(0.28, 0.38, 0.54), vec3(0.46, 0.42, 0.38), vec3(1.0, 1.0, 1.0), vec3(0.06, 0.30, 0.58));

        float rim = smoothstep(0.0, 8.0, iter);
        float glow = exp(-float(trap) * 14.0) * (0.22 + 0.22 * uBeat);
        col = pal * (0.28 + 0.90 * rim) + vec3(0.75, 0.92, 1.0) * glow;
    }

    fragColor = vec4(col * uParams.x, 1.0);
}
