// @title GPU Navier-Stokes Liquid Simulator
// @desc Real-time incompressible GPU fluid physics (click/touch-drag to stir, C clear)
// @transparent false
// @feedback false
// @zoom false
// @audio true
//
// @buffer velocity   rg16f   scale=0.35 pingpong
// @buffer curl       r16f    scale=0.35
// @buffer divergence r16f    scale=0.35
// @buffer pressure   r16f    scale=0.35 pingpong
// @buffer dye        rgba16f scale=0.80 pingpong
//
// @pass splat_vel      -> velocity   (1x)
// @pass curl_pass      -> curl       (1x)
// @pass vorticity      -> velocity   (1x)
// @pass div_pass       -> divergence (1x)
// @pass pressure_warm  -> pressure   (1x)
// @pass jacobi         -> pressure   (18x)
// @pass grad_sub       -> velocity   (1x)
// @pass advect_vel     -> velocity   (1x)
// @pass splat_dye      -> dye        (1x)
// @pass advect_dye     -> dye        (1x)
// @pass display        -> screen     (1x)
//
// @param uVorticity      float 28.0  0.0   55.0  "Swirl / Vorticity"
// @param uVelDissipation float 0.988 0.94  0.999 "Fluid Momentum"
// @param uDyeDissipation float 0.986 0.94  0.998 "Liquid Persistence"
// @param uBrushSize      float 0.022 0.008 0.06  "Brush Size"
// @param uViewMode       float 0.0   0.0   2.0   "View Mode (0=Liquid 1=Silk 2=Curl)"
// @param uGloss          float 1.25  0.0   2.5   "3D Liquid Gloss"
// @param uAutoSwirl      bool  true              "Ambient Vortex Jets"
// @param uHoverStir      bool  true              "Stir on Mouse Hover"
// @param uColorA         color #3b82f6           "Primary Pigment"
// @param uColorB         color #ec4899           "Secondary Pigment"

float simDt() {
    return clamp(uDeltaTime, 0.004, 0.022);
}

// Aspect-corrected distance to a 2D line segment in UV space
float aspectSegDist(vec2 uv, vec2 a, vec2 b, float aspect) {
    vec2 p  = vec2(uv.x * aspect, uv.y);
    vec2 pa = vec2(a.x  * aspect, a.y);
    vec2 pb = vec2(b.x  * aspect, b.y);
    return sdSegment(p, pa, pb);
}

float aspectPtDist(vec2 uv, vec2 c, float aspect) {
    vec2 d = uv - c;
    d.x *= aspect;
    return length(d);
}

void getAmbientJet(int idx, out vec2 pos, out vec2 dir, out vec3 col) {
    float t = uTime;
    float boost = 1.0 + uBass * 1.1 + uBeat * 1.4;
    if (idx == 0) {
        float a = t * 0.62;
        pos = vec2(0.5 + 0.28 * cos(a), 0.5 + 0.24 * sin(a * 1.35));
        dir = normalize(vec2(-sin(a) * 0.9 + 0.35 * cos(t * 1.7), cos(a * 1.35) * 1.2)) * (0.42 * boost);
        col = mix(uColorA, vec3(0.15, 0.92, 0.95), 0.35 + 0.35 * sin(t * 0.7));
    } else if (idx == 1) {
        float a = t * 0.54 + PI;
        pos = vec2(0.5 + 0.28 * cos(a * 1.1), 0.5 + 0.25 * sin(a * 0.9));
        dir = normalize(vec2(-sin(a * 1.1), cos(a * 0.9))) * (0.42 * boost);
        col = mix(uColorB, vec3(1.0, 0.65, 0.22), 0.30 + 0.30 * cos(t * 0.6));
    } else {
        float a = t * 0.85 + 2.1;
        pos = vec2(0.5 + 0.16 * cos(a * 1.5), 0.5 + 0.18 * sin(a));
        dir = normalize(vec2(cos(a * 2.0), sin(a * 2.0))) * (0.34 * boost);
        col = mix(uColorA, uColorB, 0.5 + 0.5 * sin(t * 1.1));
    }
}

