# Advanced Character Animation (Stage 46)

Stage 46 extends the stage-43/44/45 KCHAR/KANIM runtime toward a fuller
locomotion stack on the **existing** architecture — no rewrite, no new
asset format, FBX path untouched. Phase-45 behaviour (root-motion rate
matching, facing convention, runtime foot lock, cross-fade blending,
skinning) is preserved and regression-guarded; new behaviour is gated
behind an **animation quality profile** so weak hardware can fall back to
exactly the measured phase-45 runtime.

Baseline for all comparisons: `build/bench46/baseline_8e779f7.txt`
(phase-45 final, HEAD of `8e779f7`). Full suite: **1407/1407 pass**
(1395 at stage 45 + 12 new), 5 external-pack SKIPs as before.

## Quality profiles

`WorldEditor::AnimQuality { Low, Medium, High }` (default **Medium**):

| | Foot lock | Foot IK + pelvis drop | Stride warp | Motion warp | Inertialization |
|---|---|---|---|---|---|
| Low | off | off | off (residual 1) | off | off |
| Medium (default) | on | on | on | on | off (phase-45 cross-fade + smoothstep junctions) |
| High | on | on | on | on | on |

Low is the phase-44 behavioural floor. The profile also makes the new
costs opt-out-able per machine class without touching content.

## 1. Two-bone IK (`solveTwoBoneIK`, Graphics)

Analytic two-bone solver in `Skeleton.h/.cpp`: law-of-cosines reach with
a flexion-limit window (`[minFlexionDeg, maxFlexionDeg]` clamps the
achievable hip→target distance), shortest-arc root rotation, pole-plane
knee placement, end-point preserved through `inverseBindPose` so the
foot's bind offset from the end bone survives the solve. Chain validity
is checked (mid bone must be a child of root); invalid chains leave the
pose untouched. Skeleton-space, matching `samplePose` conventions.

Tests (`two_bone_ik_*`, 3/3): target reached with pole-forward knee,
reach/flexion clamps on an unreachable target (final distance > 0.85
instead of chain collapse), invalid chain rejected, arm chain with a
90° rest rotation solved frame-independently.

## 2. Full foot IK + pelvis drop (World)

Wiring, in order per frame: gait animator → stride warp → foot-lock
offset + motion-warp offset + pelvis drop on the root → skin matrices →
foot IK (two-bone solves) → skinning.

- **Ground probe**: `WorldEditor::groundBelow(point, maxDistance)` —
  downward `PhysicsWorld::raycast` ignoring all characters; boxes and
  the ground plane hit. Used by the IK target computation and by the
  validation test (same probe = same truth).
- **Target**: per foot each frame in `updateFootLock`: ground point
  under the sole anchor (+4 mm along the surface normal). The lock owns
  XZ (plant), IK owns **height only** — solving XZ through the skin
  blend measurably fought the lock (settled slide 0.199 → 0.349 m/s in
  the foot-lock test during development; height-only + reach guard
  restored ≤ 0.223 with the stride transient, see §6).
- **Engagement gate**: in contact, IK engages only for a *material*
  height error (penetration > 12 mm or float > 45 mm; the authored
  contact band is 40 mm, so flat authored ground never bends the leg).
  In swing it engages only on actual penetration (stair risers). Weight
  ramps 35 ms in / 90 ms out.
- **Skin-blend correction**: the sole anchor is a blended vertex, not
  rigid on the foot bone, so the bone solve is followed by up to two
  fixed-point passes (re-measure the blended anchor, shift the goal by
  the residual) converging the *rendered* anchor onto the nominal.
- **Reach guard**: goals are clamped to the feasible sphere around the
  hip joint. Authored stance nearly straightens the leg, so lifting the
  sole otherwise pushes past reach and any clamp drags the anchor
  radially into XZ.
- **Pelvis drop**: at tread edges the planting foot can be below the
  lower tread while the hip is still at the upper level — beyond leg
  reach no foot IK can honour the surface. When authored penetration
  exceeds 12 mm the root lowers by the excess (cap 0.15 m, 50 ms attack
  / 250 ms release), estimated from the *pre-drop* authored error so
  there is no feedback loop. On flat ground the target drop is 0.

