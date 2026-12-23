// @title Liquid Aurora Plasma
// @desc Silky domain-warped FBM aurora waves (smooth color shifts, zero audio jitter)
// @transparent false
// @feedback true
// @zoom true
// @param uFlowSpeed float 1.0 0.1 3.0 "Flow Speed"
// @param uWarpStrength float 1.0 0.3 2.0 "Domain Warp"
// @param uTrailFade float 0.45 0.0 0.85 "Trail Persistence"
// @param uTintColor color #7aa8ff "Aurora Tint"

vec4 effect(vec2 uv) {
    vec2 p = (gl_FragCoord.xy - 0.5 * uResolution) / (uResolution.y * uZoom);

    // Gentle interactive swirl near cursor
    vec2 m = (uMouse.xy - 0.5 * uResolution) / (uResolution.y * uZoom);
    vec2 dm = p - m;
    float md = length(dm);
    p += dm * rot2(exp(-md * 3.5) * 0.65) * 0.05;

    // Pure steady time (no audio phase jitter!)
    float t = uTime * 0.20 * uFlowSpeed;
    vec2 q = vec2(
        fbm(p * 1.7 + vec2(t, -t * 0.6)),
        fbm(p * 1.7 + vec2(-t * 0.75 + 4.3, t * 0.85 + 1.7))
    );
    vec2 r = vec2(
        fbm(p * 2.1 + 2.3 * uWarpStrength * q + vec2(1.7, 9.2) + t * 0.65),
        fbm(p * 2.1 + 2.3 * uWarpStrength * q + vec2(8.3, 2.8) - t * 0.55)
    );
    float f = fbm(p * 1.9 + 2.5 * uWarpStrength * r);

    // Audio only smoothly shifts the aurora color spectrum — zero shaking!
    float hueShift = uTime * 0.045 * uFlowSpeed + uMid * 0.14 + uTreble * 0.08;
    vec3 col = palette(f * 1.25 + length(q) * 0.4 + hueShift,
                       vec3(0.28, 0.34, 0.48),
                       vec3(0.42, 0.38, 0.45),
                       vec3(1.0, 1.0, 0.95),
                       vec3(0.10, 0.42, 0.74));

    float ridge = pow(clamp(1.0 - abs(f - 0.52) * 5.0, 0.0, 1.0), 3.0);
    vec3 ridgeCol = mix(palette(hueShift + 0.35, vec3(0.55), vec3(0.45), vec3(1.0), vec3(0.15, 0.55, 0.85)), uTintColor, 0.45);
    col = mix(col, col * (0.45 + 0.95 * uTintColor), 0.35);
    col = col * (0.45 + 0.95 * f * f) + ridgeCol * ridge * 0.75;

    vec2 advUV = uv + (q - 0.5) * 0.0020;
    vec3 prev = texture(uPrevFrame, advUV).rgb;
    col = mix(col, prev, clamp(uTrailFade, 0.0, 0.88));

    col *= uParams.x;
    float alpha = uParams.z > 0.5 ? clamp(length(col) * 0.9, 0.0, 1.0) : 1.0;
    return vec4(col, alpha);
}