// 1. Inject mouse/touch stroke velocity + ambient vortex jets
vec4 pass_splat_vel(vec2 uv) {
    vec2 vel = texture(uBuf_velocity, uv).xy;
    float aspect = uResolution.x / max(1.0, uResolution.y);

    vec2 curUV  = uMouse.xy / max(vec2(1.0), uResolution);
    vec2 prevUV = uMousePrev.xy / max(vec2(1.0), uResolution);
    vec2 delta  = curUV - prevUV;
    float moveLen = length(delta);

    bool pressed = (uMousePrev.z > 0.5);
    bool activePointer = (pressed || (uHoverStir && moveLen > 0.0005)) && moveLen < 0.35;
    if (activePointer) {
        float radius = uBrushSize * (pressed ? 1.15 : 0.85);
        float d = aspectSegDist(uv, prevUV, curUV, aspect);
        float splat = exp(-(d * d) / max(0.00004, radius * radius));
        float force = pressed ? 18.0 : 10.0;
        vel += delta * vec2(aspect, 1.0) * force * splat;
    }

    if (uAutoSwirl) {
        for (int i = 0; i < 3; ++i) {
            vec2 jp, jd;
            vec3 jc;
            getAmbientJet(i, jp, jd, jc);
            float d = aspectPtDist(uv, jp, aspect);
            float r = uBrushSize * 1.15;
            float s = exp(-(d * d) / max(0.00005, r * r));
            vel += jd * s * 1.45;
        }
    }

    // Clamp max velocity for rock-solid numerical stability
    float spd = length(vel);
    if (spd > 18.0) vel *= (18.0 / spd);
    return vec4(vel, 0.0, 1.0);
}

// 2. Compute scalar curl (vorticity) of the velocity field
vec4 pass_curl_pass(vec2 uv) {
    vec2 t = uBuf_velocity_Texel;
    float L = texture(uBuf_velocity, uv - vec2(t.x, 0.0)).y;
    float R = texture(uBuf_velocity, uv + vec2(t.x, 0.0)).y;
    float T = texture(uBuf_velocity, uv + vec2(0.0, t.y)).x;
    float B = texture(uBuf_velocity, uv - vec2(0.0, t.y)).x;
    float c = 0.5 * ((R - L) - (T - B));
    return vec4(c, 0.0, 0.0, 1.0);
}

// 3. Vorticity confinement (restores swirling micro-eddies lost to numerical diffusion)
vec4 pass_vorticity(vec2 uv) {
    vec2 t = uBuf_velocity_Texel;
    float L = texture(uBuf_curl, uv - vec2(t.x, 0.0)).x;
    float R = texture(uBuf_curl, uv + vec2(t.x, 0.0)).x;
    float T = texture(uBuf_curl, uv + vec2(0.0, t.y)).x;
    float B = texture(uBuf_curl, uv - vec2(0.0, t.y)).x;
    float C = texture(uBuf_curl, uv).x;

    vec2 force = 0.5 * vec2(abs(T) - abs(B), abs(R) - abs(L));
    force /= (length(force) + 0.0001);
    force *= uVorticity * C;
    force.y *= -1.0;

    vec2 vel = texture(uBuf_velocity, uv).xy;
    vel += force * simDt();
    float spd = length(vel);
    if (spd > 18.0) vel *= (18.0 / spd);
    return vec4(vel, 0.0, 1.0);
}

// 4. Velocity divergence with reflective boundary conditions
vec4 pass_div_pass(vec2 uv) {
    vec2 t = uBuf_velocity_Texel;
    vec2 C = texture(uBuf_velocity, uv).xy;
    float L = texture(uBuf_velocity, uv - vec2(t.x, 0.0)).x;
    float R = texture(uBuf_velocity, uv + vec2(t.x, 0.0)).x;
    float T = texture(uBuf_velocity, uv + vec2(0.0, t.y)).y;
    float B = texture(uBuf_velocity, uv - vec2(0.0, t.y)).y;

    if (uv.x - t.x < 0.0) L = -C.x;
    if (uv.x + t.x > 1.0) R = -C.x;
    if (uv.y + t.y > 1.0) T = -C.y;
    if (uv.y - t.y < 0.0) B = -C.y;

    float div = 0.5 * (R - L + T - B);
    return vec4(div, 0.0, 0.0, 1.0);
}

