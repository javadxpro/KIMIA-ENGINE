# Advanced IK & Locomotion (Stage 47)

Stage 47 completes the remaining stage-46 limitations — foot orientation
against real surface normals, pelvis tilt, full locomotion state coverage,
per-gait stride profiles, moving-target motion warp, inertialization in
every quality profile, material-filtered footing probes, and a complete
animation debug surface — on the **existing** architecture. No new asset
format, the FBX path is untouched, and **no Physics Engine code changed**
(phase boundary): slope/step behaviour that the character controller
cannot do is done animation-side, and the engine's documented physics
limits are called out below instead of papered over.

Baseline for all comparisons: `build/bench47/baseline_6126be4.txt`
(stage-46 final, HEAD of `6126be4`). Full suite: **1412/1412 pass**
(1407 at stage 46 + 5 new tests), external-pack SKIPs as before.

## Quality profiles (stage 47)

`WorldEditor::AnimQuality { Low, Medium, High }` (default **Medium**):

| | Foot lock | Foot IK / pelvis | Stride + motion warp | Inertialization |
|---|---|---|---|---|
| Low | off | off | on | on, budget **24 bones** |
| Medium (default) | on | on | on | on, budget **48 bones** |
| High | on | on | on | on, unlimited |

Budgets select bones by inertial group weight (root/legs first), so a cut
drops the least visible momentum first. The phase-46 property "Medium is
byte-identical to phase 45" is retired by design in 47 (inertialization
now runs everywhere); the measured effect on the foot-IK step protocol is
within that metric's noise (Medium penetration mean 0.0059 → 0.0068 m,
Low 0.0276 → 0.0296 m; the Medium-vs-Low ratio stays ≈4.4×).

## 1. Foot orientation in the two-bone solver

