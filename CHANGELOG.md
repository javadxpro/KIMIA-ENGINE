# Changelog

> **خلاصه:** این فایل از نو شروع شده است. تاریخچهٔ کامل نسخه‌های قبلی
> (حدود ۲۴۵۳ خط) در تاریخچهٔ git موجود است و این‌جا فقط تغییرات از
> ریست اسناد به بعد ثبت می‌شوند تا changelog دوباره قابل اعتماد و
> خوانا بماند.

This changelog was restarted during the documentation reset. The full
pre-reset history (2,453 lines) remains in git history
(`git show <pre-reset-commit>:CHANGELOG.md`).

## نسخهٔ 0.44.0 — Stage 48: slope/step physics + foot-lock touchdown (2026-11)

- Character slope/step physics: walkable planes up to 60 degrees
  (`kCharacterMaxSlopeCos = 0.5`), 0.5 m ground snap, unified plane
  support queries; steep faces block, curbs/steps snap up. Six new
  physics tests (`physics_character` 13/13, `physics` 264/264).
- Foot lock captures plants at true touchdown only (sole at floor,
  relative forward speed < 0.30 m/s) instead of at 40 mm band entry —
  on run/sprint clips the band opens ~0.6 m before the plant, which
  saturated the offset clamp and read ~1 m/s of slide. Steady-state
  planted-foot slide: walk 0.016, run 0.176, sprint 0.013 m/s
  (was 0.084 / 0.950 / 0.976); new regression test
  `kchar_runtime_sprint_plant`.
- Deferred deepest-point stride candidate: stride bookkeeping no
  longer depends on a caught touchdown during unsettled blends
  (`foot_ik_steps` passes, max stride 2.823 m on the stair drive).
- `foot_lock` settled-walk metric now counts engine-planted pairs
  only (0.027 m/s, n=276): the lock's contract. Authored in-band
  speed is unchanged behaviour (roll-in reach is not slide).
- Arm IK wired to World: caller-set world hand targets
  (`setArmIkTarget` / `clearArmIkTarget`) solved on the arm chains with
  smooth engagement ramps and reach clamping, debug state and overlay
  markers; regression test `kchar_runtime_arm_ik` (reach error 0.015 m,
  unreachable targets clamp, release decays to zero). Also fixed the IK
  debug capture reading knee/elbow positions (and flexion) from skin
  matrices, whose origins are displacements from bind rather than joint
  positions; they now come from world matrices.
- Bench band metric `world_run_skill06_rungait_settled_mean` reads
  2.520 m/s (was 1.574) because the band now also counts the
  airborne roll-in reach; `walkgait` improved 1.239 to 0.967.
  A predictive approach-plant guidance prototype was measured and
  rejected (bench-neutral, added complexity).

- Stage 49 (no feature expansion; correctness only): rotated entity
  colliders now bake a conservative world AABB from the entity rotation
  (`half'_i = sum_j |R_ij| * half_j`) at `rebuildPhysics` — previously
  rotation was ignored, so a yaw-90 wall could be walked through along
  its visual span while blocking an empty lane beside it. Goal posts/
  crossbar centres rotate with the entity; `rotateEntity` and
  `setEntityRotation` rebuild physics like scale edits. Identity
  rotation bakes the previous half extents exactly. Regression test
  `kchar_runtime_rotated_collider`.
- Stage 49: `groundBelow` probe falls through filtered hits (slope /
  `IkIgnore`) up to 0.10 m below the first filtered hit, jumping clear
  under an ignored box, so a thin ignored skin over real ground reports
  the footing beneath it; a thick ignored slab still reports none
  (phase-47 semantics preserved). Regression test
  `world_ground_probe_fallthrough`; new high-fall anti-tunnel tests
  `physics_character_high_fall_onto_slope_never_tunnels` and
  `..._onto_thin_box_never_tunnels` (`physics_character` 15/15).
- Stage 49 Web/CI gate decision: keep archived (option B). The
  `.disabled` workflows are the owner's 0.30 decision (free-plan
  quota; local `Tools/run_tests.sh` is the reference gate). The
  `linux-gcc` job steps were reproduced locally verbatim and pass
  (1423/1423), so the gate is dormant by decision, not broken; the
  windows/macos/android/webgl jobs remain unverified in this sandbox.
