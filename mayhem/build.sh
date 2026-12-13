#!/usr/bin/env bash
# mayhem/build.sh — build Endless Sky's game library twice (sanitized + coverage-instrumented for the
# fuzz harnesses, plain for upstream's Catch2 unit tests) and link every harness against it.
# Runs as `mayhem` in /mayhem; re-runnable and offline (all deps are Debian packages in the image).
set -euo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH

: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
export CC CXX

cd "$SRC"
# Every build directory lives under build/, which upstream's .gitignore already ignores.
OUT="$SRC/build/out"
mkdir -p "$OUT"

# 1) The game library (EndlessSkyLib, an OBJECT library of everything but main.cpp), sanitized and
#    with SanitizerCoverage so the fuzzed game code is instrumented. CMAKE_BUILD_TYPE=None keeps
#    upstream's Debug-only sanitizer set and Release-only LTO/-fno-rtti out of this build.
FUZZ_CXXFLAGS="-O1 $SANITIZER_FLAGS -fsanitize=fuzzer-no-link $DEBUG_FLAGS"
cmake -S . -B build/fuzz -G Ninja -DCMAKE_BUILD_TYPE=None -DBUILD_TESTING=OFF -DES_USE_VCPKG=OFF \
	-DCMAKE_CXX_FLAGS="$FUZZ_CXXFLAGS"
cmake --build build/fuzz -j"$MAYHEM_JOBS" --target EndlessSkyLib

mapfile -t LIB_OBJS < <(find build/fuzz/source/CMakeFiles/EndlessSkyLib.dir -name '*.o' | LC_ALL=C sort)
LIBS="$(pkg-config --libs sdl2 libpng libjpeg libavif glew gl openal minizip flac++ uuid zlib) -lmad -lpthread"

# 2) Harnesses: a libFuzzer binary and a run-once -standalone reproducer each.
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS -c mayhem/lsan_off.cc -o "$OUT/lsan_off.o"
$CC $SANITIZER_FLAGS $DEBUG_FLAGS -c "$STANDALONE_FUZZ_MAIN" -o "$OUT/standalone_main.o"

build_harness() { # <name> <source> [extra flags...]
	local name="$1" src="$2"; shift 2
	$CXX -std=c++20 -O1 $SANITIZER_FLAGS -fsanitize=fuzzer-no-link $DEBUG_FLAGS -I source -I mayhem/harnesses "$@" \
		-c "$src" -o "$OUT/$name.o"
	# shellcheck disable=SC2086
	$CXX $SANITIZER_FLAGS $DEBUG_FLAGS $LIB_FUZZING_ENGINE "$OUT/$name.o" "${LIB_OBJS[@]}" "$OUT/lsan_off.o" \
		$LIBS -o "$OUT/$name"
	# shellcheck disable=SC2086
	$CXX $SANITIZER_FLAGS $DEBUG_FLAGS "$OUT/standalone_main.o" "$OUT/$name.o" "${LIB_OBJS[@]}" "$OUT/lsan_off.o" \
		$LIBS -o "$OUT/$name-standalone"
}
build_harness fuzz_datafile mayhem/harnesses/fuzz_datafile.cpp
build_harness fuzz_conversation mayhem/harnesses/fuzz_conversation.cpp
build_harness fuzz_image_png mayhem/harnesses/fuzz_image.cpp -DFUZZ_IMAGE_EXT='".png"'
# No JPEG target: ReadJPG uses libjpeg's default jpeg_std_error handler, whose error_exit calls
# exit() on any corrupt JPEG, so nearly every input ends the process (libFuzzer: "fuzz target exited").
build_harness fuzz_image_avif mayhem/harnesses/fuzz_image.cpp -DFUZZ_IMAGE_EXT='".avif"'
build_harness fuzz_sound_wav mayhem/harnesses/fuzz_sound_wav.cpp
build_harness fuzz_zip mayhem/harnesses/fuzz_zip.cpp
build_harness fuzz_gamedata mayhem/harnesses/fuzz_gamedata.cpp
build_harness fuzz_savegame mayhem/harnesses/fuzz_savegame.cpp
build_harness fuzz_music_mp3 mayhem/harnesses/fuzz_music.cpp
build_harness fuzz_music_flac mayhem/harnesses/fuzz_music.cpp -DFUZZ_MUSIC_FLAC

# 3) Upstream's tests with the project's normal flags (no sanitizers), for mayhem/test.sh: the Catch2
#    unit suite, the game binary, and the `IntegrationTests` target, which asks that binary for its
#    integration tests (`--tests`) and registers each with CTest (label `integration`), as upstream CI's
#    `ctest --preset linux-ci` does. ES_USE_OFFSCREEN=ON matches upstream's linux-ci preset; the tests
#    run headless on SDL's dummy video driver (GameWindow::Init), so they need no display or GL.
cmake -S . -B build/tests -G Ninja -DCMAKE_BUILD_TYPE=None -DBUILD_TESTING=ON -DES_USE_VCPKG=OFF \
	-DES_USE_OFFSCREEN=ON -DCMAKE_CXX_FLAGS="-O1 $COVERAGE_FLAGS" -DCMAKE_EXE_LINKER_FLAGS="$COVERAGE_FLAGS"
cmake --build build/tests -j"$MAYHEM_JOBS" --target EndlessSkyTests EndlessSky IntegrationTests
