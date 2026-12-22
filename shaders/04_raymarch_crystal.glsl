// @title 3D Raymarched Crystal
// @desc Real-time 3D SDF fractal crystal (click-drag to orbit, scroll to zoom, G auto-spin)
// @transparent false
// @feedback false
// @zoom true
// @orbit true
// @scale 0.85
// @param uFoldScale float 0.28 0.16 0.42 "Fractal Fold"
// @param uGlowAmount float 1.0 0.2 2.5 "Crystal Glow"
// @param uAccentColor color #5094ff "Rim Accent Color"

float sdOctahedron(vec3 p, float s) {
    p = abs(p);
    return (p.x + p.y + p.z - s) * 0.57735027;
}

float sdTorus(vec3 p, vec2 t) {
    vec2 q = vec2(length(p.xz) - t.x, p.y);
    return length(q) - t.y;
}

float smin(float a, float b, float k) {
    float h = clamp(0.5 + 0.5 * (b - a) / k, 0.0, 1.0);
    return mix(b, a, h) - k * h * (1.0 - h);
}

float mapScene(vec3 p) {
    vec3 q = p;
    q.xz *= rot2(uOrbit.z * 0.45);
    q.xy *= rot2(uOrbit.z * 0.31);

    vec3 fp = q;
    for (int i = 0; i < 3; ++i) {
        fp = abs(fp) - vec3(uFoldScale + 0.05 * uBass);
        fp.xz *= rot2(0.55 + 0.12 * sin(uTime * 0.7));
        fp.yz *= rot2(0.42);
    }

    float oct = sdOctahedron(fp, 0.36 + 0.06 * uBeat);
    float tor = sdTorus(q, vec2(0.92 + 0.06 * sin(uTime + uMid * 1.5), 0.14 + 0.03 * uBass));
    float disp = sin(q.x * 6.0 + uTime * 2.0) * sin(q.y * 6.0) * sin(q.z * 6.0) * (0.022 + 0.02 * uTreble);

    return smin(oct, tor, 0.25) + disp;
}

vec3 calcNormal(vec3 p) {
    vec2 e = vec2(0.0018, 0.0);
    return normalize(vec3(
        mapScene(p + e.xyy) - mapScene(p - e.xyy),
        mapScene(p + e.yxy) - mapScene(p - e.yxy),
        mapScene(p + e.yyx) - mapScene(p - e.yyx)
    ));
}

vec4 effect(vec2 uv) {
    vec2 p = (gl_FragCoord.xy - 0.5 * uResolution) / uResolution.y;

    float camDist = (4.8 - 0.18 * uBeat) / clamp(uZoom, 0.25, 4.0);
    vec3 ro = vec3(0.0, 0.0, camDist);
    vec3 rd = normalize(vec3(p, -1.55));

    float yaw = uOrbit.x;
    float pitch = clamp(uOrbit.y, -1.35, 1.35);
    ro.yz *= rot2(pitch);
    rd.yz *= rot2(pitch);
    ro.xz *= rot2(yaw);
    rd.xz *= rot2(yaw);

    float t = 0.0;
    float maxT = camDist + 14.0;
    float glow = 0.0;
    bool hit = false;

    for (int i = 0; i < 64; ++i) {
        vec3 pos = ro + rd * t;
        float d = mapScene(pos);
        glow += exp(-abs(d) * 7.5) * 0.030;
        if (d < 0.002) {
            hit = true;
            break;
        }
        t += d * 0.88;
        if (t > maxT) break;
    }

    vec3 bg = mix(vec3(0.02, 0.025, 0.055), vec3(0.005, 0.006, 0.015), length(p));
    vec3 col = uParams.z > 0.5 ? vec3(0.0) : bg;

    vec3 glowCol = palette(t * 0.12 + uTime * 0.08 + uMid * 0.2,
                           vec3(0.45, 0.45, 0.65),
                           vec3(0.45, 0.40, 0.45),
                           vec3(1.0, 1.0, 1.0),
                           vec3(0.0, 0.35, 0.68));

    if (hit) {
        vec3 pos = ro + rd * t;
        vec3 n = calcNormal(pos);
        vec3 l1 = normalize(vec3(1.2, 1.5, 1.8));
        vec3 l2 = normalize(vec3(-1.5, -0.8, 0.6));

        float diff1 = max(dot(n, l1), 0.0);
        float diff2 = max(dot(n, l2), 0.0);
        float spec = pow(max(dot(reflect(-l1, n), -rd), 0.0), 36.0);
        float fresnel = pow(1.0 - max(dot(n, -rd), 0.0), 3.0);

        vec3 irid = palette(dot(n, vec3(0.5, 0.8, 0.3)) * 0.6 + fresnel * 0.8 + uTime * 0.1,
                            vec3(0.5), vec3(0.5), vec3(1.0), vec3(0.05, 0.38, 0.72));
        col = irid * (0.20 + 0.75 * diff1) + uAccentColor * diff2 * 0.45;
        col += vec3(1.0, 0.96, 1.0) * spec * 1.1;
        col += mix(irid, uAccentColor, 0.35) * fresnel * (1.2 + uBeat * 0.8);
        if (uParams.z < 0.5) {
            col = mix(col, bg, smoothstep(camDist + 3.0, maxT, t));
        }
    }

    col += glowCol * glow * uGlowAmount * (0.65 + 0.75 * uVolume);
    col = col / (1.0 + col * 0.4);
    col = pow(max(col, vec3(0.0)), vec3(0.92)) * uParams.x;

    float alpha = uParams.z > 0.5 ? clamp((hit ? 1.0 : glow * 1.2), 0.0, 1.0) : 1.0;
    return vec4(col, alpha);
}
