# KIMIA Engine — Architecture Alignment Audit

> Baseline: branch `arena/7b3064db-kimia-engine`, HEAD `21cf14f`
> (Stage 49). Engine version **0.44.0** (unchanged by this audit).
> This is an inspection report. No source code was modified.

## 0. Baseline verification (actually executed during this audit)

| Item | Result |
|---|---|
| Branch / HEAD | `arena/7b3064db-kimia-engine` @ `21cf14f` — Stage 49 changes present (`rotatedBoxHalf` ×8 sites, `kFallThroughCap` in `Engine/World/src/World.cpp`) |
| Working tree | Clean except pre-existing untracked `images/`, `assets-ifs/`, `image-search/` (not engine sources) |
| Engine version | `0.44.0` — `Engine/Core/include/kimia/Version.h`, `CMakeLists.txt` project version, newest CHANGELOG heading all agree |
| Full C++ suite | **1423/1423 passed** — rebuilt incrementally and executed during this audit on HEAD `21cf14f` (1 external-pack SKIP reported, not counted) |
| Reference gate `Tools/run_tests.sh` | **RED at the KTests stage** — see Finding H1. Proven by direct execution of `Tools/check_release_versions.py` (exit 1, 40/46) plus the suite definition expecting exit 0. A full `KTests` re-run was started, timed out at 120 s in this sandbox, and terminated; the conclusion rests on the script's own exit code, not on the aborted run |
| Benches executed this audit | `kimia_bench_physics`, `kimia_bench_anim`, `kimia_bench_frame` (rebuilt against current HEAD). Sandbox caveat: 2 shared cores, no GL context (`gl: no`), so absolute times are this machine's, not shipping-hardware numbers |
| CI | Archived `.disabled` workflows per the owner's 0.30 decision (Stage 49 decision B stands; this audit does not revisit it) |

Codebase scale: 19 engine modules, ~112,700 lines of C++ under
`Engine/Examples/Tests`, 79 test files / 1423 tests, 18 shipped worlds,
7 CMake configure presets (linux release/deb/sanitizers/tsan, windows
pc release/debug, webgl-release).

---

## A. Current architecture (as built, not as wished)

KIMIA is a layered C++17 engine. Foundation (`Core`, `Math`) → data
(`Scene`, `Profile`) → simulation/content (`Physics`, `Assets`,
`Graphics`) → integration (`World`) → presentation (`View`,
`Renderer`, `Platform`) → shells (`App`, `Runtime`) and side modules
(`Net`, `KGL`, `KNG`, `Assistant`, `Golf`, `Raytracer`). Games/tools
sit on top; nothing in the engine modules depends on `Examples/`.

Ownership in one paragraph: **`WorldEditor` (World module) is the
integrator and owns almost all runtime state** — the `Scene`
(`std::map<handle, EntityData>`, never-renumbered 1-based handles),
the `PhysicsWorld`, the `AssetManager`, per-character animation
state, AI/rules/particles. Everything else *borrows* through narrow
snapshot APIs (`squadPosition`, `posedCharacterMesh`,
`cratePosition`, `AnimDebugState`, …). `View` assemblies a per-frame
`RenderScene` (raw `const MeshData*` / `const Image*` into
AssetManager node-stable storage) and `Renderer` backends draw it;
the example app orchestrates GL capture, D3D11 native display, the
software rasteriser, and audio cues.

Conventions that are actually enforced in code (not just docs):

- **Units/axes:** metres, right-handed, Y-up everywhere. Enforced at
  import boundaries: FBX loads with
  `ufbx_axes_right_handed_y_up` + `target_unit_meters = 1.0` +
  `MODIFY_GEOMETRY`; KCHAR/KANIM require `units/handedness/upaxis`
  headers and convert at load.
- **Math:** `f64` everywhere, `Mat4` column-major (`at(col,row)`),
  GL upload `uniformMatrix4fv(..., transpose=GL_FALSE)` over the
  same storage. Facing is `atan2(vx, vz)` (model front +Z).
