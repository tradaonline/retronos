#!/bin/sh
# Build the PSP shelf's core, ppsspp_libretro.so, and the files it reads from
# Bios/PPSSPP (PPSSPP's assets/: the PSP's fonts in flash0, the VFPU tables,
# the game fixes in compat.ini, the system dialogs' languages and atlas).
#
# PPSSPP v1.20.4, the release ROCKNIX's libretro core (ppsspp-lr) and ArkOS's
# standalone PPSSPP pin, and the base Deadstation Portable (the Brick's PSP
# emulator) is cut from, so its speedups can come over as patches later.
# Every RK3326 system runs the PSP on PPSSPP; ROGUE OS, ROCKNIX, Knulli and
# ArkOS each run it standalone by default. ZyperOS runs its libretro core in
# Diatom, which gives a core OpenGL ES in its GPU frames (diatom/src/hw.c).
# The notes on the four systems are in this change's PR.
#
# The flags are ROCKNIX's ppsspp-lr OpenGL ES set without its Vulkan and
# Wayland (the Pixel 2 has neither in Diatom): USING_GLES2, the one OpenGL ES
# build PPSSPP has (it uses OpenGL ES 3 when the context is 3.x, and Mesa's
# Mali is allowed it at this release, Common/GPU/OpenGL/GLFeatures.cpp),
# FBDEV without EGL, the libretro core. And ROCKNIX's two build patches as
# compiler flags: -Ofast -fno-tree-slp-vectorize, -mno-outline-atomics (the
# Cortex-A35 has no LSE atomics, so the inline LL/SC loops are what it runs
# anyway), with the RK3326's CPU, -mcpu=cortex-a35. FFmpeg (the PSP's movies
# and some of its sound) is the static aarch64 build in PPSSPP's own ffmpeg
# submodule, as Knulli and ArkOS link it: plastron has no FFmpeg.
#
# The source is PPSSPP's git tree at the release's commit with its
# submodules, at the commits the tree records: git checks every object by its
# hash, so the commit names all of it. The build itself reads nothing from
# the network. Fifteen patches of ours, and mk/core-stamp.sh holds the core
# to them (each patch says why):
#   mk/patches/ppsspp-serialize-size.patch  the emulation thread runs again
#                                           after the core measures a state,
#                                           and is paused for the state that
#                                           follows (no state written while a
#                                           frame runs)
#   mk/patches/ppsspp-audio-thread.patch    the sound the emulation thread
#                                           mixes is no longer lost while
#                                           retro_run hands it over
#   mk/patches/ppsspp-context-null.patch    no ContextDestroy on the context
#                                           retro_unload_game deleted (every
#                                           PSP quit crashed Diatom)
#   mk/patches/ppsspp-gl-draw-range.patch   indexed draws give OpenGL their
#                                           index range, so Panfrost does not
#                                           read every draw's indices back
#   mk/patches/ppsspp-panfrost-blit.patch   framebuffer copies are blits on
#                                           Panfrost, which copies images on
#                                           the CPU after waiting for the GPU
# and four of Deadstation Portable's CPU speedups (the ARM64 code only: its
# Vulkan, its GE thread and its Brick panel code have no place in a libretro
# core on OpenGL ES), each the same results as before:
#   mk/patches/ppsspp-vertex-pairs.patch    the vertex decoder JIT decodes
#                                           two vertices a loop
#   mk/patches/ppsspp-vfpu-jit.patch        vsge, vslt, vf2i and a single
#                                           vsin, vcos or vasin compiled, not
#                                           interpreted
#   mk/patches/ppsspp-vfpu-dot.patch        the VFPU's exact dot product in
#                                           NEON
#   mk/patches/ppsspp-jit-blocks.patch      the JIT's rarely run code out of
#                                           the way of its blocks, and a
#                                           jump's dispatch in place
#   mk/patches/ppsspp-tc-float-bounds.patch the vertex decoder JIT keeps the
#                                           texture bounds for through-mode
#                                           float UVs (MotorStorm: Arctic
#                                           Edge, 2.8 to 19 frames a second)
# and the late skip the Nintendo DS has, from the same signal of Diatom's:
#   mk/patches/ppsspp-frontend-frameskip.patch
#                                           a frame the frontend will not
#                                           show (late, under frameskip=late,
#                                           or passed over in fast forward)
#                                           is left undrawn, never two in a
#                                           row (ppsspp_frontend_frameskip,
#                                           auto by default)
# and a fix of PPSSPP's own, backported:
#   mk/patches/ppsspp-boot-unload.patch     a game unloaded while it boots
#                                           joins the loader thread, so the
#                                           next PSP game starts (it failed
#                                           an assert in a resident Diatom)
# and the OpenGL ES 3 calls on the TrimUI Smart Pro and Brick, whose EGL
# (Imagination's 1.4, for the GE8300) has none of them, so every PSP game
# crashed at address 0 there:
#   mk/patches/ppsspp-gl3-frontend-procs.patch
#                                           the core asks the frontend
#                                           (hw_render.get_proc_address) for
#                                           its OpenGL ES 3 calls, not EGL
#   mk/patches/ppsspp-gl3-fallback.patch    with them missing, an ES 3
#                                           context is used as ES 2.0 (a fix
#                                           of PPSSPP's own, backported)
# and Vulkan's device on the TrimUI Smart Pro S's Mali-G57, which refused it:
#   mk/patches/ppsspp-vk-device-features.patch
#                                           the features go in the device's
#                                           VkPhysicalDeviceFeatures2 alone,
#                                           not in pEnabledFeatures as well
#
# In mk/cmake-cores.Dockerfile, Debian bullseye's g++ 10 and CMake.
# SOURCE_DATE_EPOCH is the release's date: the libpng PPSSPP bundles writes
# the time it was built into the core (__DATE__ and __TIME__, which GCC takes
# from it), and two builds an hour apart differed in nothing else. Checked
# as the other OpenGL ES cores are: no unversioned undefined symbol but
# OpenGL ES's and EGL's own (it would not dlopen), then against the sha256s
# here, the core's and the assets' (every file's sha256, in path order).
#
#   vendor/cores/ppsspp_libretro.so
#   vendor/ppsspp/                  assets/, as PPSSPP ships it; mk/payload.sh
#                                   ships it as ZyperOS/ppsspp and launch.sh
#                                   puts it in Bios/PPSSPP
#
# The TrimUI Smart Pro S (tg5050) has its own build of the same source and
# patches, for its Cortex-A55 (-mcpu=cortex-a55: ARMv8.2's LSE atomics inline
# instead of LL/SC loops, and the A55's scheduling), installed beside the
# RK3326's core rather than over it:
#
#   vendor/tg5050/cores/ppsspp_libretro.so   plastron's tg5050-ui puts it in
#                                            place of vendor/cores' one
#
# It is built with Debian bullseye's aarch64 cross compiler, the same GCC 10.2
# and libraries as the native image (mk/cmake-cores-cross.Dockerfile), on an
# x86_64 host, the host the TG5050's plastron build runs on; its sha256 is
# that build's (SHA_TG5050). The same source cross-built with -mcpu=cortex-a35
# asks the device for the same glibc and libstdc++ versions as the native
# build (GLIBC_2.30, GLIBCXX_3.4.22).
#
# Usage: mk/build-ppsspp.sh [--tg5050] [work dir]
set -e
TG5050=0
[ "$1" = --tg5050 ] && { TG5050=1; shift; }
ROOT=$(cd "$(dirname "$0")/.." && pwd)
WORK=${1:-/tmp/zyperos-ppsspp}
PIN=fa50bb1976065c4f8b1b47af227d367fe9771555   # hrydgard/ppsspp v1.20.4
EPOCH=1778934711                               # v1.20.4's commit time
SHA=c7c8961229a0aa1a309b90fedbbfd54a0b8d1d125eb929aae18c5d5f8e7700d6
SHA_TG5050=3f80de2d3c6d04610db30469766399f14c79d873293f9b2c3b7ee56c498edf61
DATA_SHA=28710ec72df453e824376c055b49d33197bb91bf4245c7c2fda6b59b287f4b30
# What the libretro core builds from (OpenXR's SDK and miniupnp for their
# headers alone: Common/VR and Core/Util/PortManager.h include them on every
# platform, UPnP off). Left out: the test suite, Discord's (off), macOS's
# SDL, the web debugger's page, Android's Adreno tools and MoltenVK
SUBMODULES='libretro/libretro-common ffmpeg ext/armips ext/glslang ext/SPIRV-Cross
ext/rapidjson ext/zstd ext/cpu_features ext/rcheevos ext/naett ext/libchdr
ext/lua ext/freetype ext/nanosvg ext/aemu_postoffice ext/OpenXR-SDK ext/miniupnp'