// 5. Warm-start pressure relaxation
vec4 pass_pressure_warm(vec2 uv) {
    return vec4(texture(uBuf_pressure, uv).x * 0.82, 0.0, 0.0, 1.0);
}

// 6. Jacobi pressure Poisson solver (runs 18x ping-pong iterations per frame!)
vec4 pass_jacobi(vec2 uv) {
    vec2 t = uBuf_pressure_Texel;
    float L = texture(uBuf_pressure, uv - vec2(t.x, 0.0)).x;
    float R = texture(uBuf_pressure, uv + vec2(t.x, 0.0)).x;
    float T = texture(uBuf_pressure, uv + vec2(0.0, t.y)).x;
    float B = texture(uBuf_pressure, uv - vec2(0.0, t.y)).x;
    float div = texture(uBuf_divergence, uv).x;
    float p = (L + R + B + T - div) * 0.25;
    return vec4(p, 0.0, 0.0, 1.0);
}

// 7. Subtract pressure gradient to make velocity incompressible (divergence-free)
vec4 pass_grad_sub(vec2 uv) {
    vec2 t = uBuf_pressure_Texel;
    float L = texture(uBuf_pressure, uv - vec2(t.x, 0.0)).x;
    float R = texture(uBuf_pressure, uv + vec2(t.x, 0.0)).x;
    float T = texture(uBuf_pressure, uv + vec2(0.0, t.y)).x;
    float B = texture(uBuf_pressure, uv - vec2(0.0, t.y)).x;
    vec2 vel = texture(uBuf_velocity, uv).xy;
    vel -= 0.5 * vec2(R - L, T - B);
    return vec4(vel, 0.0, 1.0);
}

// 8. Semi-Lagrangian velocity self-advection
vec4 pass_advect_vel(vec2 uv) {
    vec2 vel = texture(uBuf_velocity, uv).xy;
    float aspect = uResolution.x / max(1.0, uResolution.y);
    vec2 coord = clamp(uv - simDt() * vel * vec2(1.0 / aspect, 1.0) * 0.45, vec2(0.001), vec2(0.999));
    vec2 nextVel = texture(uBuf_velocity, coord).xy * uVelDissipation;
    return vec4(nextVel, 0.0, 1.0);
}

// 9. Inject vibrant HDR liquid pigments from cursor/touch & ambient jets
vec4 pass_splat_dye(vec2 uv) {
    vec3 dye = texture(uBuf_dye, uv).rgb;
    float aspect = uResolution.x / max(1.0, uResolution.y);

    vec2 curUV  = uMouse.xy / max(vec2(1.0), uResolution);
    vec2 prevUV = uMousePrev.xy / max(vec2(1.0), uResolution);
    vec2 delta  = curUV - prevUV;
    float moveLen = length(delta);

    bool pressed = (uMousePrev.z > 0.5);
    bool activePointer = (pressed || (uHoverStir && moveLen > 0.0005)) && moveLen < 0.35;
    if (activePointer) {
        float radius = uBrushSize * (pressed ? 1.15 : 0.80);
        float d = aspectSegDist(uv, prevUV, curUV, aspect);
        float splat = exp(-(d * d) / max(0.00004, radius * radius));
        vec3 brushCol = mix(uColorA, uColorB, 0.5 + 0.5 * sin(uTime * 1.4 + curUV.x * 4.0));
        brushCol = mix(brushCol, vec3(0.95, 0.98, 1.0), pressed ? 0.25 : 0.05);
        dye += brushCol * splat * (pressed ? 0.72 : 0.35);
    }

    if (uAutoSwirl) {
        for (int i = 0; i < 3; ++i) {
            vec2 jp, jd;
            vec3 jc;
            getAmbientJet(i, jp, jd, jc);
            float d = aspectPtDist(uv, jp, aspect);
            float r = uBrushSize * 1.1;
            float s = exp(-(d * d) / max(0.00005, r * r));
            dye += jc * s * (0.28 + 0.22 * uVolume + 0.30 * uBeat);
        }
    }

    dye = min(dye, vec3(4.0));
    return vec4(dye, 1.0);
}

