# KCHAR/KANIM Animation Fidelity & Runtime Performance (Stage 45)

Stage 45 is an engineering pass on the stage-43/44 native character path
(`.kchar` + `.kanim`): authored root motion, runtime foot locking, a real
facing-convention fix found by measurement, deformation work on the shipped
footballer, and measured performance work on parsing/skinmesh/animation
sampling. Baseline for every comparison is commit `fc5a0aa` (stage 44),
frozen in `build/bench45/baseline_fc5a0aa.txt` before any stage-45 change.

Hard constraints held throughout: FBX workflow and existing KCHAR/KANIM
files keep working (full suite green, below); no new asset format, editor,
modelling tool, IK system or animation state machine; foot-lock claims are
backed by on/off A/B measurement in the live world, not by the mere
existence of `FootContactMesh` (still unused by the runtime).

## 1. Root motion: authored, extracted, stripped, rate-matched

**Authored travel.** The footballer generator's gait builder was rewritten
so stance is a constant-speed thigh sweep, swing uses smoothstep with shin
bend, and hip height is solved from the planted-sole condition
(`bob_comp` residual is a few mm). The exported clips now carry real root
travel in their Hips tracks: walk 1.212 m over 0.8 s (1.515 m/s), run
2.727 m over 0.58 s (4.701 m/s), kick a 0.15 m peak lunge (0.070 m net).

**Extraction.** `assets::measureRootMotion(clip, skeleton)` returns
displacement, average/peak horizontal speed, vertical bob range and
whether a looping clip ends displaced (`loopingTravel`). Guarded by
`character_root_motion_extraction_measures_shipped_gaits`.

**Validator awareness.** Foot-slide is now measured root-relative (a
travelling clip's slide is not its own translation), and a monotonic
horizontal root track is no longer reported as a loop-seam error (only the
vertical must close). Treadmill numbers after the rewrite, vs stage-44
in-place clips:

| clip | slide max | slide mean | root travel | seam |
|---|---|---|---|---|
| walk (44) | 1.802 m/s | 1.228 m/s | 0 | 0.000 |
| walk (45) | 1.425 m/s | 0.832 m/s | 1.212 m | 0.000 |
| run (44) | 4.560 m/s | 4.348 m/s | 0 | 0.000 |
| run (45) | 2.659 m/s | 1.897 m/s | 2.727 m | 0.000 |

**No double-apply.** `Animator::RootMotionMode::StripHorizontal` pins the
root's local XZ to rest per-state at sample time (before any cross-fade, so
strip↔apply transitions slide instead of popping; vertical bob and
rotation untouched). World gait (locomotion) bindings strip — the physics
body already provides the displacement — while action bindings keep
authored travel. Guarded by `kchar_animator_root_strip_pins_travel`.

**Rate matching.** A gait-binding with extracted travel plays at
`clamp(achievedSpeed / clipRootSpeed, 0.35, 1.60)` (existing clamp band);
in-place clips and the whole FBX path keep the legacy run-fraction
heuristic byte-identical. `rootSpeed` is owned by the gait path only, so a
finished action cannot poison the next gait rate.

## 2. Facing convention bug (found by measurement, fixed)

While validating rate matching, per-frame instrumentation showed an AI
walker at yaw ≈ π moving +Z world: velocity·facing = **−0.93** (walking
backwards). Root cause: both heading sites used `atan2(vx, -vz)`. Under
the renderer's right-handed RotY, model front +Z maps to world
`(sin yaw, cos yaw)`, so facing the velocity takes `atan2(vx, vz)`; the old
form faces the Z-mirror of the velocity for every heading (correct only
for pure ±X motion). With mirrored facing, gait sweep runs against body
travel whenever |vz| > |vx|, which poisons both slide and any foot lock.

Fix: `atan2(vx, vz)` at both sites (`squadFacing`, player heading) with the
convention documented in code. FBX safety: the loader targets
`ufbx_axes_right_handed_y_up` = {right +X, up +Y, front +Z}, i.e. FBX
characters arrive front-+Z like the native rig, so the fix is correct for
both paths; a hypothetical −Z-authored FBX was already mirrored-wrong
before and is unchanged in kind. Regression guard:
`kchar_runtime_foot_lock_settled_walk` asserts velocity·facing > 0.8 on
≥90% of moving samples (measured 1158/1159). Full suite stays green.

## 3. Foot lock (kanim locomotion only)

Design (in `World::updateFootLock`, offset applied to the root in
`posedCharacterMesh`):

- At gait bind, contact windows are derived from the clip itself: each
  foot's sole anchor (lowest dominant-weight bind vertex of the Foot bone,
  the same material point the validator/bench track) is skinned over 96
  cycle samples; contact = within 40 mm of its cycle minimum — the
  validator's band rule. (The foot *bone origin* was tried first and
  rejected by measurement: on this rig it sits mid-shin and its height
  varies ~5 cm per stride, so a 45 mm band "plants" the swinging foot too
  and drags the root metres behind the body.)
- During a window the anchor's world XZ at strike is planted; each frame
  the root is translated by the gain-smoothed error (attack 35 ms, release
  60 ms — no snapping at strike or toe-off). Errors are clamped to
  `kFootLockMaxError` = 0.40 m (partial correction, never a snap-to-zero).