command -v docker >/dev/null || { echo "need docker" >&2; exit 1; }
command -v git    >/dev/null || { echo "need git" >&2; exit 1; }
if [ $TG5050 = 1 ]; then
	[ "$(uname -m)" = x86_64 ] || { echo "!! --tg5050 builds on an x86_64 host" >&2; exit 1; }
	# Vulkan's KMS surface on: in the libretro core it only names the
	# surface Diatom hands over (Common/GPU/Vulkan/VulkanContext.cpp's
	# WINDOWSYSTEM_DISPLAY under __LIBRETRO__ asks the frontend's
	# vkCreateDisplayPlaneSurfaceKHR, libretro/libretro_vulkan.cpp), and
	# without a platform the core makes no surface and its swapchain has none:
	# Diatom's Vulkan frames (diatom/src/hw_vk.c)
	IMAGE=zyperos-cmake-cores-cross PLATFORM=linux/amd64 CPU=cortex-a55 SHA=$SHA_TG5050 VKDISPLAY=ON
	DEST=$ROOT/vendor/tg5050
	docker build --platform $PLATFORM -q -f "$ROOT/mk/cmake-cores-cross.Dockerfile" -t $IMAGE "$ROOT/mk" >/dev/null
else
	IMAGE=zyperos-cmake-cores PLATFORM=linux/arm64 CPU=cortex-a35 VKDISPLAY=OFF
	DEST=$ROOT/vendor
	docker build --platform $PLATFORM -q -f "$ROOT/mk/cmake-cores.Dockerfile" -t $IMAGE "$ROOT/mk" >/dev/null
