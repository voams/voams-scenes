// @title Audio Nebula Visualizer
// @desc Radial FFT spectrum, cosmic nebula, waveform ribbon & beat shockwaves
// @transparent false
// @feedback true

vec4 effect(vec2 uv) {
    vec2 p = (gl_FragCoord.xy - 0.5 * uResolution) / (uResolution.y * uZoom);
    float r = length(p);
    float a = atan(p.y, p.x);

    // Symmetric frequency lookup around the circle (lows at bottom, highs at top)
    float normA = abs(a) / PI;
    float fft = audioFFT(pow(normA, 1.25));
    float wave = audioWave(uv.x);

    // Domain-warped cosmic nebula backdrop reacting to bass/mid
    vec2 q = p * rot2(uTime * 0.08 + uBass * 0.25);
    float f1 = fbm(q * 2.4 + vec2(uTime * 0.12, -uTime * 0.09));
    float f2 = fbm(q * 3.8 + vec2(f1 * 2.2 - uTime * 0.15, f1 * 1.6));
    vec3 nebCol = palette(f2 + uTime * 0.04 + uMid * 0.2,
                          vec3(0.18, 0.12, 0.28),
                          vec3(0.35, 0.28, 0.45),
                          vec3(1.0, 0.9, 1.0),
                          vec3(0.05, 0.25, 0.58));
    vec3 col = nebCol * (0.28 + 0.9 * f2 * (0.4 + uVolume)) * exp(-r * 0.9);

    // Radial quantized FFT spectrum bars around core ring
    float baseR = 0.20 + 0.04 * uBass + 0.03 * uBeat;
    float barIdx = floor(normA * 64.0) / 64.0;
    float barVal = audioFFT(pow(barIdx, 1.2));
    float segGap = smoothstep(0.06, 0.14, fract(normA * 64.0)) *
                   smoothstep(0.06, 0.14, 1.0 - fract(normA * 64.0));

    float barTop = baseR + 0.02 + barVal * 0.26 * uParams.x;
    float inBar = smoothstep(baseR - 0.004, baseR + 0.002, r) *
                  smoothstep(barTop + 0.006, barTop - 0.004, r) * segGap;
    float barGlow = exp(-abs(r - barTop) * 32.0) * (0.2 + barVal) * segGap;

    vec3 barCol = palette(barIdx * 0.85 + uTime * 0.08,
                          vec3(0.5), vec3(0.5), vec3(1.0), vec3(0.0, 0.33, 0.67));
    col += barCol * (inBar * 1.25 + barGlow * 0.9);

    // Luminous inner core ring + waveform ring
    float coreRing = 0.006 / (abs(r - baseR) + 0.004);
    float waveR = baseR * 0.68 + wave * 0.055 * (0.4 + uVolume);
    float waveLine = 0.0035 / (abs(r - waveR) + 0.0025);
    col += vec3(0.45, 0.92, 1.0) * coreRing * (0.6 + uBeat * 0.8);
    col += vec3(1.0, 0.55, 0.85) * waveLine * 0.85;

    // Expanding beat shockwave ring
    float pulseR = fract(uTime * 0.65) * 0.85;
    float shock = exp(-abs(r - pulseR) * 40.0) * (1.0 - pulseR) * uBeat * 1.6;
    col += vec3(0.35, 0.85, 1.0) * shock;

    // Horizontal stereo oscilloscope ribbon at bottom
    float oscY = -0.41 + wave * 0.045;
    float oscLine = 0.0025 / (abs(p.y - oscY) + 0.002);
    col += vec3(0.25, 0.95, 0.85) * oscLine * 0.65;

    // Zooming feedback trails for silky liquid energy
    vec2 fbUV = (uv - 0.5) * (0.988 - 0.008 * uBeat) + 0.5;
    vec3 prev = texture(uPrevFrame, fbUV).rgb;
    col = max(col, prev * 0.78);

    // Tone map
    col = col / (1.0 + col * 0.35);
    col *= uParams.x;

    float alpha = uParams.z > 0.5 ? clamp(max(col.r, max(col.g, col.b)) * 1.35, 0.0, 1.0) : 1.0;
    return vec4(col, alpha);
}