- Full suite: 1423/1423 pass. Physics bench vs pre-fix baseline:
  pair/candidate counts identical in every scene; timings within
  run-to-run noise (no structural regression).

- Stage 50 (documentation only, no engine changes): synchronized the
  documentation set with the real stage-48/49 implementation and
  repaired the release gate. An architecture alignment audit on the
  stage-49 HEAD (`21cf14f`, report in
  `Documentation/stand up/2026-11-15-architecture-alignment-audit.md`)
  found the documented local gate red on stale docs while the C++
  suite was green: README lacked the current-version line and
  GettingStarted's Linux section never mentioned the `linux-deb`
  preset, `cpack`, `.deb`, `libsdl2-dev`, or `--desktop` — all real
  build paths, now documented as they exist. Test counts refreshed
  (1412 → 1423, stage 47 → 49); Physics now records stage-48 character
  slope support (walkable to 60°, 0.5 m snap) instead of the stale
  "tilted planes ignored" limit; Scene/Animation/WorldEditor record
  the conservative rotated-AABB bake (explicitly not a true OBB),
  probe fall-through, true-touchdown foot lock, and arm-IK wiring;
  dormant-but-tested surfaces (Physics mesh experiment,
  `AnimQuality` dial, Assistant, Pool-less World skinning, idle
  `Profiler`) are labeled as such instead of presented as active.
  Guard: `Tools/check_release_versions.py` 46/46 (was 40/46).

- Branding removed: the `Branding/` folder (intro film + logo, 4.5 MB)
  and its wiring are gone — the web viewer's `/intro.mp4` + `/logo.png`
  routes, `setIntro`/`loadIntroFrom`, the splash screen, the
  `--branding`/`--no-intro` flags, embedded-asset packing and release
  packaging of the film, and the six intro tests. The desktop entry no
  longer ships a logo file or passes `--no-intro`; the version guard
  now asserts branding flags stay out of Exec. Repo audit after the
  removal: 1599 tracked files, 48.8 MB — largest were the `assets/ifs`
  textures (~15 MB incl. mobile duplicates), vendored three.js in
  `Tools/map-studio`, FBX animation clips, and the `WorkshopTrials`
  backup snapshots. Those snapshots were then cut to a single one
  (the newest, `architecture-sandbox/iteration-4/backup`): 42 backup
  trees and ~9.9 MB deleted, experiment tools/reports/assets kept —
  the repo is now 1335 tracked files, 38.9 MB.

- Stage 56: Core foundation audit + hardening, from production use.
  Profiler samples were a bare shared vector — the audit bench reproduced
  data races under ThreadSanitizer plus unbounded growth. Storage is now
  a mutex-guarded bounded ring (65536 samples, chronological snapshots),
  durations are sanitized (NaN/inf/negative stored as 0), a null scope
  name records as empty, and `RuntimeLoop::tick` records one
  `runtime.tick` sample per tick (Profiler's first production consumer).
  Logger: a throwing sink can no longer escape into engine code, and a
  minimum-level filter drops messages before the sink (default passes
  all). `FixedTimeStep::advance` gained `advanceWhile`'s overflow-sum
  guard (a huge backlog left by a throwing callback is preserved, not
  turned into inf discarded seconds); cumulative drift was measured
  absent (10^7 frames of 1/60 s at a 1/120 s step: exactly 2*10^7 steps).
  `TextFormat::trailingNumber` refuses u32 overflow (returns 0) instead
  of wrapping onto a real entity index. JobSystem was audited and left
  unchanged: the bounded FIFO pool measured sufficient for its real
  workloads (skinning/culling — ~765 ns/job sustained, parallelFor 1.94x
  on 2 cores at µs-scale items), so no work-stealing scheduler was added.
  Also fixes two pre-existing defects found by the stage's sanitizer
  validation (both present at the previous HEAD, neither in Core): a
  sanitize-build break (Bc7 BitReader sign conversion) and a
  stack-use-after-scope in the KCHAR/KANIM text parser — four
  `string_view`s bound to a temporary `std::string` that died at the
  semicolon; they now view the token directly. Both sanitizer gates
  then stop at a further pre-existing heap-buffer-overflow in the
  software rasteriser's `rasterizeObject` (index bounds vs positions,
  reached by the LOD-selection test) — left for a Renderer stage, since
  the right fix belongs to mesh validation shared by all consumers.
  (The sanitize builds previously did not compile at all, so none of
  this was visible.) The Core-filtered TSan runs are clean: profiler,
  logger, fixed_step, jobs_, runtime_loop, text_format tests pass with
  zero race reports. Eight new tests; gate 1444/1444, guard 46/46.

