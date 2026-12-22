# Phos Scenes

Public collection of **GLSL shader scenes** (`shaders/`) and **native C++ scenes** (`native/`) for **Phos Engine**, plus a static GitHub Pages gallery (`index.html`) and machine-readable `registry.json` consumed by **Phos Launcher**.

## Build Native C++ Scenes
```bash
make            # Compiles native/*.cpp -> build/*.so (uses ../phos-engine/include or /usr/local/include)
make registry   # Regenerates registry.json from shader & C++ metadata
```

## Contributing a Scene
1. Add a `.glsl` shader in `shaders/` (with `// @title` & `// @desc` comments) or a `.cpp` scene in `native/` (including `"phos_scene.h"`).
2. Optionally add a `1280x720` preview in `screenshots/<id>.png`.
3. Run `make registry` and open a Pull Request!

## Documentation
- [Full Scene Catalog & Screenshots](docs/SCENES.md)
- [Input Overlay Configuration Guide](docs/INPUT_OVERLAY.md)

---

*Transparency note: Initial scenes and tooling were designed and tested locally in collaboration with an AI coding assistant.*
