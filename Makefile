CXX       := g++
VOAMS_INC  := $(shell if [ -f ../voams-engine/include/voams_scene.h ]; then echo ../voams-engine/include; else echo /usr/local/include; fi)
SRCS      := $(wildcard native/*.cpp)
SOS       := $(patsubst native/%.cpp,build/%.so,$(SRCS))

.PHONY: all registry verify clean

all: $(SOS)

build/%.so: native/%.cpp | build
	$(CXX) -std=c++20 -O2 -shared -fPIC -Wall -Wextra -Wno-unused-parameter -I$(VOAMS_INC) $< -o $@ -lm -lpthread

build:
	mkdir -p build

registry:
	python3 scripts/build_registry.py

verify: all
	@set -e; for so in $(SOS); do \
		nm -D --defined-only "$$so" | grep -q ' voams_get_scene$$' || { echo "MISSING voams_get_scene in $$so"; exit 1; }; \
	done
	@python3 -c 'import ast, json; from pathlib import Path; \
		ast.parse(Path("scripts/build_registry.py").read_text(encoding="utf-8")); \
		reg = json.loads(Path("registry.json").read_text(encoding="utf-8")); \
		scenes = reg["scenes"]; \
		assert reg["count"] == len(scenes), "registry count mismatch"; \
		[None for s in scenes if (not Path(s["file"]).exists() and (_ for _ in ()).throw(SystemExit("missing file: " + s["file"]))) or (s.get("screenshot") and not Path(s["screenshot"]).exists() and (_ for _ in ()).throw(SystemExit("missing screenshot: " + s["screenshot"])))]; \
		metas = sorted(Path("meta").glob("*.json")); \
		[None for p in metas if (lambda d: not (Path("native")/(d["id"]+".cpp")).exists() and not (Path("shaders")/(d["id"]+".glsl")).exists())(json.loads(p.read_text(encoding="utf-8"))) and (_ for _ in ()).throw(SystemExit("orphan meta: " + str(p)))]; \
		print(f"OK: verified {len(scenes)} registry scenes, {len(metas)} meta files, and all built .so exports")'

clean:
	rm -rf build
