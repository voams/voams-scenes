// @title Fractal 3D (Mandelbulb / Mandelbox / Apollonian)
// @desc Cinematic 3D raymarched fractals with AO, soft shadows & orbit camera (drag: orbit, scroll: zoom, G: auto-spin, M: mode)
// @transparent false
// @feedback false
// @zoom true
// @orbit true
// @modes Mandelbulb | Mandelbox | Apollonian Sponge
// @audio true
// @scale 0.85

// 1. Classic Power-8 3D Mandelbulb Distance Estimator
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

// 2. Architectural 3D Mandelbox Distance Estimator
float deMandelbox(vec3 p, out float trap) {
    vec3 z = p;
    float dr = 1.0;
    float scale = 2.65;
    float minR2 = 0.25;
    float fixR2 = 1.0;
    trap = 1e5;

    for (int i = 0; i < 10; ++i) {
        z = clamp(z, -1.0, 1.0) * 2.0 - z;
        float r2 = dot(z, z);
        trap = min(trap, r2);
        if (r2 < minR2) {
            float t = fixR2 / minR2;
            z *= t;
            dr *= t;
        } else if (r2 < fixR2) {
            float t = fixR2 / max(r2, 1e-5);
            z *= t;
            dr *= t;
        }
        z = z * scale + p;
        dr = dr * abs(scale) + 1.0;
    }
    return length(z) / max(abs(dr), 1e-5);
}

// 3. Infinite 3D Apollonian Gasket / Kleinian Sponge
float deApollonian(vec3 p, out float trap) {
    float s = 1.0;
    trap = 1e5;
    for (int i = 0; i < 8; ++i) {
        p = -1.0 + 2.0 * fract(0.5 * p + 0.5);
        float r2 = dot(p, p);
        trap = min(trap, r2);
        float k = (1.18 + 0.04 * sin(uTime * 0.35)) / max(r2, 1e-4);
        p *= k;
        s *= k;
    }
    return (0.25 * abs(p.y)) / max(s, 1e-4);
}

float mapDE(vec3 p, out float trap) {
    if (uSceneMode == 1) return deMandelbox(p * 1.45, trap) / 1.45;
    if (uSceneMode == 2) return deApollonian(p * 0.85 + vec3(0.0, 0.2, uTime * 0.12), trap) / 0.85;
    return deMandelbulb(p, trap);
}

vec3 calcNormal(vec3 p) {
    float e = 0.0016;
    float t;
    vec2 k = vec2(1.0, -1.0);
    return normalize(
        k.xyy * mapDE(p + k.xyy * e, t) +
        k.yyx * mapDE(p + k.yyx * e, t) +
        k.yxy * mapDE(p + k.yxy * e, t) +
        k.xxx * mapDE(p + k.xxx * e, t)
    );
}

float calcAO(vec3 p, vec3 n) {
    float occ = 0.0;
    float sca = 1.0;
    float t;
    for (int i = 1; i <= 5; ++i) {
        float h = 0.02 + 0.045 * float(i);
        float d = mapDE(p + h * n, t);
        occ += (h - d) * sca;
        sca *= 0.68;
    }
    return clamp(1.0 - 2.6 * occ, 0.08, 1.0);
}