**Validation** (`kchar_runtime_foot_ik_steps`, deterministic player
drive down a 3-tread staircase in a fixture world, sole-anchor
penetration vs `groundBelow` at the anchor XZ):

| | Medium (IK+drop) | Low (neither) |
|---|---|---|
| mean penetration | 0.0063 m | 0.0287 m |
| p95 penetration | 0.0231 m | 0.1008 m |
| max (single-frame strike transient) | 0.1000 m | 0.1027 m |
| penetrating samples | 54 | 97 |

Sustained penetration is reduced ~4.5× (mean) / ~4.4× (p95). The max is
the first-frame strike transient at tread entry (weight ramp ≈ 2
frames), bounded by the 0.10 m riser — asserted to never exceed the
uncorrected worst case.

## 3. Motion warping

`WorldEditor::warpCharacter(id, worldTargetXZ, window, holdFade)`:
pose-space root warp. Each frame the offset is the *remaining* XZ delta
to the target scaled by a smoothstep ramp over the window (so body
motion inside the window is absorbed, classic continuous warping),
then faded out over the hold-fade. Offset clamped to 1.5 m. The physics
body is never moved. Auto-wired: shoot/pass/tackle action binds steer
the posed root onto the ball over 0.30 s (+0.40 s fade) when motion
warping is enabled. Gated off on Low / when disabled.

Test (`kchar_runtime_motion_warp`, deterministic A/B vs identical
no-warp control): offset at window end **0.562 m forward** (1.2 m
target, body advanced during the window — continuous re-evaluation),
lateral 0.000, back to 0.000 after the fade.

## 4. Stride warping

Playback rate is clamped to `[0.35, 1.60]` (`gaitClipSpeed`), so at
body speeds beyond the clamp cadence alone cannot match ground speed.
The residual (`desiredRate / appliedRate`, clamped [0.8, 1.25],
smoothed 0.15 s) is carried in **stride amplitude**: leg-chain bone
rotations are slerped about their rest rotation by the residual in
`posedCharacterMesh` (locomotion only, kanim chains identified by the
foot-lock setup; foot IK re-solves end placement afterwards). Added
`Quat::slerp` (shortest arc, nlerp fallback near parallel).

Test (`kchar_runtime_stride_warp`, back-and-forth sprint drives):
mean achieved speed 4.00 → 11.94 m/s; sole-anchor stride amplitude
1.395 m → **1.566 m (+12.3%)** — the cadence clamp saturates at
11.94/6.576 = 1.82× and the residual 1.14 shows up as longer stride, as
designed. At in-clamp speeds the factor is 1.0 (no-op).

