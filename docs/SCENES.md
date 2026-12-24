# Built-In Scenes Catalog (23 Scenes)

Voams lazily discovers all GLSL shader scenes in `shaders/` (11 shaders) and compiled native C++ scenes in `build/` (`native/*.cpp`, 12 tracked scenes). Only the active scene (and any stacked overlay layers) is loaded into GPU/memory.

Run `voams --list` to list all scenes on your machine, or press **`Tab`** / **`K`** inside `voams` to browse and search them.

## Complete Scene Table

| # | ID | Type | Title | Capabilities |
|---|---|---|---|---|
| 1 | `lock_eclipse` | GLSL | **Eclipse Lock Screen** | Live GPU `HH:MM:SS` clock, orbital rings, audio corona |
| 2 | `audio_nebula` | GLSL | **Audio Nebula Visualizer** | 256-band radial FFT, waveform ribbon, beat shockwaves, zoom |
| 3 | `obs_neon_frame` | GLSL | **OBS Neon Frame Overlay** | Transparent stream border, corner brackets, top edge EQ |
| 4 | `raymarch_crystal` | GLSL | **3D Raymarched Crystal** | Real-time 3D SDF fractal, click-drag orbit, `G` auto-spin, zoom |
| 5 | `plasma_waves` | GLSL | **Liquid Aurora Plasma** | Silky domain-warped FBM aurora waves, smooth color drift, zoom |
| 6 | `blackhole` | GLSL | **Singularity Black Hole** | Centered gravitational lensing, accretion disk, click-drag orbit, `G` auto-spin, zoom |
| 7 | `lissajous_scope` | GLSL | **CRT Phosphor Oscilloscope** | Dual-trace oscilloscope & 3:2 Lissajous figure with `uPrevFrame` phosphor trails, zoom |
| 8 | `fractal_explorer` | GLSL | **Fractal Explorer (Fast GPU)** | Fast Mandelbrot / Julia / Burning Ship, 1:1 drag pan, `G` auto-dive, `0` reset, `M` mode |
| 9 | `synthwave_terrain` | GLSL | **Synthwave Outrun Terrain** | Fixed-camera neon wireframe mountain valley & retro sunset reacting to bass |
| 10 | `fluid_sim` | GLSL (Multi-Pass) | **GPU Navier-Stokes Liquid Simulator** | Real 11-pass GPU fluid physics (`RGBA16F`/`RG16F`/`R16F`), 18x Jacobi pressure solver, vorticity, click/touch-drag stirring, `M` lighting/physics view, `C` clear |
| 11 | `fractal_3d` | GLSL | **Fractal 3D (Mandelbulb)** | Sculpted 3D Mandelbulb object viewer with AO, studio lighting, click-drag orbit, zoom, `G` auto-spin |
| 12 | `attractor` | C++ | **3D Lorenz Strange Attractor** | Real-time RK2 chaotic butterfly with additive trails, click-drag orbit, zoom |
| 13 | `cyber_hud` | C++ | **Cyber Telemetry HUD** | Live clock, CPU/RAM radial gauges & sparklines, audio radar, UDP data feed |
| 14 | `fractal_drone` | C++ (GLSL) | **Fractal Drone (Apollonian / Mandelbox)** | First-person 3D fractal fly-through — drag to look, `W`/`S` thrust, scroll speed, `G` cruise, `M` switch world |
| 15 | `fractal_gpu` | C++ (GL 4.3 SSBO) | **Fractal GPU (Perturbation SSBO)** | GPU-accelerated perturbation Mandelbrot deep zoom (`~1e12x`) with 1:1 drag & cursor zoom |
| 16 | `gpu_particles` | C++ (GL 4.3 Compute) | **GPU Compute Particles (200k–500k SSBO)** | OpenGL 4.3 compute shader 3D particle simulator (Curl Swarm, Spiral Galaxy, Aizawa Attractor, Harmonic Sphere) — drag orbit, scroll zoom, `M` mode, `Space` freeze |
| 17 | `input_overlay` | C++ | **Input Overlay** | Global `evdev` keyboard/mouse/gamepad overlay (`configs/input_overlay.conf`), audio idle |
| 18 | `pbr_studio` | C++ (Native 3D PBR) | **3D PBR Studio & .OBJ Viewer** | Hardware 3D Cook-Torrance GGX PBR renderer with Z-buffer, orbiting lights, studio IBL skybox & Wavefront `.obj` loader (`M` mesh, `Enter` wireframe, drag orbit, scroll zoom) |
| 19 | `stream_alerts` | C++ | **Stream Alerts & Chat Ticker** | Animated banners (`FOLLOW`/`SUB`/`DONO`/`RAID`), shockwaves, confetti & live chat via UDP `:9876` |
| 20 | `synth_pad` | C++ (SDL3 Audio Synth) | **Neon Synth Pad (Polyphonic Audio)** | Playable 16-voice polyphonic keyboard (`A`–`L` / `W E T Y U O`) + clickable piano pads, zero-latency audio-to-FFT loopback, Arpeggiator (`Enter`), optional `.wav` loop |
| 21 | `timer_hud` | C++ | **Timer HUD** | Speedrun splits, Pomodoro focus/break ring & custom Countdown (`M` mode, `Enter` split, `Bksp` reset) |
| 22 | `video_player` | C++ | **Video Player & FX** | Local `.mp4`/`.mkv`/`.webm`/`.gif` playback with Color, 1-Bit B&W, ASCII Art, Edge Outline (`M` style) & OBS Luma-Key transparency (uses optional `ffmpeg`/`ffplay`) |
| 23 | `voxel_world` | C++ (`voams_world.h`) | **Voxel World (3D Sandbox)** | Walkable chunk-meshed 3D voxel world with gravity, AABB collision, jumping & block place/break |

