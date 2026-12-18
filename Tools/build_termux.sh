#!/usr/bin/env bash
# Build (and optionally smoke-test) the KIMIA engine on Termux / Android.
#
# This script configures a native CMake build with the system clang. The
# engine needs no game assets to build and run its test suite, and no GLES
# headers: GL is loaded at runtime (dlopen libGLESv2), and when <GLES3/gl3.h>
# is absent the renderer carries its own minimal type declarations.
#
#   bash Tools/build_termux.sh --deps        # install packages, then build
#   bash Tools/build_termux.sh               # build only (packages present)
#   bash Tools/build_termux.sh --no-smoke    # skip running the test suite
#   bash Tools/build_termux.sh --no-werror   # do not fail on new warnings
#   bash Tools/build_termux.sh --with-window # also build SDL2 examples
#   bash Tools/build_termux.sh --parallel=2  # cap build parallelism
#
# Everything is written under .local/termux-build (ignored by git).
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${KIMIA_TERMUX_BUILD_DIR:-$ROOT/.local/termux-build}"
JOBS="${KIMIA_TERMUX_JOBS:-$(nproc 2>/dev/null || echo 2)}"
if [ "$JOBS" -gt 4 ]; then JOBS=4; fi  # phones throttle and OOM easily
WERROR=ON
RUN_DEPS=0
RUN_SMOKE=1
WITH_WINDOW=0

usage() {
  sed -n '2,18p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'
}

for arg in "$@"; do
  case "$arg" in
    --deps) RUN_DEPS=1 ;;
    --no-werror) WERROR=OFF ;;
    --no-smoke) RUN_SMOKE=0 ;;
    --with-window) WITH_WINDOW=1 ;;
    --parallel=*) JOBS="${arg#*=}" ;;
    -h|--help) usage; exit 0 ;;
    *) echo "unknown option: $arg (see --help)" >&2; exit 2 ;;
  esac
done

IN_TERMUX=0
case "${PREFIX:-}" in
  *com.termux*) IN_TERMUX=1 ;;
esac

echo "== KIMIA / Termux build =="
echo "root      : $ROOT"
echo "build dir : $BUILD_DIR"
echo "jobs      : $JOBS"
echo "termux    : $([ "$IN_TERMUX" -eq 1 ] && echo yes || echo "no (generic POSIX build)")"

PKG_BASE="clang cmake make python git pkg-config"
PKG_GL="libglvnd"
PKG_WINDOW="sdl2"

if [ "$RUN_DEPS" -eq 1 ]; then
  if [ "$IN_TERMUX" -ne 1 ]; then
    echo "--deps needs Termux (pkg). Install clang/cmake/make/python/git manually." >&2
    exit 1
  fi
  pkg install -y $PKG_BASE || exit 1
  pkg install -y x11-repo 2>/dev/null || true   # hosts libglvnd / sdl2
  pkg install -y $PKG_GL || exit 1
  if [ "$WITH_WINDOW" -eq 1 ]; then pkg install -y $PKG_WINDOW || exit 1; fi
fi

missing=""
for tool in cmake make python3 git; do
  command -v "$tool" >/dev/null 2>&1 || missing="$missing $tool"
done
if [ -n "$missing" ]; then
  echo "missing tools:$missing" >&2
  echo "install with: pkg install $PKG_BASE" >&2
  exit 1
fi
if ! command -v clang >/dev/null 2>&1; then
  if [ "$IN_TERMUX" -eq 1 ]; then
    echo "missing clang — install with: pkg install clang" >&2
    exit 1
  fi
  echo "note: clang not found; CMake will use the default system compiler"
fi

# GLES3 headers are optional (the engine declares the few native types it
# needs). libglvnd only matters at runtime for the windowed GL path.
if [ "$IN_TERMUX" -eq 1 ] && [ ! -e "${PREFIX}/include/GLES3/gl3.h" ]; then
  echo "note: no ${PREFIX}/include/GLES3/gl3.h — fine; the engine builds without it (GL loads at runtime)"
fi

SDL_STATE="OFF (auto-detect)"
if [ "$WITH_WINDOW" -eq 1 ]; then
  SDL_STATE="ON (requested)"
fi
echo "window    : $SDL_STATE"

cmake -S "$ROOT" -B "$BUILD_DIR" \
  -DCMAKE_BUILD_TYPE=Release \
  -DKIMIA_WERROR="$WERROR" \
  -DKIMIA_BUILD_TESTS=ON \
  -DKIMIA_BUILD_TOOLS=ON \
  -DKIMIA_ENABLE_SDL2=ON \
  -DKIMIA_BUILD_ANDROID_JNI=OFF

echo "== building (this can take a while on a phone) =="
cmake --build "$BUILD_DIR" --target kimia_tests kimia_raytrace_cli kimia_cli --parallel "$JOBS"

if [ "$WITH_WINDOW" -eq 1 ]; then
  cmake --build "$BUILD_DIR" --target kimia_world_app kimia_first3d kimia_hello --parallel "$JOBS" || {
    echo "windowed examples failed to build (SDL2 missing? pkg install $PKG_WINDOW)" >&2
  }
fi

if [ "$RUN_SMOKE" -eq 1 ]; then
  echo "== running the test suite =="
  (cd "$ROOT" && "$BUILD_DIR/bin/kimia_tests")
  echo "== smoke test passed =="
fi

cat <<'NEXT'

Next steps:
  tests again     : ./.local/termux-build/bin/kimia_tests
  CPU raytracer   : ./.local/termux-build/bin/kimia_raytrace_cli
  windowed editor : ./.local/termux-build/bin/kimia_world_app
                    (needs: pkg install sdl2 x11-repo termux-x11 and the
                     Termux:X11 app; then: export DISPLAY=:0)
  guide           : Documentation/Termux.md
NEXT
