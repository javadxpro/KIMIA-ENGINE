# Architecture

> **خلاصه:** موتور از ۱۹ ماژول C++17 تشکیل شده که در لایه‌های مشخصی
> روی هم سوار می‌شوند: هسته و ریاضیات در پایین، صحنه/فیزیک/گرافیک در
> میانه، و WorldEditor و اپلیکیشن‌ها در بالا. داده بین لایه‌ها از طریق
> ساختارهای دادهٔ ساده (Scene/EntityData) و APIهای صریح ماژول‌ها رد
> و بدل می‌شود؛ هیچ ماژول بازی مستقیمی به رندرر وابسته نیست.

KIMIA-ENGINE is a C++17 engine built as CMake module libraries under
`Engine/<Module>/`, each exposing headers in `include/kimia/`. There are
19 modules; games and tools sit on top of the engine modules, never the
other way around.

## Module map

| Module | Responsibility (key headers) |
|---|---|
| `Core` | Foundations: `Types`, `Log`, `Time`, `Profiler`, `JobSystem`, `TextFormat`, `Version` |
| `Math` | `Vec`, `Mat4`, `Quat`, cameras, `Pbr` helpers |
| `Scene` | Data model and IO: `Entity`, `Scene`, `SceneIO` (the `.kimia` world format) |
| `Assets` | `AssetManager`, `AssetPipeline`, `Audio`, `CharacterFormats` (KCHAR/KANIM), `CharacterValidation`, `TextureCook` |
| `Graphics` | Skeleton/Animator/skinning, motion matching, texture codecs (BC1/BC7/ASTC/ETC2), font/denoise/edge-smooth image stages |
| `Physics` | `PhysicsWorld`: rigid bodies, character controller, raycast queries (the `Mesh*` experiment stack is an opt-in, unit-tested API with no shipped-world caller today — see [Physics.md](Physics.md)) |
| `World` | `WorldEditor` (play mode, squads, gait/IK runtime), AI, rules, HUD, agent walker |
| `View` | Frame assembly: `RenderSceneBuilder`, `CameraController`, `InputRouter`, `GameplayEvents` |
| `Renderer` | Backends and post: D3D11 (Windows; same PBR/shadow/display contract as GL since stage 53), EGL/GL, `GpuMesh`, `CinePost`, `ColorPipeline`, adaptive software quality, frame interpolation |
| `Platform` | Windowing/input abstraction: `Window`, `SDLWindow`, `InputState`, `Key`; plus `AudioOut`, the optional SDL2 native-speaker sink (stage 52 — silent when SDL2 or a device is absent) |
| `Runtime` | `RuntimeLoop` — the shared frame loop for apps |
| `App` | Application shells: `Engine`, `WorldServer`, `WebViewer`, embedded assets |
| `Profile` | `GameProfile` — per-game quality/feature configuration |
| `Net` | `Lobby`, `NetSession`, `Mqtt`, `Tcp` |
| `Assistant` | In-engine assistant surface (`Assistant`); dormant in shipped apps — no application loads a task yet |
| `Golf` | The golf game module (`Golf`) |
| `KGL` | Project-manifest language frontend: `.kgame` parsing (`KGL`, `KGLLex`), test suites (`KGLTest`), KWG bundles |
| `KNG` | KNG container format: format, pipeline, recipe, runtime |
| `Raytracer` | Software raytracer (`Raytracer`) |

## Core foundation

`Core` is the dependency-free base every module links (`kimia_core`).
`JobSystem` is deliberately a separate target (`kimia_jobs`) so core-only
users do not acquire a thread pool. Stage 56 audited each facility against
its real production use; the contracts below are what the tests pin, and
the "mature, unchanged" verdicts are stated as plainly as the fixes.

- **`Types`** — fixed-width aliases (`i8..u64`, `f32/f64`, `usize`) and
  nothing else. There are deliberately no alignment or byte-order helpers:
  file formats that need them define them at the format layer.
- **`Time` (`FixedTimeStep`)** — variable frame time in, whole fixed steps
  out. `advance()` always runs its callback (a throw leaves the step
  unconsumed); `advanceWhile()` refuses a step on a false return and keeps
  it pending for retry — `PhysicsWorld` uses that flavour so a failed mesh
  step is retryable. Both cap steps per frame and report the discarded
  backlog; non-finite, negative, or overflow-to-infinity sums are ignored
  whole with the accumulator intact. `interpolation()` is in `[0, 1)`
  normally, exactly `1.0` while a refused step is pending, and only exceeds
  1 when an `advance()` callback threw. Long-run drift was measured absent
  (10^7 frames of 1/60 s at a 1/120 s step: exactly 2·10^7 steps). The two
  live instances are not duplicate accumulation: `RuntimeLoop` steps game
  logic, `PhysicsWorld`'s accumulator adapts that rate to physics' 1/120 s.
