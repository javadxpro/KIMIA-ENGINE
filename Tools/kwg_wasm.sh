#!/usr/bin/env bash
# Tools/kwg_wasm.sh — turn a KIMIA game into one .html a browser can open.
#
#   Tools/kwg_wasm.sh                       # Examples/WebKwg, bundled to build-kwg/
#   Tools/kwg_wasm.sh --view 640x360        # pin the resolution (for a fair fps number)
#   Tools/kwg_wasm.sh --no-bundle           # just the .wasm module
#
# Two toolchains, tried in this order:
#   1. Emscripten (em++ on PATH) — the product path, see Documentation/WebGL.md.
#   2. zig (`python3 -m ziglang c++ -target wasm32-wasi`) — a fallback for a
#      machine that cannot fetch the Emscripten SDK. `pip install ziglang` is all
#      it needs, and it is the path the web spike was measured on.
#
# What this script does NOT do: prove the page renders. It proves the module
# builds and that the bundler accepts its ABI (kimia_kwg bundle --verify re-reads
# the page and checks the payload byte for byte). Pixels on a screen need a
# browser, and that is said out loud in Documentation/KWG.md rather than implied
# by a green checkmark here.
set -u
set -o pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SRC="$ROOT/Examples/WebKwg/main.cpp"
OUTDIR="$ROOT/build-kwg"
VIEW=""
BUNDLE=1
PROJECT="$ROOT/Games/street_iran.kgame"
KIMIA_KWG=""

while [ $# -gt 0 ]; do
  case "$1" in
    --src) SRC="$2"; shift 2 ;;
    --out) OUTDIR="$2"; shift 2 ;;
    --view) VIEW="$2"; shift 2 ;;
    --project) PROJECT="$2"; shift 2 ;;
    --tool) KIMIA_KWG="$2"; shift 2 ;;
    --no-bundle) BUNDLE=0; shift ;;
    -h|--help) sed -n '2,26p' "${BASH_SOURCE[0]}"; exit 0 ;;
    *) printf 'unknown argument: %s\n' "$1" >&2; exit 2 ;;
  esac
done

mkdir -p "$OUTDIR"
MODULE="$OUTDIR/game.wasm"

INCLUDES=(
  -I "$ROOT/Engine/Renderer/include"
  -I "$ROOT/Engine/Graphics/include"
  -I "$ROOT/Engine/Math/include"
  -I "$ROOT/Engine/Core/include"
  -I "$ROOT/Engine/Physics/include"
  -I "$ROOT/Engine/Assets/include"
)
SOURCES=(
  "$SRC"
  "$ROOT/Engine/Physics/src/Physics.cpp"
  "$ROOT/Engine/Core/src/Time.cpp"
  "$ROOT/Engine/Renderer/src/SoftwareRenderer.cpp"
)
EXPORTS=(kwg_init kwg_step kwg_frame kwg_frame_width kwg_frame_height kwg_frame_bytes kwg_event kwg_reset kwg_slope_degrees)

# The engine's one `throw` on this path is FixedTimeStep's constructor guard.
# wasm32 exception lowering is broken in the clang this zig ships (a `cleanupret`
# the backend cannot select), so the fallback build links these instead. They
# abort loudly — a silent wrong answer would be worse — and the shim is NOT used
# on the Emscripten path, which supports exceptions properly.
write_eh_shim() {
  mkdir -p "$OUTDIR/obj"
  cat > "$OUTDIR/eh_shim.cpp" <<'CPP'
#include <cstdlib>
extern "C" {
void* __cxa_allocate_exception(unsigned long) { return nullptr; }
void __cxa_free_exception(void*) {}
void __cxa_throw(void*, void*, void (*)(void*)) { std::abort(); }
void* __cxa_begin_catch(void*) { return nullptr; }
void __cxa_end_catch() {}
void __cxa_rethrow() { std::abort(); }
}
CPP
}

