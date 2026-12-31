# Testing

> **خلاصه:** دو رانر تست داریم: سوئی C++‏ (`kimia_tests`، ۱۴۲۳ تست)
> و سوئی KGL‏ (`KTests` با فایل `Tests/engine.kgltest`). گیت مرجع
> اجرای محلی `Tools/run_tests.sh` است؛ GitHub Actions غیرفعال است.
>exit code بیلد را همیشه چک کنید — grep روی لاگ بیلد می‌تواند خطا را
> پنهان کند و باینری قدیمی پاس کاذب بدهد.

## Runners

| Runner | Driver | Suites |
|---|---|---|
| `kimia_tests` | C++ (`Tests/include/kimia_test.h`, `KIMIA_TEST(...)`) | ~79 source files by subsystem (Physics, World*, Skeleton, CharacterFormat, Renderer, Kng/Kwg, Net, …) |
| `KTests` | KGL-syntax suites (`Tests/engine.kgltest`) via `build/bin/KTests` | Engine-level suite; CMake `check` target wraps it |

Reference gate:

```sh
bash Tools/run_tests.sh               # full local gate (Release, -Werror)
bash Tools/run_tests.sh --sanitize    # ASan + UBSan
./build/bin/kimia_tests <substring>   # fast inner loop, e.g. `foot_lock`
```

Current count: **1423 tests passing** (stage-49 final; environment-
gated tests report SKIP when `KIMIA_IFS_GAME_DIR` /
`KIMIA_FOOT_CONTACT_MODEL` env vars are unset — skips are reported,
never silently counted as passes). The KTests/KGL suite is part of
the same reference gate (`Tools/run_tests.sh`): besides the C++ suite
it runs the browser-bridge node checks and the release-version /
package guard (`Tools/check_release_versions.py`, 46 checks).

## Writing tests that mean something

- **Deterministic A/B protocols** are the house style for animation:
  identical input drives, one with the feature on and one off, compare
  posed-mesh measurements frame by frame (warp, stride, foot-IK tests).
- **Measure robust statistics.** Maxima are polluted by teleports and
  tread-entry spikes (a one-frame ramp can spike to riser height);
  prefer mean/p95 over settled windows, and sample only inside known
  windows (e.g. gait-state-gated frames, safe lane bounds).
- **Synthetic clips need distinguishing features** — a uniform clip ties
  every motion-matching candidate and makes phase assertions vacuous.
- **Velocity probes need short windows.** A 10 ms probe sees spring
  decay phase; use ~1 ms to measure inertialization velocity continuity.
- **Respect world physics quirks in fixtures**: descend steps (ascending
  risers pin the controller — see [Physics.md](Physics.md)); keep the
  ball in play or drives get kickoff-reset mid-test; stay inside the
  pitch clamp.

## Pitfalls (hard-won)

1. **Check the build exit status.** Piping build output through `grep`
   can mask a compile error and leave a stale binary that "passes".
2. **Re-run CMake configure after adding a new test source file**, or the
   new file silently isn't built.
3. The framework header is `kimia_test.h` (not `TestFramework.h`);
   unused-variable warnings are errors (`-Werror=unused-variable`).
4. One edit at a time per file when patching; verify with grep after
   each edit — parallel edits to the same file corrupt each other.

## Fixtures

- `Worlds/anim46_test.kimia` — steps stage (generator:
  `Tools/build_anim46_test_world.py`); descent protocol: player
  (0, 0.8, 5.5), aim π, input (0,−1), pace 2.0.
- `assets/characters/footballer.kchar` + clips — the reference
  character for animation tests/benches.
- Tests construct variant worlds in-code (save → text surgery →
  `tmpPath(...)`) rather than committing many near-duplicate fixtures.
