// @title Singularity Black Hole
// @desc Centered gravitational lensing black hole (click-drag to orbit, scroll to zoom, G auto-spin)
// @transparent false
// @feedback false
// @zoom true
// @orbit true
// @scale 0.75
// @param uDiskSpeed float 1.0 0.0 3.0 "Accretion Spin Speed"
// @param uDiskColor color #ff9c42 "Accretion Disk Tint"
// @param uRingGlow float 1.0 0.2 2.5 "Photon Ring Glow"
// @param uShowStars bool true "Starfield Background"

float fastFbm(vec2 p) {
    float v = 0.0, a = 0.5;
    mat2 m = mat2(0.8, 0.6, -0.6, 0.8);
    for (int i = 0; i < 3; ++i) {
        v += a * noise(p);
        p = m * p * 2.05 + vec2(11.3, 19.7);
        a *= 0.5;
    }
    return v;
}

vec4 effect(vec2 uv) {
    vec2 p = (gl_FragCoord.xy - 0.5 * uResolution) / uResolution.y;

    // Roll in 2D screen space BEFORE constructing ray so the singularity is ALWAYS dead-center!
    p *= rot2(0.16);

    float yaw = uOrbit.x + uOrbit.z * 0.14;
    float pitch = clamp(0.24 + uOrbit.y, -1.25, 1.25);

    float camDist = 11.8 / clamp(uZoom, 0.25, 4.0);
    vec3 ro = vec3(0.0, 0.0, camDist);
    vec3 rd = normalize(vec3(p, -1.35));

    // Orbit camera cleanly around origin (0,0,0)
    ro.yz *= rot2(pitch);
    rd.yz *= rot2(pitch);
    ro.xz *= rot2(yaw);
    rd.xz *= rot2(yaw);

    vec3 pos = ro;
    vec3 vel = rd;
    vec3 accum = vec3(0.0);
    float alphaAcc = 0.0;
    float eventHorizon = 0.70 + 0.04 * uBeat;
    float maxR = camDist + 14.0;
    bool captured = false;

    for (int i = 0; i < 64; ++i) {
        float r2 = dot(pos, pos);
        float r = sqrt(r2);

        if (r < eventHorizon) {
            captured = true;
            break;
        }

        vec3 grav = -pos * (1.28 / (r2 * r + 0.04));
        // Adaptive step grows smoothly when zoomed far out so rays ALWAYS reach the black hole
        float stepSize = clamp(r * 0.11, 0.055, max(0.55, (r - 3.5) * 0.45));
        vel = normalize(vel + grav * stepSize);
        vec3 nextPos = pos + vel * stepSize;

        float diskDist = abs(pos.y);
        float radial = length(pos.xz);
        if (radial > eventHorizon * 1.32 && radial < 3.4 && diskDist < 0.24) {
            float ang = atan(pos.z, pos.x);
            float swirl = ang + (3.2 / (radial + 0.3)) + uTime * 0.95 * uDiskSpeed;
            vec2 diskP = vec2(cos(swirl), sin(swirl)) * (radial * 1.55);
            float n = fastFbm(diskP + vec2(radial * 1.4 - uTime * 0.3 * uDiskSpeed, uTime * 0.15 * uDiskSpeed));
            float radialMask = smoothstep(eventHorizon * 1.32, eventHorizon * 1.65, radial) *
                               smoothstep(3.4, 1.45, radial);
            float verticalMask = exp(-diskDist * diskDist * 105.0);
            float density = radialMask * verticalMask * smoothstep(0.26, 0.80, n);

            float doppler = clamp(0.75 + 0.55 * dot(normalize(vec3(-pos.z, 0.0, pos.x)), rd), 0.35, 1.55);
            float heat = clamp(1.42 - (radial - eventHorizon) * 0.45, 0.0, 1.0);
            vec3 coolEdge = uDiskColor * vec3(0.72, 0.36, 0.18);
            vec3 hotCore = mix(uDiskColor, vec3(1.0, 0.94, 0.86), 0.35);
            vec3 hotCol = mix(coolEdge, hotCore, heat);
            hotCol = mix(hotCol, vec3(0.85, 0.94, 1.0), pow(heat, 3.0) * 0.65);

            accum += hotCol * density * doppler * (0.22 + 0.10 * uVolume) * (1.0 - alphaAcc * 0.5);
            alphaAcc = clamp(alphaAcc + density * 0.18, 0.0, 1.0);
        }

        float photonRing = exp(-abs(r - eventHorizon * 1.24) * 18.0) * 0.028 * uRingGlow;
        accum += mix(vec3(0.95, 0.78, 0.55), uDiskColor, 0.45) * photonRing * (0.85 + 0.65 * uBeat);

        pos = nextPos;
        if (r > maxR) break;
    }

    vec3 bg = vec3(0.005, 0.007, 0.015);
    if (!captured && uShowStars && uParams.z < 0.5) {
        vec3 sdir = normalize(vel);
        vec2 skyUV = vec2(atan(sdir.z, sdir.x) / TAU + 0.5, asin(clamp(sdir.y, -1.0, 1.0)) / PI + 0.5);
        vec2 sg = skyUV * vec2(180.0, 90.0);
        vec2 sid = floor(sg);
        vec2 sf = fract(sg) - 0.5;
        vec2 rnd = hash22(sid);
        float st = smoothstep(0.16, 0.0, length(sf - (rnd - 0.5) * 0.6)) * step(0.86, rnd.x);
        bg += mix(vec3(0.65, 0.82, 1.0), vec3(1.0, 0.86, 0.72), rnd.y) * st * 0.9;
    }

    vec3 col = (uParams.z > 0.5 ? accum : (bg + accum));
    col = (col * (2.51 * col + 0.03)) / (col * (2.43 * col + 0.59) + 0.14);
    col *= uParams.x;

    float alpha = uParams.z > 0.5 ? clamp(max(captured ? 0.96 : 0.0, max(alphaAcc, length(accum) * 1.35)), 0.0, 1.0) : 1.0;
    return vec4(col, alpha);
}
