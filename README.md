# Voams Scenes

Public collection of **11 GLSL shader scenes** (`shaders/`) and **12 native C++ scenes** (`native/`) for **Voams Engine**, plus a static GitHub Pages gallery (`index.html`) and machine-readable `registry.json` consumed by **Voams Launcher**.

## Build & Verify
```bash
make            # Compiles native/*.cpp -> build/*.so (uses ../voams-engine/include or /usr/local/include)
make registry   # Regenerates registry.json from shader & C++ metadata
make verify     # Builds all scenes and verifies exported symbols, registry.json, meta/*.json, and build_registry.py
```

## Optional External Dependencies
Most scenes require **no external runtime dependencies** beyond `voams-engine`.
- **`video_player`**: optionally spawns `ffmpeg` (video decode) and `ffplay` (audio playback) when a local video file is selected.
- **`input_overlay`**: reads Linux `/dev/input/event*` (`evdev`, requires `input` group) for global capture on Wayland.
- **`gpu_particles` & `fractal_gpu`**: require OpenGL 4.3 Core (Compute Shaders / SSBO).

See the full breakdown in [docs/SCENES.md](docs/SCENES.md#external-dependencies-audit).

## Contributing a Scene
1. Add a `.glsl` shader in `shaders/` (with `// @title` & `// @desc` comments) or a `.cpp` scene in `native/` (including `"voams_scene.h"`).
2. Optionally add a `1280x720` preview in `screenshots/<id>.png`.
3. Run `make registry && make verify` and open a Pull Request!

## Documentation
- [Full Scene Catalog, Screenshots & Dependencies](docs/SCENES.md)
- [Input Overlay Configuration Guide](docs/INPUT_OVERLAY.md)
- [Roadmap](ROADMAP.md)

---

*Transparency note: Initial scenes and tooling were designed and tested locally in collaboration with an AI coding assistant.*