## External Dependencies Audit

Most scenes are **zero extra runtime dependencies** beyond `voams-engine` itself (OpenGL, SDL3, C++20 stdlib). The only scenes with external tools, OS devices, or higher GL requirements are:

| Scene | Dependency | Required? | Notes & Future Removal Path |
|---|---|---|---|
| `video_player` | `ffmpeg` (video decode pipe) & `ffplay` (optional audio playback) | Optional (only when playing a file) | Currently forks `ffmpeg` to pipe raw `rgb24` frames (`640x360@30`) and `ffplay` for audio. To remove both in the future, integrate an optional in-process decoder (`libavcodec`/`libavformat`, or a tiny single-format/GIF decoder) and route decoded PCM into `voams-engine`'s `VoamsAudioOutAPI`. |
| `input_overlay` | Linux `evdev` (`/dev/input/event*`), `configs/input_overlay.conf` | Optional (Wayland global capture) | Requires membership in the `input` group on Linux. Falls back to focused SDL / UDP input when unreadable. Checks `configs/input_overlay.conf`, `<exe_dir>/configs/input_overlay.conf`, `../voams-engine/configs/input_overlay.conf`, and `~/.config/voams/input_overlay.conf`. |
| `gpu_particles`, `fractal_gpu` | OpenGL 4.3 Core (Compute Shaders / SSBO) | Required for GPU path | Automatic fallback/context handled by `voams-engine`. |
| `cyber_hud`, `stream_alerts` | Linux `/proc` telemetry, UDP socket (engine-hosted) | Built-in / OS | Uses engine-provided telemetry/UDP feeds; no external subprocesses. |
| `pbr_studio`, `synth_pad` | User-supplied `.obj` / `.wav` files | Optional | Built-in procedural meshes and 16-voice synth work with zero external files. |

---

## Visual Showcase

### Eclipse Lock Screen (`lock_eclipse`)
![Eclipse Lock Screen](../screenshots/01_lock_eclipse.png)

### Audio Nebula Visualizer (`audio_nebula`)
![Audio Nebula Visualizer](../screenshots/02_audio_nebula.png)

### 3D Raymarched Crystal (`raymarch_crystal`)
![3D Raymarched Crystal](../screenshots/04_raymarch_crystal.png)

### Singularity Black Hole (`blackhole`)
![Singularity Black Hole](../screenshots/06_blackhole.png)

### Singularity Black Hole + Minimal HUD (`blackhole`)
![Black Hole with Minimal HUD](../screenshots/minimal_hud.png)

### CRT Phosphor Oscilloscope (`lissajous_scope`)
![CRT Phosphor Oscilloscope](../screenshots/07_lissajous_scope.png)

### Fractal Explorer (`fractal_explorer`)
![Fractal Explorer](../screenshots/08_fractal_explorer.png)

### 3D Synthwave Outrun Terrain (`synthwave_terrain`)
![Synthwave Outrun Terrain](../screenshots/09_synthwave_terrain.png)

### GPU Navier-Stokes Liquid Simulator (`fluid_sim`)
![GPU Navier-Stokes Liquid Simulator](../screenshots/10_fluid_sim.png)

### Fractal 3D Mandelbulb (`fractal_3d`)
![Fractal 3D Mandelbulb](../screenshots/11_fractal_3d.png)

### 3D Lorenz Strange Attractor (`attractor`)
![Lorenz Strange Attractor](../screenshots/10_attractor.png)

### Cyber Telemetry HUD (`cyber_hud`)
![Cyber Telemetry HUD](../screenshots/11_cyber_hud.png)

### Customizable Input Overlay (`input_overlay`)
![Input Overlay](../screenshots/12_input_overlay.png)

### Timer HUD (`timer_hud`)
![Timer HUD](../screenshots/14_timer_hud.png)

### Video Player & Live FX (`video_player`)
![Video Player](../screenshots/15_video_player.png)

### GPU Compute Particles (`gpu_particles`)
![GPU Compute Particles](../screenshots/16_gpu_particles.png)

### 3D PBR Studio & .OBJ Viewer (`pbr_studio`)
![3D PBR Studio](../screenshots/17_pbr_studio.png)

### Neon Synth Pad (`synth_pad`)
![Neon Synth Pad](../screenshots/18_synth_pad.png)

### Fractal GPU Perturbation (`fractal_gpu`)
![Fractal GPU](../screenshots/19_fractal_gpu.png)

### Fractal Drone Fly-Through (`fractal_drone`)
![Fractal Drone](../screenshots/20_fractal_drone.png)

### Voxel World 3D Sandbox (`voxel_world`)
![Voxel World](../screenshots/21_voxel_world.png)