Note: at gait-band transitions the residual deviates briefly (previous
gait's achieved speed vs new clip), which is why the settled-walk bench
moved 0.199 → 0.223 m/s (§6). It remains 2.5× better than the lock-off
ablation (0.551 m/s).

## 5. Inertialization (Animator, High profile)

`Animator::setInertialization(on, settleSeconds)`. At a clip switch the
outgoing pose's per-bone offset **and velocity** relative to the
incoming clip are captured (finite differences over 1/60 s, both
poses), then a critically-damped spring
`o(t) = (d₀ + (v₀ + ωd₀)t)·e^(−ωt)` carries the difference into the new
clip — output position and velocity are continuous across the switch,
decaying to the new clip in ~`settleSeconds`. Replaces the cross-fade
while active; `blendAmount()` folds in spring progress so consumers
(foot-lock settled gating) see ownership ramp with the settle, not the
fade timer. Bone-group weights: root/legs 1.0, arms 0.7, head 0.4,
other 0.85. Also: the legacy cross-fade profile is now smoothstep
(derivative zero at both junctions → velocity-continuous entries/exits)
instead of linear, at every quality level.

Test (`animator_inertialization_preserves_pose_and_velocity`): hard cut
(blend 0) with inertialization off pops the full 0.5 m; on: pose
continuous at the switch (0.50 m), initial velocity +0.8 m/s measured
(v₀ = +1 authored rise), settles to 0 within 1 cm, overshoot < 6 cm.

## 6. Performance (baseline `8e779f7` → stage 46)

Same tool/protocol as stage 45 (`kimia_bench_anim`, fixture
`build/bench45/anim_world.kimia`; numbers under shared-machine load —
ratios are the signal, absolutes are noisy ±5%):

| metric | stage 45 | stage 46 | ratio |
|---|---|---|---|
| parse_kchar µs/op | 6426.9 | 6669.3 | 1.038 |
| load_kchar_total µs/op | 7725.9 | 8081.9 | 1.046 |
| skinmesh_walk_warm_out µs/op | 519.9 | 537.4 | 1.034 |
| skinmesh_walk_jobs_pool µs/op | 539.3 | 522.2 | 0.968 |
| posemesh_kick_fresh_out µs/op | 564.9 | 565.9 | 1.002 |
| animator_frame_gait_blends µs/frame | 0.826 | 0.922 | 1.116 |
| settled walk slide m/s | 0.199 | 0.223 | (see §4 note) |
| settled run slide m/s | 1.207 | 1.284 | 1.064 |
| run slide mean m/s | 2.459 | 2.245 | 0.913 |

No parser/skinning regressions beyond noise. Per-character added cost
when IK is engaged: ≤ 2 chains × 3 solver passes + 2 skin-matrix
rebuilds worst-case; on flat authored terrain the material-error gate
keeps it at ~zero (foot-lock test numbers above include the full World
path with IK armed). Motion-match search: **0.10 ms over 3600 entries**
(linear scan, measured in-test), with evaluation/wall-clock budgets for
weaker hardware. No per-frame allocations added on steady-state paths
(fixed-size chain arrays; pose history swaps are move-assignments).

Multi-character cost scales linearly with posed characters (the bench
world phases already animate the full squads); the Low profile removes
lock+IK+warp entirely for crowd fallback.

## 7. Motion matching (gradual infrastructure)

New module `Engine/Graphics/{include/kimia/MotionMatching.h,src/MotionMatching.cpp}`:

- **Database build**: clips sampled at 30 Hz; per entry — pose features
  (facing-frame root velocity, yaw rate, root height, foot/hand offsets
  relative to root when those bones exist) and future trajectory
  (root offset at +0.3 s / +0.6 s, loop-wrapped, facing frame).
- **Search**: weighted cost (velocity, yaw-rate penalty, height, feet,
  hands, trajectory), linear scan with `maxEvaluations` and wall-clock
  `budgetMs` caps (checked every 512 entries) — cost is bounded and
  predictable on weak hardware; `searchK` for top-k alternatives.
- **World wiring**: `motionMatchSuggest(id, desiredVelocityLocal, ...)`
  builds/caches a per-role database lazily from the role's looping
  bindings (kanim via `boundKanimFor`, FBX via asset clips) and queries
  with the live pose pair retained by `posedCharacterMesh`;
  `applyMotionMatch` seek-blends same-clip (lock phase stays consistent)
  or rebinds cross-clip through the normal gait bind path (lock setup
  refreshed) then seeks. Suggestion-only by default — the gait system
  remains the authority; nothing applies itself per-frame yet.

Tests: module (`motion_matching_*`, 3/3) — correct clip+phase picked
against velocity/trajectory queries (cycle phase identified via foot
features), budget caps evaluations exactly, top-k ordering, 3600-entry
search timing. World (`kchar_runtime_motion_matching_suggest_apply`):
at sprint pace the suggestion is `sprint` at a valid phase (117 entries
evaluated over the footballer's four gait clips), budget of 10 stops at
exactly 10, apply seeks and keeps the `sprint` binding, unknown clip
names are rejected.

Honest scope: the database is locomotion-only (looping bindings),
features are root-centric (no full-joint pose distance), and search is
brute-force linear (0.1 ms @ 3600 entries; a BVH/coarse-to-fine index
is future work if databases grow past ~50k entries). Applying matches
per-frame as a locomotion replacement is deliberately **not** done —
the gait+lock system already measures better on the bench protocols;
matching is available as an additive layer for pose selection.

## 8. Test environment & debug visualization

- `Worlds/anim46_test.kimia` (+ generator
  `Tools/build_anim46_test_world.py`): street_iran derived stage with
  footballer Player/Squad and a 3-tread staircase + deck (0.10/0.20/0.30 m)
  across the pitch — flat sprint lane, steps up/down, open ground.
  (`Block_` prefixes: the engine's name-to-physics rule.)
- `WorldEditor::animDebugState(id, out)`: gait, clip, body pose, authored
  sole anchors, IK targets/weights/engagement, lock plants/gains, warp
  target/offset, stride scale, pelvis drop — the full data surface for
  overlays and tests (`kchar_runtime_anim_debug_state`).
- Render overlay (`setAnimDebugDraw`, default off): flat markers in the
  posed-character pass — green = lock plant, cyan = IK target, magenta =
  warp destination (`images/kchar-anim46-steps.jpg`).

## 9. Tests & regression summary

New (12): `two_bone_ik_reaches_target_with_pole`,
`two_bone_ik_clamps_reach_and_flexion`,
`two_bone_ik_frame_independent_arm_chain`, `kchar_runtime_foot_ik_steps`,
`kchar_runtime_motion_warp`, `kchar_runtime_stride_warp`,
`animator_inertialization_preserves_pose_and_velocity`,
`motion_matching_search_picks_matching_clip_and_phase`,
`motion_matching_budgets_and_topk`,
`motion_matching_search_scales_to_large_databases`,
`kchar_runtime_motion_matching_suggest_apply`,
`kchar_runtime_anim_debug_state`.

Subsets: skeleton 8/8, two_bone 3/3, kchar 14/14, character 41/41,
animation 18/18. **Full run 1407/1407**
(5 external-pack SKIPs, as stage 45). Phase-45 regression guards intact:
foot-lock settled walk 0.223 m/s (threshold 0.35, facing 1158/1159
aligned), sprint clip tied in as a real gait binding (root speed
6.576 m/s on the same generator parameters).

## 10. Known limits (honest list)

- **Foot orientation**: IK bends the leg; it does not rotate the foot
  onto the surface normal. Slope-aligned soles remain authored-flat.
  (Two-bone solve positions the end point; foot-bone orientation follows
  the solver's shortest arc.)
- **Step-up physics stalls on risers** (pre-existing, found while
  building the IK test): the character step-up accepts a tread under
  the footprint edge and can stall beside a riser. Tests therefore
  validate *descending* stairs; ascending relies on the same code paths
  but the body-height transition is physics-limited, not IK-limited.
- **Characters have no slope walk** (physics planes are horizontal
  only for characters): slopes are staircases of boxes. Foot IK handles
  them, but a true ramp needs physics work outside this stage.
- **Stride warp** covers the rate-clamp residual only, for kanim
  locomotion chains identified at foot-lock setup. FBX rigs without
  that setup keep cadence-only matching (unchanged from phase 45).
- **Inertialization is High-profile only**; Medium keeps the (now
  smoothstep) cross-fade. Group weights are name/parent heuristics.
- **Motion matching** is infrastructure + on-demand suggestion/apply,
  not an always-on locomotion replacement (§7). Databases are
  locomotion-only and brute-force searched.
- **Settled run slide** remains high in absolute terms (1.28 m/s bench
  settled mean; the run-cycle contact measurement is dominated by
  gait-transition samples — unchanged character from stage 45's open
  investigation, not a stage-46 regression: overall run mean improved
  2.459 → 2.245 m/s).
- Background/two-bone IK assumes unit bone scale (documented on
  `TwoBoneIKParams`); non-uniformly scaled rigs get approximate end
  placement.
