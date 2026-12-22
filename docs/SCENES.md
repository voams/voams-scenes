# Built-In Scenes Catalog (19 Scenes)

Phos lazily discovers all GLSL shader scenes in `scenes/shaders/` and compiled C++ scenes in `build/scenes/` (`scenes/native/*.cpp`). Only the active scene (and any stacked overlay layers) is loaded into GPU/memory.

Run `phos --list` to list all scenes on your machine, or press **`Tab`** / **`K`** inside `phos` to browse and search them.

## Complete Scene Table

| # | ID | Type | Title | Capabilities |
|---|---|---|---|---|
| 1 | `01_lock_eclipse` | GLSL | **Eclipse Lock Screen** | Live GPU `HH:MM:SS` clock, orbital rings, audio corona |
| 2 | `02_audio_nebula` | GLSL | **Audio Nebula Visualizer** | 256-band radial FFT, waveform ribbon, beat shockwaves, zoom |
| 3 | `03_obs_neon_frame` | GLSL | **OBS Neon Frame Overlay** | Transparent stream border, corner brackets, top edge EQ |
| 4 | `04_raymarch_crystal` | GLSL | **3D Raymarched Crystal** | Real-time 3D SDF fractal, click-drag orbit, `G` auto-spin, zoom |
| 5 | `05_plasma_waves` | GLSL | **Liquid Aurora Plasma** | Silky domain-warped FBM aurora waves, smooth color drift, zoom |
| 6 | `06_blackhole` | GLSL | **Singularity Black Hole** | Centered gravitational lensing, accretion disk, click-drag orbit, zoom |
| 7 | `07_lissajous_scope` | GLSL | **CRT Phosphor Oscilloscope** | Vector Lissajous curves with `uPrevFrame` phosphor trails, zoom |
| 8 | `08_fractal_explorer` | GLSL | **Fractal Explorer** | Deep zoom up to 50,000x, click-drag pan, `G` auto-dive, `M` mode (Mandelbrot / Julia / Burning Ship) |
| 9 | `09_synthwave_terrain` | GLSL | **Synthwave Outrun Terrain** | 3D neon wireframe mountain valley reacting to bass, click-drag look, zoom |
| 10 | `10_fluid_sim` | GLSL (Multi-Pass) | **GPU Navier-Stokes Liquid Simulator** | Real 11-pass GPU fluid physics (`RGBA16F`/`RG16F`/`R16F`), 18x Jacobi pressure solver, vorticity, click/touch-drag stirring, 3D glossy liquid shading, `M` physics/silk view, `C` clear |
| 11 | `attractor` | C++ | **3D Lorenz Strange Attractor** | Real-time RK2 chaotic butterfly with additive trails, click-drag orbit, zoom |
| 12 | `cyber_hud` | C++ | **Cyber Telemetry HUD** | Live clock, CPU/RAM radial gauges & sparklines, audio radar, UDP data feed |
| 13 | `input_overlay` | C++ | **Input Overlay** | Global `evdev` keyboard/mouse/gamepad overlay (`configs/input_overlay.conf`), audio idle |
| 14 | `stream_alerts` | C++ | **Stream Alerts & Chat Ticker** | Animated banners (`FOLLOW`/`SUB`/`DONO`/`RAID`), shockwaves, confetti & live chat via UDP/HTTP |
| 15 | `timer_hud` | C++ | **Timer HUD** | Speedrun splits, Pomodoro focus/break ring & custom Countdown (`M` mode, `Enter` split, `Bksp` reset) |
| 16 | `video_player` | C++ | **Video Player & FX** | Play any local `.mp4`/`.mkv`/`.webm`/`.gif` with live Color, 1-Bit B&W, ASCII Art, Edge Outline (`M` style) & OBS Luma-Key transparency |
| 17 | `gpu_particles` | C++ (GL 4.3 Compute) | **GPU Compute Particles (200k–500k SSBO)** | 200k–500k GPU Compute Shader 3D particle simulator (Curl Liquid Swarm, Spiral Galaxy, Aizawa Attractor, Harmonic Sphere) — drag orbit, scroll zoom, `M` mode, `Space` freeze in 3D |
| 18 | `pbr_studio` | C++ (Native 3D PBR) | **3D PBR Studio & .OBJ Viewer** | Hardware 3D Cook-Torrance GGX PBR renderer with Z-buffer, dynamic orbiting lights, studio IBL skybox & Wavefront `.obj` loader (`M` mesh, `Enter` wireframe, drag orbit, scroll zoom) |
| 19 | `synth_pad` | C++ (SDL3 Audio Synth) | **Neon Synth Pad (Polyphonic Audio)** | Playable 16-voice polyphonic keyboard (`A`–`L` / `W E T Y U O`) + clickable on-screen piano pads, direct `on_key`/`on_mouse` input, zero-latency audio-to-FFT loopback, built-in Arpeggiator (`Enter`), and optional `.wav` backing loop |

---

## Visual Showcase

### Eclipse Lock Screen (`01_lock_eclipse`)
![Eclipse Lock Screen](screenshots/01_lock_eclipse.png)

### Singularity Black Hole + Minimal HUD (`06_blackhole`)
![Black Hole with Minimal HUD](screenshots/minimal_hud.png)

### Audio Nebula Visualizer (`02_audio_nebula`)
![Audio Nebula Visualizer](screenshots/02_audio_nebula.png)

### 3D Raymarched Crystal (`04_raymarch_crystal`)
![3D Raymarched Crystal](screenshots/04_raymarch_crystal.png)

### Infinite Deep-Zoom Fractal Explorer (`08_fractal_explorer`)
![Fractal Explorer](screenshots/08_fractal_explorer.png)

### 3D Synthwave Outrun Terrain (`09_synthwave_terrain`)
![Synthwave Outrun Terrain](screenshots/09_synthwave_terrain.png)

### GPU Navier-Stokes Liquid Simulator (`10_fluid_sim`)
![GPU Navier-Stokes Liquid Simulator](screenshots/10_fluid_sim.png)

### 3D Lorenz Strange Attractor (`attractor`)
![Lorenz Strange Attractor](screenshots/10_attractor.png)

### Cyber Telemetry HUD (`cyber_hud`)
![Cyber Telemetry HUD](screenshots/11_cyber_hud.png)

### Customizable Input Overlay (`input_overlay`)
![Input Overlay](screenshots/12_input_overlay.png)

### Speedrun / Pomodoro / Countdown Timer (`timer_hud`)
![Timer HUD](screenshots/14_timer_hud.png)

### Video Player & Live FX (`video_player`)
![Video Player](screenshots/15_video_player.png)

### GPU Compute Particles (`gpu_particles`)
![GPU Compute Particles](screenshots/16_gpu_particles.png)

### 3D PBR Studio & .OBJ Viewer (`pbr_studio`)
![3D PBR Studio](screenshots/17_pbr_studio.png)

### Neon Synth Pad (`synth_pad`)
![Neon Synth Pad](screenshots/18_synth_pad.png)
