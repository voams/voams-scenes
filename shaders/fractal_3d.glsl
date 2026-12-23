// @title Fractal 3D (Mandelbulb)
// @desc Sculpted 3D Mandelbulb object viewer with AO, studio lighting & intuitive orbit (drag: rotate, scroll: zoom, G: auto-spin)
// @transparent false
// @feedback false
// @zoom true
// @orbit true
// @audio true
// @scale 0.85

float deMandelbulb(vec3 pos, out float trap) {
    vec3 z = pos;
    float dr = 1.0;
    float r = 0.0;
    trap = 1e5;
    float power = 8.0 + 0.35 * sin(uTime * 0.25) + 0.15 * uBass;

    for (int i = 0; i < 8; ++i) {
        r = length(z);
        if (r > 2.2) break;
        trap = min(trap, r);

        float theta = acos(clamp(z.z / max(r, 1e-6), -1.0, 1.0));
        float phi = atan(z.y, z.x);
        dr = pow(r, power - 1.0) * power * dr + 1.0;

        float zr = pow(r, power);
        theta *= power;
        phi *= power;

        z = zr * vec3(sin(theta) * cos(phi), sin(phi) * sin(theta), cos(theta)) + pos;
    }
    return 0.5 * log(max(r, 1e-6)) * r / max(dr, 1e-6);
}

vec3 calcNormal(vec3 p) {
    float e = 0.0016;
    float t;
    vec2 k = vec2(1.0, -1.0);
    return normalize(
        k.xyy * deMandelbulb(p + k.xyy * e, t) +
        k.yyx * deMandelbulb(p + k.yyx * e, t) +
        k.yxy * deMandelbulb(p + k.yxy * e, t) +
        k.xxx * deMandelbulb(p + k.xxx * e, t)
    );
}

float calcAO(vec3 p, vec3 n) {
    float occ = 0.0;
    float sca = 1.0;
    float t;
    for (int i = 1; i <= 5; ++i) {
        float h = 0.02 + 0.045 * float(i);
        float d = deMandelbulb(p + h * n, t);
        occ += (h - d) * sca;
        sca *= 0.68;
    }
    return clamp(1.0 - 2.6 * occ, 0.08, 1.0);
}

vec4 effect(vec2 uv) {
    vec2 p = (gl_FragCoord.xy - 0.5 * uResolution) / uResolution.y;

    // Exact intuitive object orbit:
    //   drag RIGHT (uOrbit.x +) -> camera moves LEFT (-yaw) -> front face turns RIGHT!
    //   drag DOWN  (uOrbit.y +) -> camera moves UP (+pitch) -> front face tilts DOWN!
    float yaw = -uOrbit.x + uOrbit.z * 0.24;
    float pitch = clamp(uOrbit.y + 0.20, -1.25, 1.25);
    float dist = 2.65 / clamp(uZoom, 0.4, 3.5);

    vec3 ro = vec3(
        sin(yaw) * cos(pitch),
        sin(pitch),
        cos(yaw) * cos(pitch)
    ) * dist;
    vec3 fwd = normalize(-ro);
    vec3 right = normalize(cross(fwd, vec3(0.0, 1.0, 0.0)));
    vec3 up = cross(right, fwd);
    vec3 rd = normalize(fwd * 1.55 + right * p.x + up * p.y);

    vec3 bg = mix(vec3(0.004, 0.006, 0.014), vec3(0.012, 0.020, 0.044), clamp(rd.y * 0.5 + 0.5, 0.0, 1.0));
    vec3 col = uParams.z > 0.5 ? vec3(0.0) : bg;
    float alpha = uParams.z > 0.5 ? 0.0 : 1.0;

    float t = 0.05;
    float trap = 0.0;
    bool hit = false;
    int steps = 0;

    for (int i = 0; i < 84; ++i) {
        steps = i;
        vec3 pos = ro + rd * t;
        float d = deMandelbulb(pos, trap);
        if (d < 0.0012 * (1.0 + t * 0.45)) {
            hit = true;
            break;
        }
        t += d * 0.85;
        if (t > 12.0) break;
    }

    if (hit) {
        vec3 pos = ro + rd * t;
        vec3 n = calcNormal(pos);
        float ao = calcAO(pos, n);

        vec3 l1 = normalize(vec3(0.65, 0.82, 0.55));
        vec3 l2 = normalize(vec3(-0.75, -0.25, -0.50));
        vec3 v = -rd;

        float diff1 = max(dot(n, l1), 0.0);
        float diff2 = max(dot(n, l2), 0.0);
        float spec = pow(max(dot(n, normalize(l1 + v)), 0.0), 36.0);
        float fres = pow(1.0 - max(dot(n, v), 0.0), 3.2);

        vec3 pal = palette(trap * 1.45 + 0.25 + uMid * 0.12,
                           vec3(0.46, 0.48, 0.56), vec3(0.48, 0.42, 0.46),
                           vec3(1.0), vec3(0.08, 0.38, 0.72));

        vec3 surf = pal * (0.14 + 1.15 * diff1 + 0.35 * diff2) * ao;
        surf += vec3(1.0, 0.96, 0.90) * spec * (0.65 + 0.25 * uBeat) * ao;
        surf += vec3(0.28, 0.76, 1.00) * fres * (0.55 + 0.35 * uBeat) * ao;

        float fog = smoothstep(3.5, 11.5, t);
        col = mix(surf, bg, uParams.z > 0.5 ? 0.0 : fog);
        alpha = uParams.z > 0.5 ? (1.0 - fog) : 1.0;
    } else if (uParams.z < 0.5) {
        float glow = float(steps) / 84.0;
        col += vec3(0.18, 0.52, 0.92) * pow(glow, 2.8) * (0.45 + 0.25 * uBeat);
    }

    col = (col * (2.51 * col + 0.03)) / (col * (2.43 * col + 0.59) + 0.14);
    col = pow(max(col, vec3(0.0)), vec3(1.0 / 2.2));
    col *= uParams.x;
    return vec4(col, alpha);
}
