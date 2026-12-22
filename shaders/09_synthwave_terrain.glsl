// @title Synthwave Outrun Terrain
// @desc Fixed-camera neon wireframe mountain valley & retro sunset reacting to bass
// @transparent false
// @feedback false
// @zoom false
// @orbit false
// @audio true
// @scale 0.75

float terrainHeight(vec2 xz) {
    // Flat synthwave highway down the center (|x| < 1.25), crisp mountains on both sides
    float valley = smoothstep(1.15, 3.8, abs(xz.x));
    float ridge = noise(xz * 0.34);
    float audioLift = 1.0 + uBass * 0.55;
    return ridge * valley * 2.55 * audioLift;
}

vec4 effect(vec2 uv) {
    vec2 p = (gl_FragCoord.xy - 0.5 * uResolution) / uResolution.y;

    // Clean fixed Outrun highway camera (no disorienting orbit/roll)
    float scrollZ = uTime * 3.8;
    vec3 ro = vec3(0.0, 1.32, -scrollZ);
    vec3 rd = normalize(vec3(p, -1.52));
    // Slight fixed downward tilt toward the horizon
    rd.yz *= rot2(0.08);

    // Retro synthwave twilight sky gradient
    vec3 skyTop = vec3(0.03, 0.015, 0.11);
    vec3 skyMid = vec3(0.20, 0.04, 0.30);
    vec3 skyHor = vec3(0.95, 0.24, 0.48);
    float hGrad = clamp(rd.y * 2.2 + 0.06, 0.0, 1.0);
    vec3 sky = mix(skyHor, skyMid, smoothstep(0.0, 0.35, hGrad));
    sky = mix(sky, skyTop, smoothstep(0.30, 0.95, hGrad));

    // Iconic striped Outrun Sun sitting cleanly inside the frame above the highway
    vec2 sp = rd.xy - vec2(0.0, 0.11);
    float sunR = 0.17 + 0.008 * uBeat;
    float sunD = length(sp);
    float sunMask = smoothstep(sunR + 0.005, sunR - 0.005, sunD);

    // Twinkling stars high in the sky (masked behind the sun)
    if (rd.y > 0.06) {
        vec2 suv = rd.xy / (rd.y + 0.35) * 26.0;
        vec2 sid = floor(suv);
        vec2 sf = fract(suv) - 0.5;
        vec2 rnd = hash22(sid);
        float star = smoothstep(0.11, 0.0, length(sf - (rnd - 0.5) * 0.6)) * step(0.87, rnd.x);
        sky += vec3(0.82, 0.90, 1.0) * star * smoothstep(0.06, 0.36, rd.y) * (1.0 - sunMask) * 0.85;
    }

    float slice = 1.0;
    if (sp.y < 0.02 && sunMask > 0.0) {
        float stripe = fract((sp.y + uTime * 0.03) * 32.0);
        float cutWidth = clamp((0.02 - sp.y) * 3.4, 0.08, 0.64);
        slice = step(cutWidth, stripe);
    }
    vec3 sunCol = mix(vec3(1.0, 0.18, 0.55), vec3(1.0, 0.88, 0.25), clamp((sp.y + sunR) / (2.0 * sunR), 0.0, 1.0));
    sky += sunCol * sunMask * slice * 1.40;
    sky += vec3(1.0, 0.30, 0.62) * exp(-sunD * 6.0) * (0.42 + 0.32 * uBeat);

    // Fast raymarch with sky early-out (upper sky pixels skip terrain marching completely!)
    float t = 0.5;
    float maxT = 30.0;
    bool hit = false;
    vec3 hitPos = vec3(0.0);

    if (rd.y < 0.18) {
        for (int i = 0; i < 42; ++i) {
            vec3 pos = ro + rd * t;
            float h = terrainHeight(pos.xz);
            float diff = pos.y - h;
            if (diff < 0.025) {
                t -= 0.5 * max(0.04, diff);
                hitPos = ro + rd * t;
                hit = true;
                break;
            }
            t += clamp(diff * 0.48, 0.10, 0.78);
            if (t > maxT) break;
        }
    }

    vec3 col = uParams.z > 0.5 ? vec3(0.0) : sky;
    float alpha = 1.0;

    if (hit) {
        // Crisp perspective-antialiased neon wireframe grid
        vec2 gCoord = hitPos.xz * 1.15;
        vec2 grid = abs(fract(gCoord - 0.5) - 0.5) / max(fwidth(gCoord), vec2(0.002));
        float wire = 1.0 - min(min(grid.x, grid.y), 1.0);
        float wireGlow = exp(-min(grid.x, grid.y) * 0.48) * 0.38;

        // Height + subtle spectrum accent on the flanking mountains
        float hVal = terrainHeight(hitPos.xz);
        float specAccent = audioFFT(clamp((abs(hitPos.x) - 1.0) * 0.15, 0.0, 0.65));
        vec3 roadCol = vec3(0.10, 0.92, 1.0);
        vec3 peakCol = vec3(1.0, 0.18, 0.72);
        vec3 wireCol = mix(roadCol, peakCol, smoothstep(0.15, 1.75, hVal));

        // Center highway lane stripes
        float lane = smoothstep(0.08, 0.02, abs(hitPos.x)) * step(0.45, fract(hitPos.z * 0.4));
        vec3 darkFill = vec3(0.028, 0.012, 0.072);
        vec3 surf = darkFill + wireCol * (wire * (1.35 + specAccent * 0.55) + wireGlow * (0.7 + 0.45 * uBeat));
        surf += vec3(1.0, 0.85, 0.35) * lane * 0.85;

        float fog = smoothstep(8.0, maxT, t);
        if (uParams.z > 0.5) {
            col = wireCol * (wire * 1.4 + wireGlow) * (1.0 - fog);
            alpha = clamp((wire + wireGlow) * (1.0 - fog), 0.0, 1.0);
        } else {
            col = mix(surf, sky, fog);
        }
    } else if (uParams.z > 0.5) {
        col = sunCol * sunMask * slice;
        alpha = clamp(sunMask * slice, 0.0, 1.0);
    }

    if (uParams.z < 0.5) {
        col += vec3(1.0, 0.25, 0.65) * exp(-abs(rd.y) * 18.0) * (0.26 + 0.22 * uBeat);
    }

    col = col / (1.0 + col * 0.22);
    col *= uParams.x;
    return vec4(col, alpha);
}
