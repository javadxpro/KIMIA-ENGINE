#!/usr/bin/env bash
# Independent experiment: creates a new workspace below .local, never patches main.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
TRIAL="$ROOT/WorkshopTrials/stage5"
mkdir -p "$ROOT/.local/stage5-reproduction"
WORK=$(mktemp -d "$ROOT/.local/stage5-reproduction/run.XXXXXXXX")
echo "Isolated copy: $WORK"
mkdir "$WORK/source" "$WORK/tmp"
# Preserve current working-tree state, including any prior uncommitted changes.
tar -C "$ROOT" --exclude='./.git' --exclude='./.local' --exclude='./WorkshopTrials' --exclude='./build' --exclude='./node_modules' -cf - . | tar -C "$WORK/source" -xf -
export TMPDIR="$WORK/tmp"
SRC="$WORK/source"; BUILD="$SRC/build"
sha256sum -c <(printf '%s  %s\n' c586c5bf3efe50bd7774f851f8c831490dd08feefab2ebd93121003cd3c811ce "$SRC/Engine/Assets/src/AssetPipeline.cpp")
cmake -S "$SRC" -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release -DKIMIA_BUILD_TESTS=ON -DKIMIA_BUILD_TOOLS=ON
cmake --build "$BUILD" --target kimia_assets_cli kimia_tests -j 2
mapfile -t INCLUDES < <(find "$SRC/Engine" -type d -name include -printf '%p\n')
ARGS=(); for i in "${INCLUDES[@]}" "$SRC/ThirdParty/ufbx" "$SRC/ThirdParty/stb" "$SRC/ThirdParty/dr"; do ARGS+=("-I$i"); done
LIBS=(); for lib in assets core ufbx stb_image stb_image_write stb_vorbis dr; do LIBS+=("$BUILD/libkimia_$lib.a"); done
compile() { g++ -std=c++17 "${ARGS[@]}" "$1" -Wl,--start-group "${LIBS[@]}" -Wl,--end-group -ldl -lpthread -o "$2"; }
compile "$TRIAL/compare_skin.cpp" "$WORK/compare_baseline"
(cd "$SRC" && patch -p1 < "$TRIAL/AssetPipeline-experimental.patch")
cmake --build "$BUILD" --target kimia_assets_cli kimia_tests -j 2
compile "$TRIAL/compare_skin.cpp" "$WORK/compare_modified"
compile "$TRIAL/compare_animation.cpp" "$WORK/compare_animation"
python3 "$TRIAL/test_reference.py" --baseline "$WORK/compare_baseline" --modified "$WORK/compare_modified" --animation "$WORK/compare_animation" -v
# C++ engine suite, plus separate CLI and intake checks. Optional full KTests below.
(cd "$SRC" && "$BUILD/bin/kimia_tests")
(cd "$SRC" && python3 Tests/test_asset_cli_safety.py --binary "$BUILD/bin/kimia_assets_cli" -v && python3 Tests/test_asset_intake.py -v)
if [[ "${FULL_CHECK:-0}" == 1 ]]; then cmake --build "$BUILD" --target check -j 2; fi
echo "Experimental artifacts are in $WORK; no change was applied to the main importer."
