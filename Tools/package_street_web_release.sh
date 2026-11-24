#!/usr/bin/env bash
# Package an already-built Street Iran Emscripten page for Android + Windows browsers.
# This script does NOT compile. Build kimia_webgl_light_demo first.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${KIMIA_WEB_BUILD_DIR:-$ROOT/out/build/webgl-release/bin}"
OUT_ROOT="${KIMIA_WEB_PACKAGE_OUT:-$ROOT/release}"
VERSION="$(sed -n 's/^#define KIMIA_ENGINE_VERSION "\([^"]*\)"/\1/p' "$ROOT/Engine/Core/include/kimia/Version.h" | head -1)"
COMMIT="$(git -C "$ROOT" rev-parse --short HEAD 2>/dev/null || printf 'local')"
[[ -n "$VERSION" ]] || { echo "Cannot read engine version" >&2; exit 1; }

python3 "$ROOT/Tools/check_webgl_artifacts.py" --build-dir "$BUILD_DIR" --target street

mkdir -p "$OUT_ROOT"
PACKAGE_NAME="kimia-street-iran-web-${VERSION}-${COMMIT}"
STAGE="$OUT_ROOT/$PACKAGE_NAME"
ARCHIVE="$OUT_ROOT/$PACKAGE_NAME.tar.gz"
if [[ -e "$STAGE" || -e "$ARCHIVE" ]]; then
  echo "Refusing to overwrite existing release: $PACKAGE_NAME" >&2
  exit 1
fi
mkdir "$STAGE"

for suffix in html js wasm data; do
  cp "$BUILD_DIR/kimia_street_demo.$suffix" "$STAGE/"
done
cp "$BUILD_DIR/webrtc-peer.js" "$STAGE/"
cp "$BUILD_DIR/qrcode-generator.js" "$STAGE/"
cp "$BUILD_DIR/touch-stick.js" "$STAGE/"
cp "$BUILD_DIR/game-audio.js" "$STAGE/"

cat > "$STAGE/serve.sh" <<'RUN'
#!/usr/bin/env sh
set -eu
HERE="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
PORT="${1:-8000}"
cd "$HERE"
printf 'Open http://127.0.0.1:%s/kimia_street_demo.html in your browser.\n' "$PORT"
printf 'Stop the local server with Ctrl+C.\n'
exec python3 -m http.server "$PORT" --bind 127.0.0.1
RUN
chmod +x "$STAGE/serve.sh"

cat > "$STAGE/serve.cmd" <<'RUN'
@echo off
setlocal
cd /d "%~dp0"
set "PORT=%~1"
if "%PORT%"=="" set "PORT=8000"
where py >nul 2>nul
if not errorlevel 1 goto use_py
where python >nul 2>nul
if not errorlevel 1 goto use_python
echo Python 3 is required. Install Python or host these static files over HTTPS.
exit /b 1
:use_py
echo Open http://127.0.0.1:%PORT%/kimia_street_demo.html in your browser.
py -3 -m http.server %PORT% --bind 127.0.0.1
exit /b %ERRORLEVEL%
:use_python
echo Open http://127.0.0.1:%PORT%/kimia_street_demo.html in your browser.
python -m http.server %PORT% --bind 127.0.0.1
exit /b %ERRORLEVEL%
RUN

cat > "$STAGE/README.txt" <<EOF
KIMIA — Street Iran browser release
Engine version: $VERSION
Source revision: $COMMIT

This is a static browser game package, not an APK or EXE. It runs on Android
and Windows in a modern browser with WebGL 2 support. No compiler is needed
to play. Do not open the HTML with file://; WASM and preload data require HTTP.

ANDROID (Termux)
  1. Extract this folder.
  2. Install Python 3 once: pkg install python
  3. In Termux, cd into this folder and run: sh serve.sh
  4. Open the printed http://127.0.0.1:8000/kimia_street_demo.html URL.

WINDOWS
  1. Extract this folder.
  2. Install Python 3 once if it is not installed.
  3. Run serve.cmd; open the printed localhost URL in Edge or Chrome.

HOSTED PLAY
  Upload all files unchanged to any static HTTPS host and open
  kimia_street_demo.html. HTTPS is required for some browser features;
  localhost is allowed for local play.

This package contains the generated HTML/JavaScript/WebAssembly/data files
and local browser helper scripts. It contains no APK, EXE, game server, or
build toolchain. Internet multiplayer is not included in this release.
EOF

(
  cd "$STAGE"
  find . -type f ! -name MANIFEST.sha256 -print0 | sort -z | xargs -0 sha256sum > MANIFEST.sha256
)

tar -czf "$ARCHIVE" -C "$OUT_ROOT" "$PACKAGE_NAME"
printf 'Package folder: %s\nArchive: %s\n' "$STAGE" "$ARCHIVE"
