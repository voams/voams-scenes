// @title CRT Phosphor Oscilloscope
// @desc Crisp analog dual-trace oscilloscope & closed 3:2 Lissajous figure with silky phosphor glow
// @transparent false
// @feedback true
// @zoom true
// @audio true

vec2 lissajousClosed(float s, float phase, float breathe) {
    // Pure symmetrical integer 3:2 Lissajous knot (always smooth & seamlessly closed)
    float r = 0.33 + breathe;
    return vec2(sin(3.0 * s + phase) * r, sin(2.0 * s) * (r * 0.88));
}

float sdSegmentSq(vec2 p, vec2 a, vec2 b) {
    vec2 pa = p - a;
    vec2 ba = b - a;
    float denom = max(dot(ba, ba), 1e-7);
    float h = clamp(dot(pa, ba) / denom, 0.0, 1.0);
    vec2 d = pa - ba * h;
    return dot(d, d);
}

vec4 effect(vec2 uv) {
    vec2 p = (gl_FragCoord.xy - 0.5 * uResolution) / (uResolution.y * uZoom);
    float r2 = dot(p, p);

    // Clean smooth phosphor persistence (no blocky zebra trails)
    vec3 prev = texture(uPrevFrame, uv).rgb * 0.72;

    // 1. Smooth 3-tap averaged horizontal oscilloscope beam (O(1), zero loop!)
    float u = clamp(uv.x, 0.0, 1.0);
    float w0 = audioWave(clamp(u - 0.008, 0.0, 1.0));
    float w1 = audioWave(u);
    float w2 = audioWave(clamp(u + 0.008, 0.0, 1.0));
    float wSmooth = (w0 + w1 * 2.0 + w2) * 0.25;
    float yWave = wSmooth * (0.14 + 0.10 * uVolume);
    float waveDist = abs(p.y - yWave);
    float traceCore = smoothstep(0.0038, 0.0007, waveDist);
    float traceGlow = 0.0040 / (waveDist + 0.0038);

    // 2. Smooth closed 3:2 vector Lissajous figure with bounding-circle early-out
    float minD2 = 1e6;
    if (r2 < 0.30) {
        vec2 pr = p * rot2(-uTime * 0.12);
        // Gentle phase oscillation around π/4 keeps the 3:2 knot open & symmetrical (never collapses to a line!)
        float phase = 0.785 + 0.45 * sin(uTime * 0.42) + uBass * 0.18;
        float breathe = 0.03 * uVolume;

        const int STEPS = 84;
        const float DT = TAU / float(STEPS);
        vec2 firstPt = lissajousClosed(0.0, phase, breathe);
        vec2 prevPt = firstPt;
        for (int i = 1; i < STEPS; ++i) {
            vec2 curPt = lissajousClosed(float(i) * DT, phase, breathe);
            minD2 = min(minD2, sdSegmentSq(pr, prevPt, curPt));
            prevPt = curPt;
        }
        // Explicitly close the final segment back to firstPt
        minD2 = min(minD2, sdSegmentSq(pr, prevPt, firstPt));
    }

    float minD = sqrt(minD2);
    float beamCore = smoothstep(0.0038, 0.0006, minD);
    float beamGlow = 0.0042 / (minD + 0.0036);

    vec3 phosphor = mix(vec3(0.08, 0.96, 0.66), vec3(0.22, 0.80, 1.00), 0.5 + 0.5 * sin(uTime * 0.3 + uMid));
    vec3 lissCol = phosphor * (beamCore * 1.40 + beamGlow * (0.45 + 0.28 * uBeat))
                 + vec3(0.92, 1.00, 0.98) * beamCore * 0.78;
    vec3 traceCol = vec3(0.16, 0.82, 0.96) * (traceCore * 0.68 + traceGlow * 0.22);

    vec3 col = max(prev, (lissCol + traceCol) * 0.92);

    if (uParams.z < 0.5) {
        vec3 baseBg = vec3(0.010, 0.022, 0.024) * (1.0 - smoothstep(0.2, 1.15, length(p)) * 0.55);
        vec2 g = abs(fract(p * 6.0 + 0.5) - 0.5);
        float grid = smoothstep(0.014, 0.0, min(g.x, g.y)) * 0.042;
        float axes = (smoothstep(0.0018, 0.0, abs(p.x)) + smoothstep(0.0018, 0.0, abs(p.y))) * 0.085;
        float retRing = smoothstep(0.0022, 0.0, abs(length(p) - 0.38)) * 0.045;
        col = max(col, baseBg) + vec3(0.04, 0.22, 0.18) * (grid + axes + retRing);
        col *= 1.0 - smoothstep(0.55, 1.35, length(p)) * 0.25;
    }

    col *= uParams.x;
    float alpha = uParams.z > 0.5 ? clamp(max(col.r, max(col.g, col.b)) * 1.35, 0.0, 1.0) : 1.0;
    return vec4(col, alpha);
}