// 10. High-resolution Semi-Lagrangian dye advection
vec4 pass_advect_dye(vec2 uv) {
    vec2 vel = texture(uBuf_velocity, uv).xy;
    float aspect = uResolution.x / max(1.0, uResolution.y);
    vec2 coord = clamp(uv - simDt() * vel * vec2(1.0 / aspect, 1.0) * 0.45, vec2(0.001), vec2(0.999));
    vec3 nextDye = texture(uBuf_dye, coord).rgb * uDyeDissipation;
    return vec4(max(nextDye, vec3(0.0)), 1.0);
}

// 11. Final shaded liquid surface display (Mode 0: 3D Glossy Liquid, Mode 1: Silk Ink, Mode 2: Velocity/Curl)
vec4 pass_display(vec2 uv) {
    vec2 td = uBuf_dye_Texel;
    vec3 c  = texture(uBuf_dye, uv).rgb;
    vec3 col;

    int viewMode = int(floor(uViewMode + 0.5));
    if (viewMode == 2) {
        // Physics view: divergence-free velocity field + vorticity glow
        vec2 vel = texture(uBuf_velocity, uv).xy;
        float curl = texture(uBuf_curl, uv).x;
        float spd = length(vel);
        float ang = atan(vel.y, vel.x) / TAU + 0.5;
        vec3 vcol = hsv2rgb(vec3(ang, 0.85, clamp(spd * 0.45, 0.0, 1.0)));
        vec3 curlCol = curl >= 0.0 ? vec3(0.25, 0.78, 1.0) : vec3(1.0, 0.32, 0.55);
        col = vcol * 0.85 + curlCol * clamp(abs(curl) * 1.6, 0.0, 1.2) + c * 0.12;
    } else if (viewMode == 1) {
        // Silky HDR volumetric neon ink
        vec3 bg = uParams.z > 0.5 ? vec3(0.0) : vec3(0.015, 0.018, 0.028);
        col = bg + c * 1.15;
    } else {
        // Mode 0: 3D Glossy Liquid Surface (height-gradient normal map + Blinn-Phong specular + rim!)
        vec3 cL = texture(uBuf_dye, uv - vec2(td.x, 0.0)).rgb;
        vec3 cR = texture(uBuf_dye, uv + vec2(td.x, 0.0)).rgb;
        vec3 cB = texture(uBuf_dye, uv - vec2(0.0, td.y)).rgb;
        vec3 cT = texture(uBuf_dye, uv + vec2(0.0, td.y)).rgb;

        float hL = dot(cL, vec3(0.333));
        float hR = dot(cR, vec3(0.333));
        float hB = dot(cB, vec3(0.333));
        float hT = dot(cT, vec3(0.333));
        float hC = dot(c,  vec3(0.333));

        vec3 N = normalize(vec3((hL - hR) * 3.8, (hB - hT) * 3.8, 0.28));
        vec3 V = vec3(0.0, 0.0, 1.0);
        vec3 L1 = normalize(vec3(0.55, 0.65, 0.90));
        vec3 L2 = normalize(vec3(-0.65, -0.40, 0.70));

        float diff = 0.65 + 0.35 * max(dot(N, L1), 0.0);
        float spec1 = pow(max(dot(N, normalize(L1 + V)), 0.0), 42.0);
        float spec2 = pow(max(dot(N, normalize(L2 + V)), 0.0), 22.0);
        float fresnel = pow(1.0 - max(dot(N, V), 0.0), 3.0);

        float liquidMask = smoothstep(0.02, 0.22, hC);
        vec3 bg = uParams.z > 0.5 ? vec3(0.0) : vec3(0.016, 0.019, 0.028);
        vec3 surface = c * diff;
        surface += vec3(1.0, 0.98, 0.96) * spec1 * 0.95 * uGloss * liquidMask;
        surface += mix(uColorA, uColorB, 0.5) * (spec2 * 0.45 + fresnel * 0.65) * uGloss * liquidMask;
        col = bg + surface;
    }

    // ACES Filmic Tonemapping so high-energy fluid bursts stay rich & saturated
    col = (col * (2.51 * col + 0.03)) / (col * (2.43 * col + 0.59) + 0.14);
    col *= uParams.x;

    float alpha = uParams.z > 0.5 ? clamp(max(max(col.r, col.g), col.b) * 1.35, 0.0, 1.0) : 1.0;
    return vec4(col, alpha);
}
