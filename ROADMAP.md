# Voams Scenes — Roadmap

`voams-scenes` is the modular content repository for **Voams Engine**, containing **11 GLSL shader scenes**, **12 native C++ scenes**, `meta/*.json` settings schemas for **Voams Launcher**, and the static GitHub Pages gallery (`index.html` + `registry.json`).

---

## Completed Scenes *(23 Tracked)*

### GLSL Shader Scenes (`shaders/`)
- [x] `lock_eclipse` — Live GPU clock, orbital rings & audio-reactive eclipse corona
- [x] `audio_nebula` — 256-band radial FFT spectrum, waveform ribbon & beat shockwaves
- [x] `obs_neon_frame` — Alpha-transparent OBS stream border with beat pulses
- [x] `raymarch_crystal` — Real-time 3D SDF fractal crystal with orbit & zoom
- [x] `plasma_waves` — Domain-warped FBM liquid aurora waves
- [x] `blackhole` — Gravitational lensing black hole with accretion disk
- [x] `lissajous_scope` — Dual-trace CRT phosphor oscilloscope & 3:2 Lissajous figure
- [x] `fractal_explorer` — Fast GPU Mandelbrot / Julia / Burning Ship deep zoom
- [x] `synthwave_terrain` — Neon wireframe outrun valley reacting to bass
- [x] `fluid_sim` — 11-pass GPU Navier-Stokes liquid simulator (`RGBA16F`/`RG16F`/`R16F`)
- [x] `fractal_3d` — 3D Mandelbulb object viewer with AO & studio lighting

### Native C++ Scenes (`native/`)
- [x] `attractor` — Real-time RK2 3D Lorenz strange attractor
- [x] `cyber_hud` — Telemetry gauges, sparklines, audio radar & UDP feed
- [x] `fractal_drone` — First-person 3D fractal fly-through (Apollonian / Mandelbox)
- [x] `fractal_gpu` — OpenGL 4.3 SSBO perturbation Mandelbrot deep zoom (`~1e12x`)
- [x] `gpu_particles` — OpenGL 4.3 compute shader 3D particle simulator (200k–500k SSBO)
- [x] `input_overlay` — Customizable Linux `evdev` keyboard/mouse/gamepad overlay
- [x] `pbr_studio` — Native 3D Cook-Torrance GGX PBR renderer & `.obj` model viewer
- [x] `stream_alerts` — Animated stream alerts & chat ticker via UDP `:9876`
- [x] `synth_pad` — Playable 16-voice polyphonic SDL3 synth with zero-latency FFT loopback
- [x] `timer_hud` — Speedrun splits, Pomodoro ring & countdown timer
- [x] `video_player` — Local `.mp4`/`.mkv`/`.webm`/`.gif` player with live Color/B&W/ASCII/Edge FX & luma-key
- [x] `voxel_world` — Walkable chunk-meshed 3D voxel sandbox (`voams_world.h` demo)

---

## Zero-Dependency Media & External Process Goals
*Goal: Minimize or eliminate external subprocess calls so scenes stay self-contained and portable.*

- [x] **Subprocess audit completed** — Verified `video_player` is the only scene spawning external processes (`ffmpeg` for raw `rgb24` video frames and `ffplay` for optional audio playback). All other scenes are pure C++/GLSL.
- [ ] **Optional in-process `video_player` backend:** Evaluate replacing the `ffmpeg`/`ffplay` fork/pipe with an optional `libavcodec`/`libavformat` plugin (or a tiny built-in animated GIF / raw frame decoder) feeding audio directly into `VoamsAudioOutAPI` instead of `ffplay`.
- [ ] **Cross-platform `input_overlay` adapter:** Keep Linux `evdev` as the default backend on Wayland, and document/add optional fallback adapters for non-Linux targets when `voams-engine` expands cross-platform support.

---

## Performance & Optimization Goals
- [ ] **Shader LOD / quality presets:** Expose consistent quality sliders (`meta/*.json`) on heavy raymarched shaders (`blackhole`, `raymarch_crystal`, `fractal_3d`, `fluid_sim`) for integrated GPUs & battery mode.
- [ ] **Benchmarking script:** Add an optional offscreen frame-time benchmark helper for comparing GLSL and C++ scenes.
- [ ] **`voxel_world` greedy meshing:** Upgrade naive face culling to greedy meshing to cut vertex counts for larger chunks.
- [ ] **Gallery thumbnails:** Capture missing `1280x720` screenshots for `obs_neon_frame`, `plasma_waves`, and `stream_alerts`, and normalize screenshot filenames to `<id>.png` over time (removing legacy `NN_` prefixes).

---

## Shader-as-Texture & Multi-Pass Ideas
- [ ] **Shader Surface / Render-to-Texture demos:** Showcase using live GLSL shaders (`fluid_sim`, `plasma_waves`, `synthwave_terrain`) as animated albedo/emissive textures mapped onto 3D meshes in `pbr_studio` and `voams-editor` worlds.
- [ ] **Reusable post-processing pass examples:** HDR bloom, CRT scanlines, and chromatic aberration examples built on `voams-engine`'s `@buffer`/`@pass` graph.
- [ ] **Interactive audio-reactive 3D scenes:** Combine `synth_pad` audio loopback with `gpu_particles` / `pbr_studio` materials for live music visuals.