printf '==> compiling %s → wasm\n' "$(basename "$SRC")"
if command -v em++ > /dev/null 2>&1; then
  TOOL=emscripten
  LINK_ARGS=(
    -sSTANDALONE_WASM=1
    -sALLOW_MEMORY_GROWTH=1
    -sINITIAL_MEMORY=33554432
    -O2
    "-sEXPORTED_FUNCTIONS=[$(printf '_%s,' "${EXPORTS[@]}" | sed 's/,$//')]"
  )
  em++ -std=c++17 "${INCLUDES[@]}" "${SOURCES[@]}" "${LINK_ARGS[@]}" -o "$MODULE" || exit 1
else
  TOOL=zig
  if ! python3 -c 'import ziglang' 2> /dev/null; then
    printf 'XX neither em++ nor the ziglang wheel is available.\n' >&2
    printf '   pip install ziglang   (or install the Emscripten SDK — see Documentation/WebGL.md)\n' >&2
    exit 3
  fi
  write_eh_shim
  # Compile per translation unit, because the flag that matters is not uniform
  # across them: the engine's hot paths must not carry exception landing pads.
  # Measured on this module (480x270, physics step): 11.1 us with exceptions on,
  # 5.7 us with them off — a 2x difference on the simulation, from one `throw`
  # that lives in a different file. Time.cpp keeps exceptions (its constructor
  # guard throws) and costs nothing hot.
  OBJ=()
  for source in "${SOURCES[@]}"; do
    obj="$OUTDIR/obj/$(basename "$source").o"
    mkdir -p "$OUTDIR/obj"
    case "$source" in
      */Time.cpp) FLAGS=(-std=c++17) ;;
      *)          FLAGS=(-std=c++17 -fno-exceptions -fno-rtti) ;;
    esac
    python3 -m ziglang c++ -target wasm32-wasi -O2 "${FLAGS[@]}" \
      "${INCLUDES[@]}" -c "$source" -o "$obj" || exit 1
    OBJ+=("$obj")
  done
  python3 -m ziglang c++ -target wasm32-wasi -O2 -c "$OUTDIR/eh_shim.cpp" -o "$OUTDIR/obj/eh_shim.o" || exit 1
  OBJ+=("$OUTDIR/obj/eh_shim.o")
  EXPORT_ARGS=()
  for name in "${EXPORTS[@]}"; do EXPORT_ARGS+=(-Wl,--export="$name"); done
  python3 -m ziglang c++ -target wasm32-wasi -o "$MODULE" "${OBJ[@]}" \
    -Wl,--no-entry "${EXPORT_ARGS[@]}" -Wl,--export-memory -Wl,--export=__heap_base || exit 1
fi

SIZE=$(wc -c < "$MODULE")
printf ' ok  %s via %s — %s bytes\n' "$MODULE" "$TOOL" "$SIZE"

if [ "$BUNDLE" -eq 0 ]; then
  exit 0
fi

if [ -z "$KIMIA_KWG" ]; then
  for candidate in "$ROOT/build/bin/kimia_kwg" "$ROOT/build-release/bin/kimia_kwg" "$OUTDIR/kimia_kwg"; do
    [ -x "$candidate" ] && KIMIA_KWG="$candidate" && break
  done
fi
if [ -z "$KIMIA_KWG" ]; then
  printf 'XX kimia_kwg not built. Run: cmake --build build --target kimia_kwg_tool\n' >&2
  printf '   (or pass --tool /path/to/kimia_kwg)\n' >&2
  exit 4
fi

PAGE="$OUTDIR/game.html"
ARGS=(bundle --root "$ROOT" --project "$PROJECT" --wasm "$MODULE" --out "$PAGE" --verify)
[ -n "$VIEW" ] && ARGS+=(--view "$VIEW")
printf '==> bundling one page\n'
"$KIMIA_KWG" "${ARGS[@]}" || exit 1
printf ' ok  %s (%s bytes) — open it in a browser; no server needed\n' "$PAGE" "$(wc -c < "$PAGE")"