- Duplicate sweep: byte-identical code helpers that had been copied
  between files are now single definitions — `clampToByte` (was in
  EdgeSmooth/FrameGeneration/ImagePipeline/TextureUpscale) and
  `mipLevelBytes` (was `levelBytes` in Astc/Bc7/Bc1/Etc2) live in
  `Image.h`; `shapeOk` became `Image::hasValidShape()`; local
  `finiteVec` copies were replaced by the existing
  `isFinite(Vec3)` in `kimia/Vec.h`. One byte-identical trial copy
  was also removed: `WorkshopTrials/stage4/rig/walk_existing.fbx`
  (an unneeded copy of `assets/animations/pleyer move/walk.fbx`;
  the stage4 REPORT now says so). Other byte-identical files in
  WorkshopTrials are cited trial evidence (REPORTs name their
  logs/render sets) and stay. Gate 1436/1436, guard 46/46.

- Stage 55: incremental physics synchronization (hybrid). Every
  localized world edit used to clear and re-create the entire physics
  world (~23 ms at ~5000 entities, sandbox) — including edits made
  DURING play, which silently dropped every squad character but the
  primary player because `rebuildPhysics()` clears characters and only
  kickoff paths re-spawn them. `PhysicsWorld` gains `removeBox` (exact
  inverse of the stage-54 grid registration, oversized side list
  included; ids are never reused, so remaining boxes keep
  rebuild-relative order). `WorldEditor` records per-entity body ids
  and `IkIgnore` handles at rebuild time, and localized mutators
  (transform/rotate/scale, drag, nudge, body component, duplicate,
  rename, delete, create, blueprint stamp, Logic spawn/destroy)
  remove-and-rebuild just that entity's bodies. Bulk paths
  (create/load/stage switch/undo, kickoff, lobby) and the
  derived-state entities (Ball rest placement, goal flags) still take
  full rebuilds. Measured at ~5000 entities: `setEntityTransform`
  22.9 ms/op → ~0.001 ms/op (size-independent), `deleteEntity`
  18.9 ms → ~0.06 ms typical, `createObject("block")` 20.7 ms →
  ~0.8–1.5 ms (the remainder is the pre-existing `Scene::find`
  name-miss index rebuild, unrelated to physics). Regression tests:
  `physics_remove_box_unregisters_grid_and_oversized_boxes`,
  `world_localized_*` (counts/ground truth through moves, resizes,
  renames, duplicates, deletes, body components;
  incremental-vs-fresh-load probe equivalence; play-mode character
  preservation). Full gate 1442/1442, version guard 46/46, KTests
  31/0/1.

- Stage 54: spatial acceleration for world queries. The two per-foot
  ground probes every animated character casts each frame were linear
  in the whole world twice over: `PhysicsWorld::raycast` slab-tested
  every static box (358 us/ray at 5000 boxes, sandbox), and
  `WorldEditor::groundBelow` then walked every entity looking for
  `IkIgnore` volumes (1.85 ms/probe at 5000 entities — 44 foot probes
  of a football match would have cost ~81 ms of frame). Static boxes
  are now indexed in a uniform 4 m XZ grid inside PhysicsWorld
  (oversized boxes keep a brute-force side list), and raycast evaluates
  candidates in ascending id order so its answers are bit-identical to
  the old scan, tie-breaking included; groundBelow's IkIgnore filter
  scans a list baked by rebuildPhysics at exactly the points the
  colliders are baked. Measured after: 3.4 us/ray and 3.6 us/probe
  (~100x / ~520x) with identical hit counts. Regression tests:
  `physics_raycast_grid_*` (equivalence vs an independent reference
  walk over 4000 rays, clear()/oversized.) and
  `world_ground_probe_ikignore_cache_follows_mutators`.

