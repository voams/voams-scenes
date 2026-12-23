// @title OBS Neon Frame Overlay
// @desc Alpha-transparent stream overlay with animated cyberpunk edges & beat pulses
// @transparent true
// @feedback false
// @zoom false

vec4 effect(vec2 uv) {
    vec2 res = uResolution;
    vec2 px = gl_FragCoord.xy;
    vec2 p = (px - 0.5 * res) / res.y;
    vec2 halfSize = (0.5 * res) / res.y;

    // Distance to screen edges in normalized height units
    vec2 edgeD = halfSize - abs(p);
    float borderD = min(edgeD.x, edgeD.y);

    float margin = 0.026;
    float frameD = abs(borderD - margin);

    // Animated perimeter coordinate (0..1 around the screen)
    float perim = atan(p.y, p.x) / TAU + 0.5;
    float flow = fract(perim * 2.0 - uTime * 0.18);

    vec3 neonA = palette(perim + uTime * 0.08,
                         vec3(0.55, 0.45, 0.65),
                         vec3(0.45, 0.45, 0.35),
                         vec3(1.0, 1.0, 1.0),
                         vec3(0.52, 0.80, 0.95));

    // Thin precision outer neon line + traveling energy pulse
    float lineCore = smoothstep(0.0032, 0.0008, frameD);
    float lineGlow = exp(-frameD * 48.0) * (0.45 + 0.55 * sin(perim * TAU * 4.0 - uTime * 3.0) * 0.5 + 0.4 * uBeat);

    // Corner bracket accents (L-shaped glowing brackets in all 4 corners)
    float cornerLen = 0.11 + 0.025 * uBeat;
    float inCornerX = step(halfSize.x - cornerLen, abs(p.x));
    float inCornerY = step(halfSize.y - cornerLen, abs(p.y));
    float cornerMask = max(inCornerX * step(edgeD.y, margin + 0.015),
                           inCornerY * step(edgeD.x, margin + 0.015));
    float bracket = smoothstep(0.006, 0.0015, abs(borderD - (margin - 0.006))) * cornerMask;
    float bracketGlow = exp(-abs(borderD - (margin - 0.006)) * 35.0) * cornerMask;

    // Audio-reactive spectrum equalizer tucked cleanly along top-center edge
    float eqMask = step(abs(p.x), 0.24) * step(halfSize.y - 0.055, p.y);
    float eqX = (p.x + 0.24) / 0.48;
    float barId = floor(eqX * 32.0) / 32.0;
    float barH = 0.005 + audioFFT(abs(barId - 0.5) * 1.8) * 0.036;
    float gap = step(0.22, fract(eqX * 32.0));
    float eqBar = eqMask * gap * step(halfSize.y - margin - barH, p.y) * step(p.y, halfSize.y - margin);

    // Subtle edge-hugging ambient sparkles
    float spark = 0.0;
    if (borderD < 0.10) {
        vec2 gp = p * 26.0 + vec2(uTime * 0.6, -uTime * 0.4);
        vec2 id = floor(gp);
        vec2 gv = fract(gp) - 0.5;
        vec2 rnd = hash22(id);
        float pulse = pow(0.5 + 0.5 * sin(uTime * 3.5 + rnd.x * TAU), 4.0);
        spark = smoothstep(0.14, 0.0, length(gv - (rnd - 0.5) * 0.5)) *
                step(0.84, rnd.y) * pulse * smoothstep(0.10, 0.01, borderD);
    }

    // Traveling light streak along the border
    float streak = pow(max(0.0, cos((perim * 2.0 - uTime * 0.35) * TAU)), 14.0) * exp(-frameD * 30.0);

    vec3 col = vec3(0.0);
    col += neonA * (lineCore * 0.95 + lineGlow * 0.65);
    col += vec3(0.45, 0.95, 1.0) * (bracket * 1.4 + bracketGlow * 0.65);
    col += mix(vec3(0.2, 0.95, 1.0), vec3(1.0, 0.3, 0.8), abs(barId - 0.5) * 2.0) * eqBar * 1.2;
    col += vec3(1.0, 0.95, 1.0) * (streak * 1.1 + spark * 1.2);
    col *= uParams.x;

    // Clean transparent center for OBS compositing!
    float alpha = clamp(lineCore + lineGlow * 0.75 + bracket + bracketGlow * 0.6 + eqBar + streak * 0.8 + spark, 0.0, 1.0);
    // Keep slight opaque dark backdrop if user turned transparency OFF
    if (uParams.z < 0.5) {
        vec3 bg = vec3(0.02, 0.025, 0.04) * (1.0 - 0.3 * length(p));
        col = mix(bg, col, clamp(alpha * 1.2, 0.0, 1.0));
        alpha = 1.0;
    }

    return vec4(col, alpha);
}