fi

SRC="$WORK/ppsspp"
mkdir -p "$WORK"
[ -d "$SRC/.git" ] || git clone -q --no-checkout https://github.com/hrydgard/ppsspp.git "$SRC"
git -C "$SRC" cat-file -e "$PIN^{commit}" 2>/dev/null || git -C "$SRC" fetch -q origin "$PIN"
git -C "$SRC" -c advice.detachedHead=false checkout -q --force "$PIN"
git -C "$SRC" clean -q -dffx
[ "$(git -C "$SRC" rev-parse HEAD)" = "$PIN" ] || { echo "!! PPSSPP is not at $PIN" >&2; exit 1; }
# shellcheck disable=SC2086
git -C "$SRC" submodule update -q --init --force --depth 1 --recursive -- $SUBMODULES
git -C "$SRC" apply "$ROOT/mk/patches/ppsspp-serialize-size.patch"
git -C "$SRC" apply "$ROOT/mk/patches/ppsspp-audio-thread.patch"
git -C "$SRC" apply "$ROOT/mk/patches/ppsspp-context-null.patch"
git -C "$SRC" apply "$ROOT/mk/patches/ppsspp-gl-draw-range.patch"
git -C "$SRC" apply "$ROOT/mk/patches/ppsspp-panfrost-blit.patch"
git -C "$SRC" apply "$ROOT/mk/patches/ppsspp-vertex-pairs.patch"
git -C "$SRC" apply "$ROOT/mk/patches/ppsspp-vfpu-jit.patch"
git -C "$SRC" apply "$ROOT/mk/patches/ppsspp-vfpu-dot.patch"
git -C "$SRC" apply "$ROOT/mk/patches/ppsspp-jit-blocks.patch"
git -C "$SRC" apply "$ROOT/mk/patches/ppsspp-tc-float-bounds.patch"
git -C "$SRC" apply "$ROOT/mk/patches/ppsspp-frontend-frameskip.patch"
git -C "$SRC" apply "$ROOT/mk/patches/ppsspp-boot-unload.patch"
git -C "$SRC" apply "$ROOT/mk/patches/ppsspp-gl3-frontend-procs.patch"
git -C "$SRC" apply "$ROOT/mk/patches/ppsspp-gl3-fallback.patch"
git -C "$SRC" apply "$ROOT/mk/patches/ppsspp-vk-device-features.patch"
git -C "$SRC" apply "$ROOT/mk/patches/ppsspp-gl-program-cache.patch"
git -C "$SRC" apply "$ROOT/mk/patches/ppsspp-readback-copy-texture.patch"
git -C "$SRC" apply "$ROOT/mk/patches/ppsspp-frameskip-tolerance.patch"
git -C "$SRC" apply "$ROOT/mk/patches/ppsspp-auto-cpu-clock.patch"

docker run --rm --platform $PLATFORM -v "$SRC:/src" -e SOURCE_DATE_EPOCH="$EPOCH" \
	-e CPU=$CPU -e VKDISPLAY=$VKDISPLAY $IMAGE bash -c '
set -e
FLAGS="-Ofast -fno-tree-slp-vectorize -mno-outline-atomics -mcpu=$CPU"
CROSS=
STRIP=strip NM=nm READELF=readelf
if [ "$(uname -m)" != aarch64 ]; then
	CROSS="-DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64
	-DCMAKE_C_COMPILER=aarch64-linux-gnu-gcc -DCMAKE_CXX_COMPILER=aarch64-linux-gnu-g++
	-DCMAKE_FIND_ROOT_PATH=/usr/aarch64-linux-gnu -DCMAKE_LIBRARY_ARCHITECTURE=aarch64-linux-gnu"
	STRIP=aarch64-linux-gnu-strip NM=aarch64-linux-gnu-nm READELF=aarch64-linux-gnu-readelf