- **Time:** two-level fixed step — `RuntimeLoop` ticks the editor at
  60 Hz; `PhysicsWorld::advance` accumulates into fixed 1/120 s
  substeps. Online play uses a 60 Hz lockstep ledger with a state
  hash per tick, so determinism is verified, not assumed.
- **Identity:** entity handles are issued once and never reused
  (the id *is* the generation); names are the editor's working key
  (duplicates allowed, `find` returns the lowest live handle).
- **Serialization:** `.kimia` scenes are versioned (writer emits the
  oldest version that can express the content, readers refuse newer
  files); `WorldIO` extension lines live in the same file.
  `.kimiaprofile` v1, KCHAR/KANIM v1, KWG bundles and the KNG
  package format follow the same refuse-newer discipline.

## B. Dependency map

Include-graph between modules (verified by scan; **no cycles**):

```
Core, Math                      (foundations; Math -> Core)
Scene, Physics, Profile, Net, Runtime -> Core (+Math)
Assets        -> Core, Graphics        (texture/image stages)
Graphics      -> Core, Math            (skeleton/animator/codecs)
Platform      -> Core, Graphics*       (*Window.h includes Image.h — see M1)
World         -> Assets, Core, Graphics, Math, Net, Physics, Profile, Scene
View          -> Assets, Core, Graphics, Math, Platform, Renderer, World
Renderer      -> Core, Graphics, Math (+ optional Jobs at runtime)
App           -> Core, Platform, Renderer (+ Runtime via CMake)
KGL           -> Core, World           (WorldIO.h only)
KNG           -> Core, KGL             (format split: format half -> Core only)
Raytracer     -> Assets, Core, Graphics, Math, World
Assistant, Golf -> leaf/game modules, no engine-internal dependents worth noting
```

CMake `PUBLIC` links match the include graph. Notable deliberate
splits: `kimia_kng_format` (Core-only) vs `kimia_kng_build`
(KGL-pulling); `kimia_jobs` as a separate optional target.

Main runtime data flows:

1. **Frame:** `InputState` (Platform) → `routeEditorInput` (View) →
   `WorldEditor::update` → `PhysicsWorld::advance` (1/120 substeps) →
   triggers/arena/rules → `updateAi` → gait → character animation
   (reads post-physics bodies; foot IK probes `groundBelow` once per
   foot and reuses it for support/IK/pelvis/debug).
2. **Render:** `RenderSceneBuilder` (View) reads World snapshot APIs
   + AssetManager → `RenderScene` → backend chosen by the app shell
   (D3D11 native window / GL capture for web / software fallback).
3. **Content:** FBX/OBJ/KCHAR/KANIM files → `AssetPipeline` /
   `CharacterFormats` → `SkinnedAsset`/`MeshAsset` in the
   AssetManager's node-stable caches → World animation, View
   builder, and the renderer's pointer-keyed GPU cache.
4. **Editor:** browser → WebViewer HTTP server (`App`, own threads)
   → `studio::handleApi` (`World`) under the app-level coarse
   `editorMutex` shared with the frame loop. Transport in App,
   decisions in World.
5. **Jobs:** `JobSystem` is opt-in — `nullptr` means serial. Skinning
   and software-quality paths accept a pool pointer; the only
   production instantiation is the example app's software-culling
   pool (4 workers). Engine simulation/animation never spawns
   threads.

## C. Alignment assessment per subsystem

