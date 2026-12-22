// @title Synthwave Outrun Terrain
// @desc 3D procedural neon wireframe mountain valley & retro sunset reacting to bass
// @transparent false
// @feedback false
// @zoom true
// @orbit true
// @audio true
// @scale 0.85

float terrainHeight(vec2 xz) {
    // Flat synthwave highway down the center (|x| < 1.3), rising mountains on both sides
    float valley = smoothstep(1.1, 3.6, abs(xz.x));
    float f1 = noise(xz * 0.35);
    float f2 = noise(xz * 0.75 + vec2(4.2, 9.1)) * 0.45;
    float peaks = (f1 + f2) * valley;

    // Bass & frequency spectrum gently lift the flanking mountain ridges
    float freqSample = audioFFT(clamp((abs(xz.x) - 1.0) * 0.14, 0.0, 0.65));
    float audioLift = 1.0 + uBass * 0.65 + freqSample * 0.85;
    return peaks * 2.4 * audioLift;
}

vec4 effect(vec2 uv) {
    vec2 p = (gl_FragCoord.xy - 0.5 * uResolution) / uResolution.y;

    float scrollZ = uTime * 3.8;
    float camYaw = uOrbit.x * 0.45 + sin(uOrbit.z * 0.25) * 0.08;
    float camPitch = clamp(-0.10 + uOrbit.y * 0.35, -0.45, 0.35);

    vec3 ro = vec3(sin(uOrbit.z * 0.22) * 0.35, 1.35 + 0.10 * uBeat, -scrollZ);
    vec3 rd = normalize(vec3(p, -1.45 * clamp(uZoom, 0.45, 2.5)));
    rd.yz *= rot2(-camPitch);
    rd.xz *= rot2(-camYaw);

    // Retro synthwave twilight sky gradient + starfield + striped sunset sun
    vec3 skyTop = vec3(0.03, 0.015, 0.11);
    vec3 skyMid = vec3(0.20, 0.04, 0.30);
    vec3 skyHor = vec3(0.95, 0.24, 0.48);
    float hGrad = clamp(rd.y * 2.2 + 0.05, 0.0, 1.0);
    vec3 sky = mix(skyHor, skyMid, smoothstep(0.0, 0.35, hGrad));
    sky = mix(sky, skyTop, smoothstep(0.30, 0.95, hGrad));

    // Twinkling stars high in the sky
    if (rd.y > 0.05) {
        vec2 suv = rd.xy / (rd.y + 0.35) * 28.0;
        vec2 sid = floor(suv);
        vec2 sf = fract(suv) - 0.5;
        vec2 rnd = hash22(sid);
        float star = smoothstep(0.11, 0.0, length(sf - (rnd - 0.5) * 0.6)) * step(0.86, rnd.x);
        sky += vec3(0.8, 0.9, 1.0) * star * smoothstep(0.05, 0.35, rd.y) * 0.9;
    }

    // Iconic striped Outrun Sun sitting on the horizon
    vec2 sunPos = vec2(0.0, 0.20);
    vec2 sp = vec2(rd.x, rd.y) - sunPos;
    float sunR = 0.23 + 0.012 * uBeat;
    float sunD = length(sp);
    float sunMask = smoothstep(sunR + 0.006, sunR - 0.006, sunD);
    // Horizontal retro scan cuts across lower half of the sun
    float slice = 1.0;
    if (sp.y < 0.02) {
        float stripe = fract((sp.y + uTime * 0.035) * 26.0);
        float cutWidth = clamp((0.02 - sp.y) * 2.8, 0.08, 0.68);
        slice = step(cutWidth, stripe);
    }
    vec3 sunCol = mix(vec3(1.0, 0.18, 0.55), vec3(1.0, 0.88, 0.25), clamp((sp.y + sunR) / (2.0 * sunR), 0.0, 1.0));
    sky += sunCol * sunMask * slice * 1.45;
    sky += vec3(1.0, 0.30, 0.62) * exp(-sunD * 5.2) * (0.45 + 0.35 * uBeat);

    // Raymarch the procedural 3D mountain terrain
    float t = 0.4;
    float maxT = 36.0;
    bool hit = false;
    vec3 hitPos = vec3(0.0);

    for (int i = 0; i < 64; ++i) {
        vec3 pos = ro + rd * t;
        float h = terrainHeight(pos.xz);
        float diff = pos.y - h;
        if (diff < 0.02) {
            // Binary refine once for crisp wireframe edges
            t -= 0.5 * max(0.05, diff);
            hitPos = ro + rd * t;
            hit = true;
            break;
        }
        t += clamp(diff * 0.52, 0.08, 1.15);
        if (t > maxT) break;
    }

    vec3 col = uParams.z > 0.5 ? vec3(0.0) : sky;
    float alpha = 1.0;

    if (hit) {
        // Crisp perspective-antialiased neon wireframe grid on the 3D mesh
        vec2 gCoord = hitPos.xz * 1.15;
        vec2 grid = abs(fract(gCoord - 0.5) - 0.5) / max(fwidth(gCoord), vec2(0.002));
        float wire = 1.0 - min(min(grid.x, grid.y), 1.0);
        float wireGlow = exp(-min(grid.x, grid.y) * 0.45) * 0.42;

        // Height-based neon palette: electric cyan road -> hot magenta/violet peaks
        float hVal = terrainHeight(hitPos.xz);
        vec3 roadCol = vec3(0.10, 0.92, 1.0);
        vec3 peakCol = vec3(1.0, 0.18, 0.72);
        vec3 wireCol = mix(roadCol, peakCol, smoothstep(0.15, 1.8, hVal));

        // Center highway lane stripes
        float lane = smoothstep(0.08, 0.02, abs(hitPos.x)) * step(0.45, fract(hitPos.z * 0.4));
        vec3 darkFill = vec3(0.03, 0.012, 0.075) * (1.0 - smoothstep(0.0, 2.2, hVal) * 0.5);
        vec3 surf = darkFill + wireCol * (wire * 1.45 + wireGlow * (0.7 + 0.5 * uBeat));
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

    // Horizon neon haze
    if (uParams.z < 0.5) {
        col += vec3(1.0, 0.25, 0.65) * exp(-abs(rd.y) * 18.0) * (0.28 + 0.25 * uBeat);
    }

    col = col / (1.0 + col * 0.22);
    col *= uParams.x;
    return vec4(col, alpha);
}
