# GitHub Actions workflows — **ARCHIVED, NOT RUNNING**

Every file in this folder ends in `.disabled`, so GitHub does not read any of
them. That is the owner's decision (free-plan quota) and it has stood since
`0.30`: no push spends Actions minutes, and nothing in this repository is
gated by a green checkmark. **The reference gate is the local run**:

```bash
bash Tools/run_tests.sh              # Release, -Werror, the whole KGL suite
bash Tools/run_tests.sh --sanitize   # ASan + UBSan
bash Tools/run_tests.sh --tsan       # ThreadSanitizer
```

`Documentation/CI.md` documents that gate; this file documents what the
archived jobs *would* do if they were renamed back.

## What each archived job was for

| File (as archived) | Job | What a green run meant |
| --- | --- | --- |
| `ci.yml.disabled` | `linux-gcc` | Release build with `-Werror`, zero warnings, the whole native KGL suite, and an app smoke run (the real binary serving one frame) |
| `ci.yml.disabled` | `sanitizers` | the same suite finds no memory error, no undefined behaviour, no data race |
| `ci.yml.disabled` | `windows-msvc-smoke` | the engine and editor compile with `/W4` and the binary runs `--version` — build only, no tests (`Tests/src/WebTests.cpp` needs raw POSIX sockets) |
| `ci.yml.disabled` | `wasm-smoke` | the engine compiles to WebGL2/WebAssembly and emits a page — a build, never a browser run |
| `android-apk.yml.disabled` | Android | the native `kimia_jni` library and the debug APK build |
| `windows-exe.yml.disabled` | Windows release | the self-contained single-file `kimia_world.exe` with embedded assets |

Triggers, as archived: `workflow_dispatch`, pushes to `main`, `arena/**` and
`feature/**`, and pull requests. No secrets — only the default `GITHUB_TOKEN`
for checkout.

## Gate status, said exactly

* These jobs were **gates** for each other in the archived YAML: none carries
  `continue-on-error` today.
* `wasm-smoke` was `continue-on-error: true` only until its first green run
  (2026-09-21), which is also the run that found `Examples/WebGLApp.cpp` had
  never been compiled. That exception was removed; when the files are
  re-enabled, all five jobs block again.
* A green archived run is **not** evidence about the current tree. The last
  recorded green Actions run is on commit `1754c63`; anything after it is
  unmeasured by CI, and Windows / Android / WebGL results in reports since then
  read "built, not verified on device".
* Re-enabling CI is a project decision, not a cleanup task — see
  `Documentation/KimiaRoadmap.md` (step 7) and `Documentation/Windows.md`.

## Notes kept from the archive

* `windows-exe.yml` installed SDL2 through vcpkg **only for the packaged
  release** — the one build that uses the SDL window backend. The smoke job in
  `ci.yml` builds headless and needs no third-party package.
* The Android workflow downloads the SDK/NDK pinned in the file (platform 34,
  build-tools 34.0.0, NDK 26.3.11579264) and builds with Gradle 8.7 against
  this same `CMakeLists.txt`.
* CTest is gone from the project's test configuration; the runner is `KTests`
  over `Tests/engine.kgltest`, which is what `Tools/run_tests.sh` invokes
  locally too. So a local green run and a (hypothetical) CI green run mean the
  same thing.
