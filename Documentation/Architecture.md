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