| Subsystem | Condition / integration | Confirmed inconsistencies | Perf (measured where noted) | Tests |
|---|---|---|---|---|
| **Core** | Small, clean. `FixedTimeStep`, `JobSystem`, `Logger`, `Profiler` all unit-tested | `Logger` has ~1 production call site; `Profiler`/`ScopedProfile` have **zero** (see L2) | n/a | CoreTests 11 + JobSystemTests 11 |
| **Math** | `f64`, column-major, single convention end-to-end incl. GL upload | none found | n/a | MathTests 28 |
| **Scene** | Data model + IO v5; never-reused handles; version-refusing reader; rotation round-trips byte-identical (tested) | Name/component dual semantics (by design, see M3) | Name index with rebuild counter; O(log n) handles | SceneTests 27 + SceneFileTests 19 |
| **Assets** | AssetManager node-stable caches + texture revisions; FBX/KCHAR/KANIM converge on `SkinnedAsset`; transactional loaders | Two error idioms in one module (`optional`+error& vs `nullptr`+`lastError()`) — L3 | Parse-once cache verified by bench counters (1029 requests / 10 loads) | ~90 across Assets/Char/Texture files |
| **Graphics** | Skeleton/Animator/skinning/motion-matching/codecs; out-param buffer reuse | none structural | Skinning dominates anim cost: 522 µs serial vs 538 µs pooled on a 2616-vert mesh (pool correctly gated by size); pose eval 0.35 µs; animator frame 0.89 µs | Skeleton 31, codecs ~60, MotionMatching 3, image ~21 |
| **Physics** | Fixed 1/120, sweep broadphase (49.8× pair reduction @100 bodies), character controller with slope/step rules | Mesh-experiment stack (~2,700 lines) has **zero production callers** and no doc mention — M2 | Sweep: 0.42 ms/step @100 bodies, 15.2 @1000, 44.9 @1000-pitch (sandbox) | PhysicsTests 262 (largest single file) |
| **World** | The integrator: scene+physics+anim+AI+rules+Studio backend. Update order is fixed and animation consumes post-physics state | God-object concentration (World.cpp 5,305 lines; module 18.3k lines = 16% of engine) — M5. `setAnimQuality` has no production caller — M2 | Character frame cost dominated by skinning (above); physics advance is minor at shipped scene sizes | ~448 in World* + StudioTests 82 |
| **View** | Frame assembly, input routing (3-layer input is coherent), camera, gameplay sound bank | Material fields are hand-copied EntityData→RenderObject (6 cine fields + aggregate) — fan-out cost L6; poses built in a fresh local then moved into the cache map — L5 | Scene build 0.06 ms/frame (bench_frame, sandbox); world+camera 1.01 ms | ViewTests 31 + InputTests 9 + PickingTests 8 |
| **Renderer** | One `RenderScene` contract, three backends (GL, D3D11, software CPU) | Shader logic implemented 3× (GLSL/HLSL/CPU); pixel tests cover software only — M4. `setMat4` heap-allocates per uniform — L4 | Software raster dominates headless frame (79% of 115 ms sandbox frame); GPU paths unmeasurable here | RendererTests 24 + quality/LOD/culling files |
| **Platform** | SDL window/input; graceful headless degradation | **Layering inversion:** `Window.h` includes Graphics' `Image.h`; CMake links `kimia_platform PUBLIC kimia_assets` — M1 | n/a | InputTests; window paths need a display (untestable headless) |
| **Runtime** | 98-line fixed-step pacer + stats; used by web & editor apps | Double accumulator with PhysicsWorld (harmless at 60→120 Hz) — L7 | n/a | RuntimeTests 5 |
| **App** | Engine shell (init order window→D3D11→GL→EGL→server, reverse shutdown), WebViewer HTTP server, embedded assets | Audio decode exists in-engine but audible playback is browser-cue-based; no native audio device path in the engine (by current design) | Server threads + coarse editor lock (documented, deadlock-aware) | WebTests 32 |
| **Profile** | `GameProfile` = per-game tuning data (.kimiaprofile v1); 3 shipped profiles | Quality *tiers* live elsewhere (World AnimQuality, renderer request structs, 9 env vars in the example) — M2/M3 family | n/a | ProfileTests 18 |
| **Net** | Clock-driven `poll(now)` core, MQTT/TCP, lockstep ledger w/ hash chain | none found; thread-free library (broker/lobby tools own their threads) | n/a | Mqtt 12 + Lobby 10 + NetSession 16 + NetMatch 5 |
| **KGL / KNG** | Manifest language + test runner; package format split into Core-only format half | `kimia_kgl PUBLIC -> kimia_world` drags the whole World graph into manifest-tool consumers (only `WorldIO.h` is used) — L8 | n/a | KngTests 28 + KwgTests 14; KGL suite = the gate (see H1) |
| **Assistant** | Dormant-by-design tiny transformer, strict KAI1 loader, deterministic | **Zero app callers** — tested but unwired — M2 | Zero cost while idle (by design) | AssistantTests 6 |
| **Golf** | Game module on Scene/Physics APIs; own app target | none found | n/a | GolfTests 16 + WorldGolfTests 14 |
| **Raytracer** | Offline path-tracer CLI over World/View scenes | none found | n/a | RaytracerTests 10 |
| **Memory** | No allocator subsystem; RAII + node-stable containers + out-param reuse + capacity-kept scratch | Renderer pointer caches vs `AssetManager::clear()` lifetime contract is currently safe **only because nothing calls clear/invalidate in production** (verified by grep) — Low/theoretical | Bench RSS ~9 MB end-to-end (anim bench) | via integration tests |
| **Serialization** | `.kimia` v1–v5 (oldest-capable writer, refuse-newer reader), profile v1, KCHAR/KANIM v1, KWG, KNG | none found; rotation persistence included and tested | n/a | SceneFileTests 19 + CharacterFormatTests 28 |
| **Build/Test** | CMake presets for 5 platform configs; `-Werror` via per-target gate; sanitizer presets; custom `kimia_tests` runner (reports all failures); KTests/KGL suite runner | **Reference gate red (H1)**; stale test counts in 3 docs | Full suite ~5 min on this 2-core sandbox | 1423 tests / 79 files |

