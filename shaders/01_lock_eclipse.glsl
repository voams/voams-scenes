// @title Eclipse Lock Screen
// @desc Futuristic screen-lock animation with live clock, orbital rings & seamless eclipse corona
// @transparent false
// @feedback true
// @zoom false

float drawClock(vec2 p) {
    int secTotal = int(floor(uDate.w));
    int hh = (secTotal / 3600) % 24;
    int mm = (secTotal / 60) % 60;
    int ss = secTotal % 60;

    float cw = 0.052;
    float ch = 0.088;
    vec2 o = p + vec2(4.0 * cw, 0.5 * ch);
    float g = 0.0;
    g = max(g, drawTwoDigits(hh, o, cw, ch));
    float colonVis = 0.55 + 0.45 * sin(uTime * TAU);
    g = max(g, sampleChar(58, vec2((o.x - 2.0 * cw) / cw, o.y / ch)) * colonVis);
    g = max(g, drawTwoDigits(mm, o - vec2(3.0 * cw, 0.0), cw, ch));
    g = max(g, sampleChar(58, vec2((o.x - 5.0 * cw) / cw, o.y / ch)) * colonVis);
    g = max(g, drawTwoDigits(ss, o - vec2(6.0 * cw, 0.0), cw, ch));
    return g;
}

vec4 effect(vec2 uv) {
    vec2 p = (gl_FragCoord.xy - 0.5 * uResolution) / uResolution.y;

    // Subtle mouse parallax
    vec2 m = (uMouse.xy / max(uResolution, vec2(1.0)) - 0.5) * 0.05;
    vec2 pm = p - m;

    float r = length(pm);
    float a = atan(pm.y, pm.x);
    vec2 dir = pm / max(r, 0.0001);

    // Deep cosmic background
    vec3 bg = mix(vec3(0.012, 0.018, 0.038), vec3(0.004, 0.005, 0.012), clamp(r * 1.4, 0.0, 1.0));

    // Parallax starfield
    for (int layer = 0; layer < 2; ++layer) {
        float scale = layer == 0 ? 18.0 : 34.0;
        vec2 sp = (pm + m * float(layer + 1) * 1.5) * scale + vec2(uTime * 0.04 * float(layer + 1), 0.0);
        vec2 id = floor(sp);
        vec2 gv = fract(sp) - 0.5;
        vec2 rnd = hash22(id + float(layer) * 91.7);
        float d = length(gv - (rnd - 0.5) * 0.7);
        float twinkle = 0.5 + 0.5 * sin(uTime * (2.0 + rnd.x * 5.0) + rnd.y * TAU);
        float star = smoothstep(0.06, 0.0, d) * step(0.82, rnd.x) * twinkle;
        bg += star * mix(vec3(0.65, 0.85, 1.0), vec3(1.0, 0.85, 0.72), rnd.y) * 0.8;
    }

    // Seamless 360-degree eclipse corona (uses continuous unit direction vector, no atan seam!)
    float breath = 0.30 + 0.012 * sin(uTime * 1.1) + 0.03 * uBass + 0.025 * uBeat;
    vec2 rotDir = dir * rot2(uTime * 0.14);
    float n1 = fbm(rotDir * 2.2 + vec2(r * 2.8 - uTime * 0.22, uTime * 0.12));
    float n2 = fbm(rotDir * 4.0 - vec2(uTime * 0.18, r * 3.5));
    float n = 0.65 * n1 + 0.35 * n2;

    float corona = exp(-abs(r - breath) * (11.0 - 4.0 * n)) * (0.65 + 0.55 * n + 0.4 * uVolume);
    float rim = 0.0055 / (abs(r - breath) + 0.0045);

    vec3 coronaCol = palette(a / TAU + uTime * 0.05 + n * 0.25,
                             vec3(0.35, 0.45, 0.65),
                             vec3(0.35, 0.30, 0.40),
                             vec3(1.0, 1.0, 1.0),
                             vec3(0.55, 0.72, 0.90));
    vec3 col = bg + coronaCol * corona * 0.95 + vec3(0.75, 0.92, 1.0) * rim * 0.45;

    // Dark obsidian inner eclipse disc
    float discMask = smoothstep(breath + 0.004, breath - 0.006, r);
    col = mix(col, vec3(0.01, 0.015, 0.028), discMask * 0.92);

    // Precision orbital HUD rings (seconds progress arc + rotating ticks)
    float secFrac = mod(uDate.w, 60.0) / 60.0;
    float angTop = mod(PI * 0.5 - a, TAU) / TAU;

    float r1 = breath + 0.065;
    float seg1 = smoothstep(0.0025, 0.0, abs(r - r1)) * step(0.15, fract((a + uTime * 0.12) * 12.0 / TAU));
    col += vec3(0.25, 0.75, 1.0) * seg1 * 0.45;

    float r2 = breath + 0.032;
    float arcMask = step(angTop, secFrac);
    float secArc = smoothstep(0.0032, 0.0, abs(r - r2)) * arcMask;
    float secHead = smoothstep(0.012, 0.0, length(pm - vec2(sin(secFrac * TAU), cos(secFrac * TAU)) * r2));
    col += vec3(0.40, 0.95, 1.0) * (secArc * 0.85 + secHead * 1.4);

    float tickAng = fract(a * 60.0 / TAU);
    float ticks = smoothstep(0.08, 0.0, abs(tickAng - 0.5)) *
                  smoothstep(0.009, 0.0, abs(r - (breath + 0.095)));
    col += vec3(0.35, 0.55, 0.80) * ticks * 0.35;

    // Live digital clock centered inside the eclipse
    float clk = drawClock(pm);
    float clkGlow = 0.0;
    clkGlow += drawClock(pm + vec2(0.003, 0.0));
    clkGlow += drawClock(pm - vec2(0.003, 0.0));
    clkGlow += drawClock(pm + vec2(0.0, 0.003));
    clkGlow += drawClock(pm - vec2(0.0, 0.003));
    col += vec3(0.30, 0.82, 1.0) * clkGlow * 0.22;
    col += vec3(0.92, 0.98, 1.0) * clk * 1.15;

    vec3 prev = texture(uPrevFrame, uv).rgb;
    col = mix(col, prev, 0.28);

    col *= 1.0 - 0.35 * dot(p, p);
    col *= uParams.x;

    float alpha = uParams.z > 0.5 ? clamp(length(col) * 1.4, 0.0, 1.0) : 1.0;
    return vec4(col, alpha);
}
