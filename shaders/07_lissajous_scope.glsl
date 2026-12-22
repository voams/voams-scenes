// @title CRT Phosphor Oscilloscope
// @desc Silky vector Lissajous & harmonic spirograph with authentic phosphor persistence
// @transparent false
// @feedback true

vec2 lissajous(float s, float t) {
    float a = 3.0 + sin(t * 0.15);
    float b = 2.0 + cos(t * 0.11);
    float phase = t * 0.85 + uBass * 1.1;
    float w = audioWave(fract(s / TAU)) * (0.10 + 0.16 * uVolume);
    float x = sin(a * s + phase) * (0.37 + w);
    float y = sin(b * s) * (0.34 + w * 0.8);
    return vec2(x, y) * rot2(t * 0.22);
}

vec4 effect(vec2 uv) {
    vec2 p = (gl_FragCoord.xy - 0.5 * uResolution) / (uResolution.y * uZoom);

    // Smooth phosphor decay from previous frame
    vec3 prev = texture(uPrevFrame, uv).rgb * 0.86;

    // Subtle oscilloscope graticule grid
    vec2 g = abs(fract(p * 8.0 + 0.5) - 0.5);
    float grid = smoothstep(0.022, 0.0, min(g.x, g.y)) * 0.035;
    float axes = (smoothstep(0.002, 0.0, abs(p.x)) + smoothstep(0.002, 0.0, abs(p.y))) * 0.07;

    // Higher-resolution smooth vector curve sampling
    float minD = 1e5;
    const int STEPS = 128;
    vec2 prevPt = lissajous(0.0, uTime);
    for (int i = 1; i <= STEPS; ++i) {
        float s = TAU * float(i) / float(STEPS);
        vec2 curPt = lissajous(s, uTime);
        float d = sdSegment(p, prevPt, curPt);
        minD = min(minD, d);
        prevPt = curPt;
    }

    float beamCore = smoothstep(0.0038, 0.0005, minD);
    float beamGlow = 0.0036 / (minD + 0.0032);

    vec3 phosphor = mix(vec3(0.12, 1.0, 0.62), vec3(0.28, 0.88, 1.0), 0.5 + 0.5 * sin(uTime * 0.4 + uMid));
    vec3 beam = phosphor * (beamCore * 1.45 + beamGlow * (0.40 + 0.40 * uBeat)) + vec3(0.92, 1.0, 0.96) * beamCore;

    vec3 col = max(prev, beam * 0.82);
    if (uParams.z < 0.5) {
        col += vec3(0.03, 0.18, 0.12) * (grid + axes);
    }

    // Subtle fine CRT micro-scanline (not blocky)
    col *= 0.97 + 0.03 * sin(gl_FragCoord.y * 3.14159);
    col *= uParams.x;

    float alpha = uParams.z > 0.5 ? clamp(max(col.r, max(col.g, col.b)) * 1.45, 0.0, 1.0) : 1.0;
    return vec4(col, alpha);
}