Distribution of the 1423 tests: World ~448, Physics 262, Assets/
Character ~263, Renderer/View ~138, Core/Math ~55, Scene 46, Net 43,
KNG/KGL 42, Graphics/Animation ~54 (plus character-format suites),
other ~72. Integration-style tests (scripted drives with A/B
protocols, Studio HTTP API, lockstep sessions) are the house style —
isolated-component-only testing is not the norm here.

## D. Problem classification

**Critical: none confirmed.** No incorrect-behavior, crash, or
corruption defect was reproduced during this audit. The full suite
(1423/1423) and all three benches ran clean on HEAD.

**High (1):**

- **H1 — The documented reference gate is red while the engine is
  green.** `Tools/run_tests.sh` → KTests → `Tests/engine.kgltest`
  runs `Tools/check_release_versions.py --quiet` expecting exit 0.
  The script exits **1 (40/46)** at HEAD: README lacks the
  `نسخهٔ فعلی موتور: **\`0.44.0\`` front-page line, and
  `Documentation/GettingStarted.md`'s Linux section never mentions
  `linux-deb`, `cpack`, `.deb`, `libsdl2-dev`, `--desktop` (the
  presets themselves all pass). Root cause: the documentation reset
  (`0fea57a`) rewrote README/GettingStarted without those tokens;
  recent stages verified via the `kimia_tests` binary directly, so
  the break was invisible. Confirmed by direct execution (and
  identical 40/46 on the pre-Stage-49 tree — pre-existing, not a
  Stage 49 regression). Engine behaviour is unaffected; gate
  integrity is.

**Medium (5):**

- **M1 — Platform layering inversion (confirmed).** `Window.h`
  includes `kimia/Image.h` (Graphics) and CMake gives
  `kimia_platform PUBLIC kimia_assets`. A foundation module pulls
  Assets+Graphics (+transitively ufbx/stb) into every consumer.
  Works today; violates the documented layering direction.
- **M2 — Implemented-but-unwired subsystems (confirmed).**
  (a) Physics mesh-experiment stack + `prepareSceneMeshBody`:
  tested in isolation, zero production callers, undocumented in
  `Documentation/`. (b) `World::setAnimQuality`: API + tests exist,
  no production setter — shipped apps always run the Medium
  default, yet `Performance.md` presents quality tiers as the cost
  dial. (c) `Assistant`: dormant inference module with zero app
  callers. Not defects — maintenance surface without an integration
  path or a label saying so.
