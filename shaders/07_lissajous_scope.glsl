// @title CRT Phosphor Oscilloscope
// @desc Ultra-fast analog dual-trace oscilloscope & vector Lissajous with silky phosphor glow
// @transparent false
// @feedback true
// @zoom true
// @audio true

vec2 lissajousFast(float s, float a, float b, float phase, float audioAmt) {
    float wave = sin(s * 3.0 + phase * 0.5) * audioAmt;
    float r = 0.34 + wave;
    return vec2(sin(a * s + phase) * r, sin(b * s) * (r * 0.90));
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

    // Subtle phosphor persistence trail (clean exponential decay)
    vec3 prev = texture(uPrevFrame, uv).rgb * 0.78;

    // 1. Live horizontal O(1) oscilloscope waveform trace (zero loop!)
    float waveU = clamp(uv.x, 0.0, 1.0);
    float wVal = audioWave(waveU) * (0.14 + 0.10 * uVolume);
    float waveDist = abs(p.y - wVal);
    float traceCore = smoothstep(0.0042, 0.0008, waveDist);
    float traceGlow = 0.0045 / (waveDist + 0.0042);

    // 2. Crisp vector Lissajous curve with bounding-circle early-out & squared distance
    float minD2 = 1e6;
    if (r2 < 0.34) {
        // Rotate fragment point ONCE instead of rotating every curve vertex!
        vec2 pr = p * rot2(-uTime * 0.18);
        float a = 3.0 + sin(uTime * 0.16) * 0.5;
        float b = 2.0 + cos(uTime * 0.12) * 0.5;
        float phase = uTime * 0.9 + uBass * 0.85;
        float audioAmt = 0.04 + 0.11 * uVolume;

        const int STEPS = 56;
        const float DT = TAU / float(STEPS);
        vec2 prevPt = lissajousFast(0.0, a, b, phase, audioAmt);
        for (int i = 1; i <= STEPS; ++i) {
            vec2 curPt = lissajousFast(float(i) * DT, a, b, phase, audioAmt);
            float d2 = sdSegmentSq(pr, prevPt, curPt);
            minD2 = min(minD2, d2);
            prevPt = curPt;
        }
    }

    float minD = sqrt(minD2);
    float beamCore = smoothstep(0.0046, 0.0007, minD);
    float beamGlow = 0.0048 / (minD + 0.0042);

    // Authentic teal-emerald CRT phosphor palette
    vec3 phosphor = mix(vec3(0.10, 0.96, 0.68), vec3(0.24, 0.82, 1.00), 0.5 + 0.5 * sin(uTime * 0.35 + uMid));
    vec3 lissCol = phosphor * (beamCore * 1.45 + beamGlow * (0.48 + 0.32 * uBeat))
                 + vec3(0.90, 1.00, 0.97) * beamCore * 0.85;
    vec3 traceCol = vec3(0.18, 0.78, 0.96) * (traceCore * 0.55 + traceGlow * 0.16);

    vec3 beam = lissCol + traceCol;
    vec3 col = max(prev, beam * 0.92);

    // Clean calibrated CRT graticule (opaque mode only)
    if (uParams.z < 0.5) {
        vec3 baseBg = vec3(0.012, 0.024, 0.025) * (1.0 - smoothstep(0.2, 1.15, length(p)) * 0.55);
        vec2 g = abs(fract(p * 6.0 + 0.5) - 0.5);
        float grid = smoothstep(0.016, 0.0, min(g.x, g.y)) * 0.045;
        float axes = (smoothstep(0.0022, 0.0, abs(p.x)) + smoothstep(0.0022, 0.0, abs(p.y))) * 0.095;
        float ringR = abs(length(p) - 0.36);
        float retRing = smoothstep(0.0025, 0.0, ringR) * 0.055;
        col = max(col, baseBg) + vec3(0.04, 0.22, 0.18) * (grid + axes + retRing);
        // Subtle vignette so edges stay clean
        col *= 1.0 - smoothstep(0.55, 1.35, length(p)) * 0.25;
    }

    col *= uParams.x;
    float alpha = uParams.z > 0.5 ? clamp(max(col.r, max(col.g, col.b)) * 1.35, 0.0, 1.0) : 1.0;
    return vec4(col, alpha);
}
