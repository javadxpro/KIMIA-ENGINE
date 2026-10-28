# GitHub Actions workflows

Five jobs, no secrets (only the default `GITHUB_TOKEN` for checkout). All of
them build from a clean checkout — nothing is generated in the repository.

| File | Workflow | What it proves |
| --- | --- | --- |
| `ci.yml` → `linux-gcc` | Linux GCC | Release build with `-Werror` + the whole native KGL suite |
| `ci.yml` → `sanitizers` | ASan+UBSan and TSan | the same suite finds no memory error, no undefined behaviour and no data race |
| `ci.yml` → `windows-msvc-smoke` | Windows MSVC | the engine and editor compile with `/W4` and the binary runs (`--version`) |
| `ci.yml` → `wasm-smoke` | Emscripten | the engine compiles to WebGL2/WebAssembly and emits a page |
| `android-apk.yml` | Android | the native `kimia_jni` library and the debug APK build |
| `windows-exe.yml` | Windows release | the self-contained single-file `kimia_world.exe` with embedded assets |

## Triggers

Every workflow runs on `workflow_dispatch`, on pushes to `main`, `arena/**`
and `feature/**`, and on pull requests.

The Linux and sanitizer jobs should invoke the same `Tools/run_tests.sh` / KGL
suite as local development, so a green CI run and a green local run mean the
same thing. CTest is no longer part of the project test configuration. See
`Documentation/CI.md`.

## Running the same checks locally

```bash
bash Tools/run_tests.sh              # what linux-gcc does
bash Tools/run_tests.sh --sanitize   # what sanitizers (ASan+UBSan) does
bash Tools/run_tests.sh --tsan       # what sanitizers (TSan) does
```

## Every job is a gate

The wasm job ran with `continue-on-error: true` until it had passed once,
because Emscripten is unavailable in the development sandbox and an unverified
green claim is worse than an honest yellow job. It went green on 2026-09-21
(and immediately earned its keep: it found `Examples/WebGLApp.cpp` had never
been compiled). The exception is gone; all five jobs now block.

## Notes

- `windows-exe.yml` installs SDL2 through vcpkg **only for the packaged
  release**, which is the one build that uses the SDL window backend. The
  smoke job in `ci.yml` builds headless and needs no third-party package.
- The Android workflow downloads the SDK/NDK pinned in the file
  (platform 34, build-tools 34.0.0, NDK 26.3.11579264) and builds the APK with
  Gradle 8.7 against this same `CMakeLists.txt`.