- Stage 53: Direct3D 11 backend raised to the GL scene contract. The
  Windows desktop backend shaded with a plain Lambert term and dropped
  most of the material/light contract on the floor — metallic/roughness
  PBR, clearcoat/sheen/subsurface, emissive, alpha blending (transparent
  objects drew opaque with depth writes), all local point lights, fog,
  shadows and the exposure -> ACES -> sRGB display pipeline were ignored,
  so the same scene looked different (and wrong) on `--desktop` than in
  the browser/software paths. The HLSL now mirrors the GLSL phong shader
  and Pbr.h line for line (Cook-Torrance, cine noise/wetness/normal
  detail, wind sway, 3x3 PCF shadow map with a dedicated depth pass,
  opaque-then-translucent far-to-near draw order with explicit blend and
  depth states), fed by a factored-out, unit-tested constant packer
  (D3D11FrameConstants.h) with a `setShadowEnabled` toggle matching the
  GL renderer. Validated by cross-compiling the backend with the strict
  project warnings against mingw-w64 D3D11 headers and compiling the
  HLSL with glslang; it was not executed on Windows hardware here.
  Regression tests: `d3d11_*` (5 tests).

- Stage 52: native desktop audio output. The engine could decode and
  synthesize sound (WAV/MP3/OGG/FLAC via `AudioBuffer`) but had no
  playback path on the host machine — every cue went to the WebViewer
  server and out through a browser, so a `--desktop` session was
  silent. New `kimia::AudioOut` (Platform, SDL2 queue backend with a
  silent null fallback when SDL2/a device is unavailable) plays
  decoded `AudioBuffer`s through a pure, unit-tested conversion core
  (`convertForDevice`: linear resample + channel remap to the device
  format) with a named-cue registry mirroring the web server's
  `registerSound`/`playSound`. `Engine` owns and opens the sink
  (best-effort; failure never blocks startup), and the world editor
  app feeds it the same cues it sends browsers: the procedural bank
  (now exposed as buffers via `gameplaySoundBuffers()`, one synthesis
  list for both sinks), IFS pack mixes, and file-backed component
  sounds. Regression tests: `audio_out_*` (7 tests, incl. silent
  degradation without a device).

## Stage 47 — Advanced IK & Locomotion (2026-11)

- Foot orientation in the two-bone solver (surface-normal alignment
  about the solved end point, position preserved).
- Smoothed travel/facing pole vectors (anti-snap knees).
- Pelvis roll+pitch tilt toward the support line; animation-side
  step-up/down detection (no Physics changes).
- Gait completion: Start, Turn-in-place, Backward states with
  hysteresis and clip fallback chains.
- Per-gait stride-warp profiles (Walk/Run/Sprint clamps + settle times).
- Motion warp: moving targets (constant-velocity prediction, ball
  prediction for strikes) and a clamped yaw component.
- Inertialization in all quality profiles with per-profile bone budgets
  (Low 24 / Medium 48 / High unlimited), group-weight ordered.
- Material-filtered footing probes: slope filter (`normal.y < 0.45`
  rejected) and `IkIgnore` entity exclusion; `addGroundSlope` API for
  tilted animation footing planes.
- Completed `AnimDebugState` (normals, knees, poles, flexion,
  penetration, pelvis tilt, step events, measured stride lengths,
  root-motion trail) + editor markers.
- Full suite: 1412/1412 pass (1407 + 5 new tests). Benchmarks vs the
  stage-46 baseline within noise; scripted-drive metrics bit-identical.
  Details: `Documentation/Animation.md`, `Documentation/Physics.md`.

## Documentation reset (2026-11)

- Removed the accumulated documentation set (65 files in
  `Documentation/` plus root/scattered project docs, ~11.5k lines in
  `Documentation/` alone) and rewrote it from scratch as a consolidated,
  bilingual set (Persian summary + English body) grounded in the current
  code: 14 documents in `Documentation/` plus root `README.md` /
  `CHANGELOG.md`. Vendored docs (`ThirdParty/`, `Web/vendor/`, the
  Vazirmatn font pack) and historical archives (`WorkshopTrials/`,
  `Backups/`) were left untouched. All removed material remains
  recoverable from git history.
- Organized `Documentation/` into permanent reference documents (kept
  current in place) and `Documentation/stand up/` for time-bound
  reports/snapshots; the Roadmap moved there.