- **M3 — Stringly-typed semantic seams (confirmed pattern, no
  current defect).** Gameplay meaning is repeatedly keyed on entity
  *names*: `Block_/Wall_/Goal` prefixes → colliders, `IkIgnore`
  substring → footing exclusion, `Team1Slot` prefix → tinting,
  `Lamp*Head` → point lights, `Fan*/NetGoal*` → FX-driven
  transforms. Components/tags override names where authored
  (precedence is consistent and tested), but the name channel is
  load-bearing and invisible to the type system. Both Stage 49
  defects lived in exactly this seam family (transform↔physics
  sync); those instances are fixed and regression-locked.
- **M4 — Renderer backend parity risk (structural).** One
  `RenderScene` contract, three independent implementations
  (GLSL in `Shaders.cpp`, HLSL in `D3D11Renderer.cpp`, CPU in
  `SoftwareRenderer.cpp`). Pixel-exact tests exist only for the
  software backend; GL tests self-skip without a context; D3D11 is
  untestable in this environment. The example app already special-
  cases features per path (e.g. cine disables the GL capture).
  Parity drift is a when-not-if maintenance risk, not a current
  observed divergence.
- **M5 — World god-object concentration (by design, accepted
  risk).** `WorldEditor` owns physics, animation, AI, rules, HUD
  and the Studio HTTP backend; `World.cpp` alone is 5,305 lines.
  The transform→physics sync contract is maintained by discipline
  (~30 `rebuildPhysics()` call sites vs ~28 direct transform writes
  sampled). Heavily tested (448 tests) and documented as the
  integrator — but every cross-cutting change lands here.

**Low (8):**

- **L1 — Doc count drift.** README / Testing.md / GettingStarted.md
  still claim "stage 47 — 1412 tests" (actual: stage 49, 1423).
  (Fixed together with H1.)
- **L2 — Unused diagnostics surface.** `Profiler` has zero call
  sites and `Logger` ~1, both unit-tested; `Performance.md` claims
  the Profiler "hooks the frame loop" — it does not.
- **L3 — Error-idiom mix.** `optional<T>`+error&, `bool`+error&,
  `nullptr`+`lastError()`, and status enums coexist; consistent
  within modules, different across them.
- **L4 — Per-uniform allocation.** `Shader::setMat4` builds a
  `std::vector<GLfloat>(16)` per call (per object ×2 + shadow pass
  per frame) and `inverseTranspose()` is recomputed per object.
  Confirmed by inspection; cost unmeasured (small, likely minor).
- **L5 — Builder pose allocation pattern.** `RenderSceneBuilder`
  poses into a fresh local `MeshData` then move-assigns into its
  cache map each frame (vector growth allocs per character per
  frame), instead of posing directly into the map slot. Confirmed
  pattern; cost unmeasured.
- **L6 — Material fan-out.** One material property touches
  `EntityData` + SceneIO + `RenderObject` + builder copies + three
  backends. Works and is tested (CineTests); purely a change-cost
  note.
- **L7 — Double fixed-step accumulation.** RuntimeLoop (60 Hz) over
  PhysicsWorld (120 Hz accumulator) is redundant but harmless and
  the physics accumulator is needed for direct-API determinism.
- **L8 — `kimia_kgl` public link pulls all of World** for one
  header (`WorldIO.h`); the KNG format/build split shows the
  ventilated pattern already exists elsewhere.

**No Action (working as designed, leave alone):** Scene
identity/versioning; the metres/RH/Y-up import-boundary
conversions; the RuntimeLoop→PhysicsWorld determinism stack and
the lockstep ledger; component-over-name precedence; AssetManager
node-stable caches + revision-keyed textures; the
Studio-over-WebViewer transport split with its coarse lock
(including the documented prior deadlock and its fix); software
renderer pixel-exact tests; KNG format/build target split;
`kMaxPointLights` single-source budget; `-Werror` discipline
(zero TODO/FIXME in Engine).

