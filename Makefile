CXX       := g++
PHOS_INC  := $(shell if [ -f ../phos-engine/include/phos_scene.h ]; then echo ../phos-engine/include; else echo /usr/local/include; fi)
SRCS      := $(wildcard native/*.cpp)
SOS       := $(patsubst native/%.cpp,build/%.so,$(SRCS))

.PHONY: all registry clean

all: $(SOS)

build/%.so: native/%.cpp | build
	$(CXX) -std=c++20 -O2 -shared -fPIC -Wall -Wextra -Wno-unused-parameter -I$(PHOS_INC) $< -o $@ -lm -lpthread

build:
	mkdir -p build

registry:
	python3 scripts/build_registry.py

clean:
	rm -rf build