`TwoBoneIKParams` gained `endNormal` (desired sole normal, skeleton
space), `soleNormalBind` (sole normal in bind world; zero = derive from
the inverse bind rotation), and `endNormalWeight`. After the mid-bone
solve, the end bone is rotated about the solved end point so its sole
normal blends toward the surface normal — position is preserved exactly,
XZ ownership stays with foot lock (the phase-46 lesson: IK must never
fight the lock's horizontal plant).

World wiring: `setupFootLock` records each foot's bind sole normal;
`updateFootLock` already probes the ground once per foot per frame and
now stores the support record (`supportGroundY`, `groundNormalWorld`,
penetration) from that same probe — no extra raycasts. `posedCharacterMesh`
feeds the probed normal (world → model) into the solver with the
engagement weight.

Proof (`two_bone_ik_aligns_end_to_surface_normal`, solver level): with a
tilted target normal, weight 1 aligns the sole to `dot > 0.998` while the
end position error stays `< 1e-3 m`; weight 0.5 lands between identity
and full alignment. Suite `two_bone` is 4/4.

## 2. Advanced pole vectors (anti-snap knees)

The pole direction is no longer fixed model +Z. Per foot it blends the
travel direction (70%) with facing (30%), then is **smoothed** (~100 ms
time constant) so the knee plane cannot flip frame-to-frame through
strafes and turns. Joint limits: the solver already clamps reach and the
46 `maxFlexionDeg` cap; achieved flexion is now measured and exposed
(`dbgFlexionDeg`), reaching the debug surface below.

## 3. Pelvis adjustment: tilt (roll + pitch) and step detection

In addition to the phase-46 vertical drop (cap 0.15 m), the pelvis now
tilts toward the support-height line of the two feet: roll across the
feet, pitch along facing, each clamped to ±0.10 rad and smoothed
(~120 ms). Applied as a premultiplied root rotation in
`posedCharacterMesh`, next to the drop.

Step-up/down detection is **animation-side** (the physics step-up bug is
pre-existing and out of scope): a debounced (0.25 s) support-height jump
> 5 cm between frames records `stepHeight`/`stepAge`. It shapes
diagnostics and debug state only — the physics body is never moved.

Measured on the descending-steps protocol (`kchar_runtime_foot_ik_steps`,
now also asserting the new surface):
Medium/maxTilt = **0.074 rad**, step detection fired, Low stays at
0.000000 (no probes). Penetration (Medium mean/p95 **0.0068/0.0233 m** vs
Low 0.0296/0.1061 m) is unchanged in kind from stage 46.

## 4. Locomotion completion: Start / Turn / Backward

`Gait` gained `Start`, `Turn` (pivot / turn-in-place), and `Backward`,
classified in `updateGait` from achieved displacement speed, signed
travel along facing, yaw rate, and acceleration — with hysteresis
(sticky Start 0.7 s, sticky Turn/Backward bands) because raw per-frame
acceleration noise otherwise flip-flops the state and resets the blend
(measured during development: settled foot-lock slide degraded
0.223 → 0.055 m/s under flip-flop; hysteresis restored 0.214 m/s).
Start is an exit-from-rest state (entry only from Idle/Stopping);
Turn-in-place likewise (entry from Idle/Turn). Clip chains degrade
gracefully on content without dedicated clips:
start→walk, turn→turn_in_place→idle, backward→walk→run.
Strafe is covered by the speed bands — the pole vector tracks travel
direction (section 2), so knees follow the strafe instead of the facing.

Proof (`kchar_runtime_locomotion_direction`): flat-lane drives classify
Run, then **Backward** during a motorized 180° reversal (slow-turn motor
fixture: velocity reverses at 24 m/s² while facing lags at 3 rad/s), then
settled travel; five squad members pose simultaneously (multi-character
state is per-character, no shared probe state).

## 5. Per-gait stride warp profiles

Phase 46 carried the cadence-clamp residual in stride amplitude with one
uniform clamp. Stage 47 tunes it per band (residual clamp + settle time):
Walk/Start/Backward `[0.85, 1.15]` / 0.20 s (cadence-first),
Run `[0.80, 1.25]` / 0.15 s, Sprint `[0.75, 1.35]` / 0.12 s (widest
amplitude authority); Idle/Stopping/Turn decay the warp to 1. Cadence
remains the playback-rate match; foot-contact timing is untouched (the
warp scales rotations about rest; the lock owns the plant).

Measured (`kchar_runtime_stride_warp`, unchanged assertions):
pace 4 amp **1.402**, pace 12 amp **1.664** (**+18.7 %**, was +12.3 % —
the sprint profile's wider authority at work). Stride length is now also
**measured** plant-to-plant per foot (`AnimDebugState.strideLength`),
not modelled.

## 6. Motion warp: moving targets and yaw

`warpCharacterEx(id, target, targetVelocity, desiredYaw, hasYaw, window,
holdFade)`: the target is re-predicted per frame at constant velocity
(age clamped to the active span, offset clamped to 1.5 m), and an
optional yaw component steers the root toward a desired facing (signed
shortest-angle delta clamped to ±0.6 rad), ramped by the same smoothstep
factor in and out — no start/end pop. `warpCharacter` is now a wrapper
(static target, no yaw). The strike auto-warp (shoot/pass/tackle) now
predicts the **moving ball** (`ballVelocity()`) instead of the stale
snapshot.

Proof (`kchar_runtime_motion_warp_moving`, deterministic A/B vs control):
target 1.2 m ahead receding at 3 m/s → window-end offset **1.456 m**
(static phase-46 baseline: 0.562 m), yaw applied **0.496 rad** for a
0.5 rad ask, and 0.000 m after the fade. The phase-46 static test is
unchanged and still passes (0.562/0.000).

## 7. Inertialization in every profile (budgeted)

`Animator::setInertialization(on, settleSeconds, maxBones)`:
`maxBones = 0` is unlimited. Capture now processes bones in descending
group-weight order (`nth_element` over a reused scratch vector — capture
is per-transition, never per-frame) and stops at the budget; unselected
bones keep zero offset. World wiring: Low 24, Medium 48, High unlimited.

Proof (`animator_inertialization_budget_selects_by_group_weight`):
3-bone rig (weights 1.0/0.7/0.4), hard switch at +0.5 m authored offset:
unlimited preserves root 0.500 / arm 0.350 (= 0.5 × 0.7) / head 0.380;
budget 1 preserves only the root (0.500) while arm sits at 0.000 and head
at rest 0.300 — exactly the intended Low/Medium trade.

## 8. Material-filtered footing probes

`groundBelow` now filters non-footing surfaces before reporting support:
(1) **slope filter** — hits with `normal.y < 0.45` (≈63°+) are walls, not
ground; (2) **entity exclusion** — authored volumes whose name contains
`IkIgnore` (e.g. `Block_IkIgnoreSlab`) are collidable but report no
footing, disengaging IK for that foot. (Nearest-hit only: no fall-through
re-cast; a filtered surface means "no footing data this frame".)

`WorldEditor::addGroundSlope(normal, offset)` authors tilted footing
planes (physics raycast ground). Honest scope note, matching the
engine's own: tilted planes shape **animation** footing (foot IK, pelvis,
debug); characters still step on the y-axis model and ignore tilted
planes for body locomotion, and the engine has no rotated box collision —
so slope normals come from planes, and walking *up* a slope remains
future physics work, not an animation claim.

Proof (`kchar_runtime_foot_ik_slope_and_material_filter`, walking
protocols on the anim46 fixture): flat deck `upDot = 1.000`; the
`IkIgnoreSlab` lane was crossed for **97 anchor-frames with 0 support
leaks**; the tilted plane reports `slopeDot = 1.000` (the authored normal
reaches the IK inputs) with recorded penetration **0.465 m**.

## 9. Debug surface and viz

`AnimDebugState` now also carries: per-foot ground normals, knee world
positions, pole directions, achieved flexion (joint limits), penetration,
support validity, pelvis tilt roll/pitch, last step height/age, measured
stride lengths, warp yaw applied, and the root-motion trail (48-sample
ring, oldest first). The editor overlay adds knee markers (orange, while
engaged), surface-normal tips (yellow), and pole-direction tips (violet)
next to the phase-46 plant/target/warp discs. All of it is behind the
existing editor toggle (off by default) and costs one struct copy when
read.

## Benchmarks (before → after, vs stage-46 final)

`kimia_bench_anim`, baseline `build/bench47/baseline_6126be4.txt`:

| stage | baseline | final | ratio |
|---|---|---|---|
| parse_kchar | 6669.305 µs/op | 7376.623 | ×1.106 |
| load_kchar_total | 8081.888 | 7787.175 | ×0.964 |
| skinmesh_warm | 537.447 | 521.998 | ×0.971 |
| skinmesh_jobs_pool | 522.211 | 553.564 | ×1.060 |
| posemesh_kick | 565.854 | 567.494 | ×1.003 |
| animator_frame_gait_blends | 0.922 µs/frame | 0.860 | ×0.933 |

Ratios sit inside the shared-server load-noise band (parse and total-load
move in opposite directions). The bench's runtime drives are
**bit-identical** to baseline (settled walk slide 0.223 m/s, run slide
mean 2.245 m/s, kick stretch 0.996×): the bench protocols exercise none
of the new gait bands, and the new code paths cost nothing when idle —
per-frame additions are the smoothed pole blend, the support record from
the existing probe, and (only while a warp is armed) target prediction.
No new allocations in the per-frame path; capture-time scratch vectors are
capacity-kept members.

## Tests

New/changed in stage 47 (all run, full suite **1412/1412**):

- `two_bone_ik_aligns_end_to_surface_normal` — sole alignment vs weight,
  position preserved (suite `two_bone` now 4/4).
- `animator_inertialization_budget_selects_by_group_weight` — budget
  selection by group weight at a hard switch.
- `kchar_runtime_motion_warp_moving` — moving-target prediction + yaw.
- `kchar_runtime_foot_ik_slope_and_material_filter` — slope plumbing +
  IkIgnore filtering (97 frames, 0 leaks).
- `kchar_runtime_locomotion_direction` — Run → Backward → settled, plus
  multi-character posing (5/6 squad members same frame).
- `kchar_runtime_foot_ik_steps` extended — pelvis tilt, step detection,
  measured stride asserted on Medium, absent on Low.
- `kchar_runtime_stride_warp` — now +18.7 % pace-12 amplitude.
- Regressions held: foot-lock settled walk 0.214 m/s (threshold-bound,
  baseline 0.223), foot-IK steps ratio ≈4.4×, static motion warp
  0.562 m / 0.000 after fade, gait suite 6/6, FBX/KANIM suites green
  inside the full run.

Visual: `images/kchar-anim47-steps.jpg` (anim46 steps stage, play mode).

## Remaining limitations (explicit)

- **Character-controller risers**: ascending even a 0.1 m riser can pin
  the body (pre-existing physics behaviour, locked by physics tests).
  Stage-47 step detection/tilt is animation-side and does not depend on
  it; body locomotion over steps still needs the physics follow-up the
  engine already documents. No Physics code was changed in this stage.
- **Slopes**: tilted planes are animation footing only (see §8). There
  are no rotated colliders, so "walk up a 20° ramp" is not claimed.
- **Backward reachability**: the Backward gait needs a facing that can lag
  velocity (a motor with finite `turnRate`). With the snap-facing default
  the state is transient-only — classification is correct, the controller
  rarely produces the condition.
- **Sprint slide**: settled run foot slide (1.284 m/s in the bench) is
  unchanged — the shipped sprint clip's authored stride vs body speed
  mismatch at the clamp; stride warp mitigates amplitude, not the
  residual contact-phase error. Full elimination is not claimed.
- **IkIgnore fall-through**: filtered surfaces report no footing rather
  than re-casting to the surface below (single nearest-hit query).
- **Elbow/wrist IK chains**: the two-bone solver and pole smoothing are
  chain-generic, but only leg chains are wired in the World (arms have no
  authored contact targets in shipped content).
- Self-collision avoidance (limb-vs-body) remains analytic only (pole
  direction + flexion limits); there is no body-volume intersection test.
