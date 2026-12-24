#!/usr/bin/env python3
"""Scan shaders/*.glsl and native/*.cpp and generate registry.json for Voams Launcher & GitHub Pages."""

import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SHADERS_DIR = ROOT / "shaders"
NATIVE_DIR = ROOT / "native"
SCREENSHOTS_DIR = ROOT / "screenshots"

SCREENSHOT_MAP = {
    "lock_eclipse": "screenshots/01_lock_eclipse.png",
    "audio_nebula": "screenshots/02_audio_nebula.png",
    "raymarch_crystal": "screenshots/04_raymarch_crystal.png",
    "blackhole": "screenshots/06_blackhole.png",
    "lissajous_scope": "screenshots/07_lissajous_scope.png",
    "fractal_explorer": "screenshots/08_fractal_explorer.png",
    "synthwave_terrain": "screenshots/09_synthwave_terrain.png",
    "fluid_sim": "screenshots/10_fluid_sim.png",
    "fractal_3d": "screenshots/11_fractal_3d.png",
    "attractor": "screenshots/10_attractor.png",
    "cyber_hud": "screenshots/11_cyber_hud.png",
    "fractal_drone": "screenshots/20_fractal_drone.png",
    "fractal_gpu": "screenshots/19_fractal_gpu.png",
    "gpu_particles": "screenshots/16_gpu_particles.png",
    "input_overlay": "screenshots/12_input_overlay.png",
    "pbr_studio": "screenshots/17_pbr_studio.png",
    "synth_pad": "screenshots/18_synth_pad.png",
    "timer_hud": "screenshots/14_timer_hud.png",
    "video_player": "screenshots/15_video_player.png",
    "voxel_world": "screenshots/21_voxel_world.png",
}


def find_screenshot(scene_id: str) -> str:
    if scene_id in SCREENSHOT_MAP and (ROOT / SCREENSHOT_MAP[scene_id]).exists():
        return SCREENSHOT_MAP[scene_id]
    cand = SCREENSHOTS_DIR / f"{scene_id}.png"
    return f"screenshots/{scene_id}.png" if cand.exists() else ""


def main() -> None:
    scenes = []

    for p in sorted(SHADERS_DIR.glob("*.glsl")):
        meta = {
            "id": p.stem,
            "kind": "glsl",
            "title": p.stem.replace("_", " ").title(),
            "description": "GLSL shader scene",
            "file": f"shaders/{p.name}",
            "screenshot": find_screenshot(p.stem),
            "tags": ["glsl", "shader"],
            "safe_auto_install": True,
        }
        for line in p.read_text(encoding="utf-8", errors="ignore").splitlines()[:24]:
            t = line.strip()
            if not t.startswith("//"):
                continue
            rest = t[2:].strip()
            if rest.startswith("@title"):
                meta["title"] = rest[6:].strip()
            elif rest.startswith("@desc"):
                meta["description"] = rest[5:].strip()
            elif rest.startswith("@transparent") and "true" in rest:
                meta["tags"].append("transparent")
            elif rest.startswith("@orbit") and "true" in rest:
                meta["tags"].append("3d")
            elif rest.startswith("@deep_zoom") and "true" in rest:
                meta["tags"].append("fractal")
            elif rest.startswith("@audio") and "true" in rest:
                meta["tags"].append("audio")
            elif rest.startswith("@pass") and "simulation" not in meta["tags"]:
                meta["tags"].append("simulation")
        scenes.append(meta)

    for p in sorted(NATIVE_DIR.glob("*.cpp")):
        txt = p.read_text(encoding="utf-8", errors="ignore")
        title = p.stem.replace("_", " ").title()
        desc = "Native C++ scene (requires local compile)"
        m = re.search(r"VOAMS_SCENE_API_VERSION,\s*\n\s*\"([^\"]+)\",\s*\n\s*\"([^\"]+)\"", txt)
        if m:
            title, desc = m.group(1), m.group(2)
        scenes.append({
            "id": p.stem,
            "kind": "cpp",
            "title": title,
            "description": desc,
            "file": f"native/{p.name}",
            "screenshot": find_screenshot(p.stem),
            "tags": ["c++", "native"],
            "safe_auto_install": False,
        })

    registry = {
        "schema_version": 1,
        "name": "Voams Official Scenes",
        "count": len(scenes),
        "scenes": scenes,
    }
    out = ROOT / "registry.json"
    out.write_text(json.dumps(registry, indent=2) + "\n", encoding="utf-8")
    print(f"Wrote {out} ({len(scenes)} scenes)")


if __name__ == "__main__":
    main()
