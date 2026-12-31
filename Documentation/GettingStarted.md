# Getting Started

> **خلاصه:** پروژه با CMake ساخته می‌شود (C++17). گام مرجع محلی
> `bash Tools/run_tests.sh` است که کل سوئی تست (۱۴۲۳ تست) را اجرا
> می‌کند. برای اجرای سریع، باینری `kimia_tests` با فیلتر زیررشته‌ای
> اجرا می‌شود و اپ دمو `kimia_world_app` دنیای خیابان ایران را باز
> می‌کند.

## Prerequisites

- A C++17 compiler (MSVC, GCC, or Clang) and CMake ≥ 3.20.
- Ninja or Make as the generator.
- Optional, per target: SDL2 (windowed apps), Emscripten (WebGL),
  Android NDK (APK). See [Platforms.md](Platforms.md).

## Configure and build

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

Useful targets (all under `build/bin/`):

| Target | What it is |
|---|---|
| `kimia_tests` | The full unit/integration suite (see [Testing.md](Testing.md)) |
| `kimia_world_app` | The world-editor application (playable worlds) |
| `kimia_bench_anim` | Animation benchmark (KCHAR load/skin, foot-slide measures) |
| `kimia_bench_frame` | Frame capture/benchmark (`--dump <dir>` writes JPG frames) |
| `kimia_bench_physics` | Physics benchmark |
| `kimia_cli`, `kimia_assets_cli` | CLI/accessory frontends |
| `KTests` | KGL-syntax test-suite runner (`Tests/engine.kgltest`) |
| `kimia_kgl` | `.kgame` manifest validator/runner frontend |
| `kimia_webgl` | WebGL build of the game (Emscripten toolchain required) |

## Test gate (the reference check)

GitHub Actions workflows in this repository are **archived/disabled**
(owner decision since 0.30); the local run is the gate:

```sh
bash Tools/run_tests.sh               # Release, -Werror, full suite
bash Tools/run_tests.sh --sanitize    # ASan + UBSan
bash Tools/run_tests.sh --tsan        # ThreadSanitizer
```

For a fast inner loop, run the test binary directly with a substring
filter from the repository root:

```sh
./build/bin/kimia_tests foot_lock     # one test
./build/bin/kimia_tests gait          # a group
./build/bin/kimia_tests               # everything (1423 tests)
```

Exit status is the pass/fail signal — never trust a filtered tail of a
build log (see [Testing.md](Testing.md) §Pitfalls).

## Run a world

```sh
./build/bin/kimia_world_app Worlds/street_iran.kimia
```

Worlds are plain-text `.kimia` scene files (format in [Scene.md](Scene.md)).
The shipped footballer character lives in `assets/characters/`
(`footballer.kchar` + per-gait `.kanim` clips); `Worlds/kchar_demo.kimia`
and `Worlds/anim46_test.kimia` are the animation-focused stages.

## Linux desktop build and `.deb` packaging

The default presets are headless: `linux-release` builds with the
SDL2 window backend **off**, so the app serves the WebViewer only.
For a native-window install on Debian/Ubuntu, install the SDL2
development package first (`apt install libsdl2-dev`; Fedora:
`SDL2-devel`) — the FHS staging tree refuses to configure without
it, because a system package whose menu entry opens no window is
worse than no package.

```sh
cmake --preset linux-deb            # FHS layout, SDL2 on, tests/tools off
cmake --build --preset linux-deb
cpack --preset deb                  # produces the .deb (DEB generator)
```

`linux-deb` inherits `linux-release` (Release, `-Werror`) and only
changes the install shape (`KIMIA_INSTALL_FHS=ON`: binaries under
`bin/`, data under `share/`) plus the SDL2/tests/tools switches.
The installed program is launched as `kimia_world --desktop`, which
opens the native window (SDL2 on Linux; D3D11 when available on
Windows builds) — this is also the Exec line of the packaged
`.desktop` menu entry. Without `--desktop`, the same binary runs
headless and serves the editor in the browser.

## Validate a game manifest

```sh
./build/bin/kimia_kgl validate Games/street_iran.kgame --root .
./build/bin/KTests run Tests/engine.kgltest --root . --build-dir build
```

## First code tour (suggested order)

1. `Engine/Scene/include/kimia/Scene.h` — the data model everything reads.
2. `Engine/Physics/include/kimia/Physics.h` — bodies, characters, raycast.
3. `Engine/World/include/kimia/World.h` — `WorldEditor`, the runtime API.
4. `Engine/Graphics/include/kimia/Animator.h` + `Skeleton.h` — animation.
5. `Engine/View/src/RenderSceneBuilder.cpp` — how a frame is assembled.