- **`JobSystem` (`kimia_jobs`)** — explicitly owned bounded FIFO pool.
  `trySubmit` never blocks (false on full/stopped/empty); `parallelFor`
  runs rejected chunks on the caller and runs serially on pool workers, so
  nested parallelism cannot deadlock against a saturated queue. Exceptions
  travel through futures; `shutdown()` drains accepted work and is refused
  from any worker. Measured on a 2-core sandbox: ~765 ns/job sustained on
  trivial jobs, ~6.7 µs submit+wait round trip, `parallelFor` 1.94× on
  µs-scale work items — linear where it matters. That is sufficient for the
  actual consumers (skinning ranges, software culling); work stealing or
  dependency scheduling stays out until a workload demonstrates the need.
- **`Log` (`Logger`)** — thread-safe singleton. The sink is copied under
  the lock and invoked unlocked, so a sink may log reentrantly or replace
  itself. A throwing sink is swallowed: diagnostics never break the caller.
  A minimum-level filter (`setMinimumLevel`, default `Debug`) drops before
  the sink; the caller's `std::string` is still constructed, so hot-path
  debug logging must be guarded at the call site. With no sink, `Error`
  goes to `std::cerr`, the rest to `std::clog`. Honest limitation: shipped
  apps still print their own diagnostics (`fprintf`/`cerr` in
  `WorldEditorApp`); the logger is hardened and ready, migration is an
  app-layer decision, not a Core one.
- **`Profiler`** — thread-safe bounded ring of `ScopedProfile` samples
  (mutex-guarded, 65536 samples ≈ 3 MB, oldest overwritten, `samples()`
  returns a chronological snapshot). Durations are sanitized (NaN/inf/
  negative stored as 0) and a null scope name records as empty. Cost is one
  lock + two clock reads per scope (~0.5 µs in the sandbox; the clock reads
  dominate) — a diagnostic instrument, never wrap inner loops in it. First
  production consumer: `RuntimeLoop::tick` records one `runtime.tick`
  sample per tick. Samples are process-global by design (no per-thread
  breakdown) — the minimal shape that serves frame diagnosis.
- **`TextFormat`** — the one copy of the shared text rules (strict finite
  number parse, `%.6f` fixed format, line escaping, JSON string bodies).
  `trailingNumber` refuses `u32` overflow by returning 0 rather than
  wrapping onto a real entity index.
- **`Version`** — the single version literal; the release guard and a unit
  test keep CMake and the newest CHANGELOG entry identical to it.

Known lifetime limit, shared by `Logger` and `Profiler`: both are
function-local statics. Do not log or profile from the destructor of
another static object; it may already be gone.

## Layering rules

1. **Data flows down, queries flow up.** `Scene` entities are plain data
   (`EntityData`); `Physics`, `World`, and `View` read them and build
   their own runtime structures (physics bodies, character animations,
   render objects). Nothing writes back into another module's internals.
2. **World is the integrator.** `WorldEditor` owns the physics world,
   character animation state, AI, and rules, and exposes one snapshot
   surface (`squadPosition`, `posedCharacterMesh`, `AnimDebugState`, …)
   that `View`/`Renderer` consume. Render code never reaches into
   physics or animation internals.
3. **Assets are content, not code paths.** Worlds reference assets by
   path (`meshfile`, `anim` clips); loaders in `Assets`/`Graphics`
   resolve them. Authoring scripts under `Tools/` generate content;
   the engine only loads it.
4. **No per-frame allocation in hot paths.** Job-system workers and
   animation/physics updates reuse buffers; the performance contract is
   documented in [Performance.md](Performance.md).

## Coordinate and facing conventions (load-bearing)

These are relied on by animation, physics, and rendering simultaneously;
changing any of them is a breaking change:

- Renderer yaw is right-handed `RotY`: model front **+Z** maps to world
  `(sin(yaw), cos(yaw))` in XZ, so facing a velocity vector is
  `atan2(vx, vz)`.
- A character's render root sits at `bodyPos.y - 0.5` (see
  `RenderSceneBuilder`); the world↔model anchor conversion
  `anchorWorld.y = bodyPos.y - 0.5 + anchorModel.y * scale.y` is used by
  foot lock, IK, and debug markers alike.
- Static physics colliders are created only for entities whose name
  starts with `Block_`, `Wall_`, or `Goal` (an explicit body component
  overrides the name rule). A rotated entity's collider is a
  conservative world-AABB bake of its rotation — never a true
  oriented box; see [Physics.md](Physics.md) and
  [Scene.md](Scene.md) §Transforms.

## Where things live

- Engine modules: `Engine/<Module>/` (`include/kimia/` + `src/`)
- Games and manifests: `Games/` (`street_iran.kgame`, `street_iran_full/`)
- Worlds: `Worlds/*.kimia`
- Characters/clips: `assets/characters/`
- Tools (C++): `Tools/src/` (bench, CLI, KGL/KTests frontends);
  authoring scripts: `Tools/*.py`
- Tests: `Tests/src/` (one file per subsystem) — see [Testing.md](Testing.md)
- Third-party code: `ThirdParty/` (stb, dr_libs, ufbx) — vendored, not
  project documentation territory.