fi
mkdir -p /tmp/b && cd /tmp/b
cmake /src $CROSS -DCMAKE_BUILD_TYPE=Release -DLIBRETRO=ON -DFORCED_CPU=aarch64 \
	-DCMAKE_C_FLAGS="$FLAGS" -DCMAKE_CXX_FLAGS="$FLAGS" \
	-DUSING_GLES2=ON -DUSING_FBDEV=ON -DUSING_EGL=OFF \
	-DVULKAN=OFF -DUSE_VULKAN_DISPLAY_KHR=$VKDISPLAY -DUSING_X11_VULKAN=OFF -DUSE_WAYLAND_WSI=OFF \
	-DUSE_FFMPEG=ON -DUSE_SYSTEM_FFMPEG=OFF -DBUILD_SHARED_LIBS=OFF \
	-DANDROID=OFF -DWIN32=OFF -DAPPLE=OFF -DUSING_QT_UI=OFF -DUNITTEST=OFF \
	-DSIMULATOR=OFF -DHEADLESS=OFF -DUSE_DISCORD=OFF -DUSE_MINIUPNPC=OFF \
	> cmake.log 2>&1 || { tail -30 cmake.log >&2; exit 1; }
make -j3 ppsspp_libretro > make.log 2>&1 ||
	{ grep -E -B2 -A6 "error:|Error [0-9]|undefined reference" make.log | head -60 >&2; exit 1; }
so=$(find . -name ppsspp_libretro.so | head -1)
$STRIP --strip-unneeded $so
# OpenGL ES, EGL and zlib functions are unversioned and come from
# libGLESv2, libEGL and libz, which the core names (NEEDED) and plastron
# has; anything else would not resolve
Z=" (gl|egl)[A-Z]| (adler32|crc32|deflate|inflate|gz|compress|uncompress|zError|zlibVersion)"
[ "$($NM -D -u $so | grep -v " w " | grep -v "@" | grep -Evc "$Z")" = 0 ] \
  || { $NM -D -u $so | grep -v " w " | grep -v "@" | grep -Ev "$Z" >&2;
       echo "!! undefined symbols - the core will not dlopen" >&2; exit 1; }
! $READELF -d $so | grep -q "libGL\." || { echo "!! $so links desktop OpenGL" >&2; exit 1; }
cp $so /src/ppsspp_libretro.so
'
SO="$SRC/ppsspp_libretro.so"
GOT=$(shasum -a 256 "$SO" | cut -d' ' -f1)
GOT_DATA=$(cd "$SRC/assets" && find . -type f ! -name .git | LC_ALL=C sort |
	while IFS= read -r f; do shasum -a 256 "$f"; done | shasum -a 256 | cut -d' ' -f1)
if [ "$GOT" != "$SHA" ] || [ "$GOT_DATA" != "$DATA_SHA" ]; then
	echo "!! ppsspp sha256 $GOT, expected $SHA" >&2
	echo "!! ppsspp assets sha256 $GOT_DATA, expected $DATA_SHA" >&2
	echo "  The toolchain image or the source changed. Verify the core, then" >&2
	echo "  update SHA and DATA_SHA here." >&2
	exit 1
fi
mkdir -p "$DEST/cores"
cp "$SO" "$DEST/cores/ppsspp_libretro.so"
if [ $TG5050 = 1 ]; then
	# The assets are the same files: vendor/ppsspp, from the RK3326 build
	echo "  built  ppsspp for the tg5050, -mcpu=$CPU ($PIN)"
	echo "  sha256 $GOT"
	sh "$ROOT/mk/core-stamp.sh" write ppsspp "$DEST"
	exit 0
fi
rm -rf "$ROOT/vendor/ppsspp"
mkdir -p "$ROOT/vendor/ppsspp"
( cd "$SRC/assets" && find . -type f ! -name .git | LC_ALL=C sort |
	while IFS= read -r f; do mkdir -p "$ROOT/vendor/ppsspp/${f%/*}"; cp "$f" "$ROOT/vendor/ppsspp/$f"; done )
echo "$PIN" > "$ROOT/vendor/ppsspp/.pin"
echo "  built  ppsspp ($PIN)"
echo "  sha256 $GOT"
# Which patches are in it, for mk/payload.sh to hold it to (mk/core-stamp.sh)
sh "$ROOT/mk/core-stamp.sh" write ppsspp