vec4 effect(vec2 uv) {
    vec2 p = (gl_FragCoord.xy - 0.5 * uResolution) / uResolution.y;

    vec3 ro;
    vec3 fwd;
    float fly = uOrbit.z;
    float fov = 1.55;
    if (uSceneMode == 1) {
        // Mode 2 (Mandelbox): slow graceful swooping orbit — glides close & pulls back, never clips inside walls!
        float yaw = uOrbit.x + fly * 0.14;
        float pitch = clamp(uOrbit.y + 0.22 + 0.20 * sin(fly * 0.19), -1.20, 1.20);
        float dist = (2.85 + 0.55 * sin(fly * 0.21)) / clamp(uZoom, 0.45, 3.0);
        ro = vec3(sin(yaw) * cos(pitch), sin(pitch), cos(yaw) * cos(pitch)) * dist;
        fwd = normalize(-ro);
    } else if (uSceneMode == 2) {
        // Mode 3 (Apollonian Sponge): slow drone gliding through open arches with collision push-out!
        ro = vec3(
            sin(fly * 0.18) * 0.16,
            0.26 + cos(fly * 0.15) * 0.08,
            fly * 0.14
        );
        // Prevent camera from ever clipping inside a sphere/wall
        float dummyTrap = 0.0;
        float camD = mapDE(ro, dummyTrap);
        if (camD < 0.22) {
            ro += calcNormal(ro) * (0.22 - camD);
        }
        float lookYaw = uOrbit.x * 0.65 + sin(fly * 0.16) * 0.14;
        float lookPitch = clamp(uOrbit.y * 0.55, -0.85, 0.85);
        fwd = normalize(vec3(sin(lookYaw) * cos(lookPitch), sin(lookPitch), cos(lookYaw) * cos(lookPitch)));
        fov = 1.50 * clamp(uZoom, 0.55, 3.0);
    } else {
        // Mode 1 (Mandelbulb): centered orbit camera (matches standard drag direction)
        float yaw = uOrbit.x + uOrbit.z * 0.24;
        float pitch = clamp(uOrbit.y + 0.20, -1.25, 1.25);
        float dist = 2.65 / clamp(uZoom, 0.4, 3.5);
        ro = vec3(
            sin(yaw) * cos(pitch),
            sin(pitch),
            cos(yaw) * cos(pitch)
        ) * dist;
        fwd = normalize(-ro);
    }
    vec3 right = normalize(cross(fwd, vec3(0.0, 1.0, 0.0)));
    vec3 up = cross(right, fwd);
    vec3 rd = normalize(fwd * fov + right * p.x + up * p.y);

    // True dark linear midnight backdrop (prevents pastel washed-out blue after gamma!)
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
        float d = mapDE(pos, trap);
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

        vec3 pal = (uSceneMode == 1)
            ? palette(trap * 0.55 + 0.15, vec3(0.45, 0.48, 0.55), vec3(0.42, 0.36, 0.30), vec3(1.0), vec3(0.05, 0.25, 0.52))
            : (uSceneMode == 2)
            ? palette(trap * 0.90 + uTime * 0.05, vec3(0.42, 0.46, 0.52), vec3(0.45, 0.40, 0.38), vec3(1.0), vec3(0.00, 0.33, 0.62))
            : palette(trap * 1.45 + 0.25 + uMid * 0.12, vec3(0.46, 0.48, 0.56), vec3(0.48, 0.42, 0.46), vec3(1.0), vec3(0.08, 0.38, 0.72));

        vec3 surf = pal * (0.14 + 1.15 * diff1 + 0.35 * diff2) * ao;
        surf += vec3(1.0, 0.96, 0.90) * spec * (0.65 + 0.25 * uBeat) * ao;
        surf += vec3(0.28, 0.76, 1.00) * fres * (0.55 + 0.35 * uBeat) * ao;

        float fog = smoothstep(3.5, 11.5, t);
        col = mix(surf, bg, uParams.z > 0.5 ? 0.0 : fog);
        alpha = uParams.z > 0.5 ? (1.0 - fog) : 1.0;
    } else if (uParams.z < 0.5) {
        // Subtle step-based volumetric rim glow around the fractal silhouette
        float glow = float(steps) / 84.0;
        col += vec3(0.18, 0.52, 0.92) * pow(glow, 2.8) * (0.45 + 0.25 * uBeat);
    }

    // ACES-like filmic curve
    col = (col * (2.51 * col + 0.03)) / (col * (2.43 * col + 0.59) + 0.14);
    col = pow(max(col, vec3(0.0)), vec3(1.0 / 2.2));
    col *= uParams.x;
    return vec4(col, alpha);
}