- Safeguards: lock releases during Animator cross-fades (windows belong to
  the incoming clip; a plant captured mid-blend anchors to a travelling
  foot), on teleports (>0.5 m or >0.6 rad in one frame, e.g. formation
  resets), during actions (decay only), and across gait rebinds a stale
  offset fades over 90 ms instead of popping.
- Scope: armed only for kanim locomotion bindings. FBX/in-place clips are
  untouched. This is root-translation compensation, not IK: the planted
  foot is exact, the body sways by the (small, rate-matched) error.

**A/B measurement** (same deterministic world trajectories — poses do not
feed physics — lock on vs ablated off, facing fix in both):

| settled metric (≥18 frames on clip) | lock off | lock on |
|---|---|---|
| walk sole slide mean | 0.551 m/s | **0.199 m/s** |
| run sole slide mean | 2.629 m/s | **1.207 m/s** |

Overall world means (720-frame phases, skill 0.6 run / 0.2 walk):
run 2.696 → 2.459 m/s (p95 15.0 → 12.2), walk 0.920 → 0.808 m/s
(p95 2.28 vs baseline 2.25), idle ≈ 0.03 m/s both. The bench-protocol
regression test asserts the walk figure directly (0.199 m/s, n=451).
Remaining run slide is match chaos (sprint turns/accel at skill 0.6),
not steady-state stride error.

## 4. Deformation (footballer v3)

Generator v3: wider blend bands (hip 0.70–1.12, waist 0.98–1.22, elbow
0.92–1.24, shoulder 1.22–1.54, knee 0.32–0.64), 15 mm fine rings, an 8 mm
minimum ring-gap filter (5 mm sliver edges at the hip crease were turning
weight gradients into stretch), and 3×0.25 triangle-adjacency weight
smoothing. Result: 2616 verts (2468 blended), validator-clean.

| kick strike | v2 (44) | v3 (45) |
|---|---|---|
| max stretch | 1.421× | **1.303×** |
| mean stretch | — | 0.996× |
| joint separation max / mean | — | 0.029 m / 0.017 m (556 pairs) |

Mid-pose stretch: idle 1.098, walk 1.171, run 1.228, kick 1.230.

## 5. Performance (baseline `fc5a0aa` → stage 45)

Tool: `kimia_bench_anim` (new), warm-up inside every stage. Caveat: the
sandbox host runs unrelated orphaned servers (~14 processes), so absolute
numbers wobble run-to-run; treat small deltas as noise and only the large
parser/animator effects as signal.

| stage | baseline | final | note |
|---|---|---|---|
| parse_kchar | 23832 µs/op | 6427 µs/op | span tokenizer + `from_chars` + single-allocation read; quietest run 5447 µs (~4×) |
| load_kchar_total | 22794 µs/op | 7726 µs/op | quietest run 6371 µs |
| construct_skinned | 30.0 µs/op | 38.2 µs/op | noise; unchanged path |
| animator frame (gait blends) | 1.987 µs | 0.826 µs | bone-map/retarget cache in `Animator::prepareState` (~2.4×) |
| skinmesh walk (serial) | 403.9 µs/op | ~376–520 µs/op | noise-bound; micro-opts (affine intrinsics, rigid fast-path, fused validation) are bit-identical |
| skinmesh jobs pool | — | = serial | **0.000 m max diff** (bit-identical); parallel dispatch loses below 16k verts — `kParallelMinVertices` raised 1024 → 16384 on measurement (2080-vert mesh: pool slower than serial) |

Deliberate non-change: `std::from_chars` rejects hex-float tokens that
`strtod` tolerated; they are not part of the format and are now rejected
cleanly instead of being silently consumed.

Memory (`VmRSS` from the bench process): 2012 kB at start, 5640 kB after
timed stages, 8856 kB at end (world loaded). No new persistent caches
beyond the Animator bone-map (per bound clip) and per-character lock state
(a few dozen bytes + contact windows).

## 6. Tests & renders

New tests: `character_root_motion_extraction_measures_shipped_gaits`,
`kchar_animator_root_strip_pins_travel`,
`kchar_runtime_foot_lock_settled_walk` (includes the facing guard).
Suites: kchar 10/10, character 41/41, animation 18/18, skeleton 8/8.
**Full suite: 1395/1395 passed** (1392 baseline + 3 new), 5 SKIP for absent
external packs (unchanged).

Renders: `images/kchar-kick-v3.jpg` (kick, same framing as stage-44 v2),
`images/kchar-walk-v3.jpg` (mid-stride walking, demo world).

## 7. Known limits (honest list)

- Foot lock is root-translation compensation: during hard turns/accel the
  error clamp (0.4 m) intentionally under-corrects rather than dragging
  the body; sprint-phase slide therefore remains (1.21 m/s settled mean in
  chaotic match play, vs 0.20 m/s walking).
- Lock arms only for kanim locomotion with named Foot bones and a usable
  sole anchor; FBX/in-place characters keep legacy behaviour exactly.
- Treadmill run clip slide (mean 1.897 m/s at authored rate) is an
  authoring residual (strike/off band edges); runtime lock covers it in
  world space, the validator measures the raw clip.
- Skinning/pose timings on this mesh are at the noise floor of the shared
  sandbox; no speedup is claimed there beyond the measured parallel
  threshold correction.
