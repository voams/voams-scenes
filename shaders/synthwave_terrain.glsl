// @title Synthwave Outrun Terrain
// @desc Fixed-camera neon wireframe mountain valley & retro sunset reacting to bass
// @transparent false
// @feedback false
// @zoom false
// @orbit false
// @audio true
// @scale 1.0

float terrainHeight(vec2 xz) {
    // Wide flat synthwave highway down the center (|x| < 1.35), smooth rolling mountains on sides
    float valley = smoothstep(1.30, 4.2, abs(xz.x));
    float ridge = noise(xz * 0.30);
    float audioLift = 1.0 + uBass * 0.42;
    return ridge * valley * 2.35 * audioLift;
}

vec4 effect(vec2 uv) {
    vec2 p = (gl_FragCoord.xy - 0.5 * uResolution) / uResolution.y;

    // Clean fixed Outrun highway camera (no orbit/roll)
    float scrollZ = uTime * 3.6;
    vec3 ro = vec3(0.0, 1.38, -scrollZ);
    vec3 rd = normalize(vec3(p, -1.52));
    rd.yz *= rot2(0.08);

    // Retro synthwave twilight sky gradient
    vec3 skyTop = vec3(0.028, 0.014, 0.105);
    vec3 skyMid = vec3(0.18, 0.04, 0.28);
    vec3 skyHor = vec3(0.82, 0.20, 0.44);
    float hGrad = clamp(rd.y * 2.2 + 0.06, 0.0, 1.0);
    vec3 sky = mix(skyHor, skyMid, smoothstep(0.0, 0.36, hGrad));
    sky = mix(sky, skyTop, smoothstep(0.32, 0.95, hGrad));

    // Iconic striped Outrun Sun centered cleanly above the highway
    vec2 sp = rd.xy - vec2(0.0, 0.12);
    float sunR = 0.17 + 0.008 * uBeat;
    float sunD = length(sp);
    float sunMask = smoothstep(sunR + 0.004, sunR - 0.004, sunD);

    // Twinkling stars high in the sky (masked behind the sun)
    if (rd.y > 0.06) {
        vec2 suv = rd.xy / (rd.y + 0.35) * 26.0;
        vec2 sid = floor(suv);
        vec2 sf = fract(suv) - 0.5;
        vec2 rnd = hash22(sid);
        float star = smoothstep(0.10, 0.0, length(sf - (rnd - 0.5) * 0.6)) * step(0.87, rnd.x);
        sky += vec3(0.82, 0.90, 1.0) * star * smoothstep(0.06, 0.36, rd.y) * (1.0 - sunMask) * 0.85;
    }

    float slice = 1.0;
    if (sp.y < 0.02 && sunMask > 0.0) {
        float stripe = fract((sp.y + uTime * 0.028) * 32.0);
        float cutWidth = clamp((0.02 - sp.y) * 3.4, 0.08, 0.62);
        slice = step(cutWidth, stripe);
    }
    vec3 sunCol = mix(vec3(1.0, 0.18, 0.55), vec3(1.0, 0.88, 0.25), clamp((sp.y + sunR) / (2.0 * sunR), 0.0, 1.0));
    sky += sunCol * sunMask * slice * 1.38;
    sky += vec3(1.0, 0.28, 0.58) * exp(-sunD * 6.2) * (0.38 + 0.26 * uBeat);

    // Solid hole-free raymarch with exact bisection refinement + sky early-out
    float maxT = 30.0;
    bool hit = false;
    vec3 hitPos = vec3(0.0);
    float tHit = maxT;

    if (rd.y < 0.18) {
        float tPrev = 0.5;
        float t = 0.5;
        const float DT = 0.42;
        for (int i = 0; i < 60; ++i) {
            vec3 pos = ro + rd * t;
            float diff = pos.y - terrainHeight(pos.xz);
            if (diff <= 0.0) {
                // Exact binary refinement between tPrev (above) and t (below) — zero holes/floating islands!
                float lo = tPrev;
                float hi = t;
                for (int b = 0; b < 5; ++b) {
                    float mid = 0.5 * (lo + hi);
                    vec3 mp = ro + rd * mid;
                    if (mp.y - terrainHeight(mp.xz) <= 0.0) hi = mid;
                    else lo = mid;
                }
                tHit = hi;
                hitPos = ro + rd * tHit;
                hit = true;
                break;
            }
            tPrev = t;
            t += DT * (1.0 + t * 0.032);
            if (t > maxT) break;
        }
    }

    vec3 col = uParams.z > 0.5 ? vec3(0.0) : sky;
    float alpha = 1.0;

    if (hit) {
        // Crisp full-res perspective-antialiased neon wireframe grid
        vec2 gCoord = hitPos.xz * 1.15;
        vec2 grid = abs(fract(gCoord - 0.5) - 0.5) / max(fwidth(gCoord), vec2(0.0015));
        float wire = 1.0 - min(min(grid.x, grid.y), 1.0);
        float wireGlow = exp(-min(grid.x, grid.y) * 0.55) * 0.34;

        float hVal = terrainHeight(hitPos.xz);
        float specAccent = audioFFT(clamp((abs(hitPos.x) - 1.1) * 0.14, 0.0, 0.65));
        vec3 roadCol = vec3(0.10, 0.92, 1.0);
        vec3 peakCol = vec3(1.0, 0.18, 0.72);
        vec3 wireCol = mix(roadCol, peakCol, smoothstep(0.15, 1.75, hVal));

        // Center highway dashed line
        float lane = smoothstep(0.075, 0.018, abs(hitPos.x)) * step(0.45, fract(hitPos.z * 0.4));
        vec3 darkFill = vec3(0.025, 0.012, 0.068);
        vec3 surf = darkFill + wireCol * (wire * (1.35 + specAccent * 0.50) + wireGlow * (0.65 + 0.40 * uBeat));
        surf += vec3(1.0, 0.85, 0.35) * lane * 0.85;

        // Soft transparent atmospheric distance fog (smooth blend into sky, never a harsh wall)
        float fog = pow(smoothstep(10.0, maxT, tHit), 1.6);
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
        col += vec3(0.95, 0.24, 0.58) * exp(-abs(rd.y) * 20.0) * 0.20;
    }

    col = col / (1.0 + col * 0.22);
    col *= uParams.x;
    return vec4(col, alpha);
}
