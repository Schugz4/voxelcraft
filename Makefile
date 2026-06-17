CXX      ?= g++
CXXFLAGS ?= -O2 -std=c++17 -Wall -Wextra -Wno-unused-parameter

# Sources shared by every platform; the windowing backend is added per target.
CORE = src/main.cpp src/glfn.cpp src/noise.cpp src/blocks.cpp src/textures.cpp \
       src/world.cpp src/mesh.cpp src/player.cpp src/mob.cpp src/craft.cpp src/render.cpp
HDR  = $(wildcard src/*.h)

# --- Linux (native) ---------------------------------------------------------
LIN_SRC  = $(CORE) src/platform_x11.cpp
LIN_LIBS = -lX11 -lGL -lpthread -lm

voxelcraft: $(LIN_SRC) $(HDR)
	$(CXX) $(CXXFLAGS) $(LIN_SRC) -o $@ $(LIN_LIBS)

# --- Windows (cross-compile with MinGW-w64) ---------------------------------
# Override MINGW if your cross-g++ lives elsewhere, e.g.
#   make windows MINGW=x86_64-w64-mingw32-g++
MINGW    ?= $(HOME)/.local/mingw-cross/usr/bin/x86_64-w64-mingw32-g++-posix
WIN_SRC   = $(CORE) src/platform_win32.cpp
WIN_LIBS  = -lopengl32 -lgdi32
# -static bundles libstdc++/libgcc/winpthread so the .exe needs no extra DLLs.
WIN_FLAGS = -static -static-libgcc -static-libstdc++ -pthread -s

voxelcraft.exe windows: $(WIN_SRC) $(HDR)
	$(MINGW) $(CXXFLAGS) $(WIN_SRC) -o voxelcraft.exe $(WIN_FLAGS) $(WIN_LIBS)

.PHONY: clean run test windows
clean:
	rm -f voxelcraft voxelcraft.exe

run: voxelcraft
	./voxelcraft

test: voxelcraft
	./voxelcraft --selftest 600