## E. Minimal correction roadmap

Only H1 requires correction. Everything else is optional hygiene;
nothing below should start without a demonstrated requirement.

| # | What is wrong | Smallest correction | Affected systems | Perf impact | Regression test |
|---|---|---|---|---|---|
| **R1 (do first)** | Reference gate red (H1+L1): README missing version line; GettingStarted Linux section missing packaging tokens; stale 1412/stage-47 counts in 3 docs | **Doc-only:** add `نسخهٔ فعلی موتور: **\`0.44.0\`` to README front page; add the five tokens (linux-deb/cpack/.deb/libsdl2-dev/--desktop) to GettingStarted's Linux section; refresh counts to 1423/stage 49 | README, GettingStarted, Testing docs; gate scripts untouched | none | `check_release_versions.py` must reach 46/46 exit 0; then one full `bash Tools/run_tests.sh` green run |
| R2 | Dormant subsystems unlabeled (M2) | Doc-only: mark mesh experiment experimental/unwired in Physics.md; note Assistant dormant + AnimQuality unwired in Architecture.md. Do **not** wire them without a requirement | Docs only | none | n/a (docs) |
| R3 | Platform→Image inversion (M1) | Replace `Window::setIcon(const Image&)`-style dependency with a raw RGBA span struct in Platform; drop `kimia_assets` from platform's public links | Platform, its callers in App/Examples | none (link-graph only) | Existing builds + WebTests/InputTests; full suite |
| R4 | Per-frame alloc patterns (L4, L5) | `setMat4`: stack array instead of vector. Builder: pose directly into the `posedMeshes_` slot. **Only bundled with a future perf pass, measured before/after** with bench_anim/bench_frame | Renderer, View | small positive if measured | RendererTests (pixel-exact), ViewTests, bench comparison |
| R5 | Profiler doc overclaim (L2) | Reword one sentence in Performance.md (or wire `ScopedProfile` at 2–3 frame-loop seams if wanted) | Docs | none | n/a |

Explicitly **not** recommended: removing the mesh experiment,
Assistant, or AnimQuality (tested code; cost is maintenance, and
removal would be speculative); redesigning the World integrator;
unifying error idioms engine-wide; touching CI (owner decision);
any new subsystem.

Smallest useful *future* tests (only if a correction stage opens):
(1) a table-driven contract test asserting every public World
transform mutator leaves physics in sync — cheap insurance for the
M3/M5 seam class; (2) keep running the full `run_tests.sh` gate
(incl. KTests) instead of only the binary — that is what R1
restores.

## Final recommendation

**The engine is aligned and coherent.** Its load-bearing
conventions (units/axes, fixed-step determinism, scene identity
and versioning, component-over-name precedence, cache lifetime
contracts, the coarse-lock editor boundary) are consistent across
Core→World→View→Renderer and are locked by 1423 tests plus three
bench tools. All findings above are documentation/gate hygiene,
layering smells, or labeled-by-absence dormant code — none is a
runtime correctness defect.

- **Ready for integration corrections?** Yes — but only one is
  necessary: **R1** (doc-only gate repair). It should be done
  first because every future stage's "green gate" claim depends
  on it.
- **Address first:** R1. Then optionally R2 (labels), R3
  (Platform link cleanup) when next touching those files.
- **Leave untouched:** the determinism stack, Scene/serialization
  design, AssetManager cache contracts, software-renderer pixel
  tests, KNG split, the archived CI setup, and all dormant-but-
  tested modules (mesh experiment, Assistant, AnimQuality) until
  a real requirement calls for them.
- **Is further development necessary?** No. Against the engine's
  demonstrated requirements, KIMIA satisfies them; the honest
  next step is a doc-only gate repair, then stop expanding.
  Capabilities without a demonstrated requirement — wired or not —
  should stay unwired.
