# Animation Runtime: Gait, Foot Lock/IK, Warping

> **خلاصه:** انیمیشن کاراکتر روی کلیپ‌های KANIM سوار است: ماشین حالت
> gait بر اساس سرعت واقعی انتخاب می‌کند، نرخ پخش با سرعت ریشهٔ کلیپ
> مچ می‌شود، تماس پا قفل می‌شود (Foot Lock)، سپس IK دو استخوانی و
> اصلاح لگن روی زمین واقعی می‌نشیند. Motion/Stride Warping،
> Inertialization و Motion Matching روی همین مسیر سوارند و با
> پروفایل کیفیت کنترل می‌شوند. مسیر FBX دست‌نخورده باقی مانده است.

Sections below describe the runtime as of stage 49: stage 47 added
foot orientation, pelvis tilt, locomotion completion, per-gait stride
profiles, moving motion warp, and budgeted inertialization; stage 48
added character slope support in Physics, true-touchdown foot-lock
capture, and arm-IK wiring (§Limits); stage 49 made the footing probe
fall through filtered hits (§Two-bone IK and foot IK). Earlier stages
(43–46) built the loaders, gait, foot lock, IK, warping,
inertialization, and motion matching this text consolidates.

## Clips, skeleton, animator (Graphics)

- `Skeleton`/`Bone` + `samplePose` evaluate clip tracks; optional
  retargeting maps FBX skeletons onto the target rig
  (`Animator::bindAction`, `retargetable` checks) — the FBX path is
  unchanged by stages 45–47.
- `Animator` owns cross-fades (smoothstep-juctioned; velocity-continuous
  at both ends) and, when enabled, inertialization (below). Action clips
  (shoot/pass/tackle/save/…) retire at their exact end and hand the body
  back to locomotion.
- Skinning: `computeSkinMatrices` folds a posed skeleton into per-bone
  matrices; `posedCharacterMesh` (World) produces the final skinned
  vertices, optionally through the job pool on large meshes.

## Gait state machine (World)

`updateGait` classifies each character from **achieved** displacement
speed (not requested velocity — a body pinned against a wall at full
input must not report "Run"):

| State | Entry signal |
|---|---|
| Idle | speed < 10 % of pace |
| Walk / Run / Sprint | speed bands (fractions of player pace) |
| Stopping | deceleration > `kGaitStopDecel` from above walk band |
| Start (47) | launch acceleration from Idle/Stopping; sticky 0.7 s |
| Turn (47) | yaw rate > 1.1 rad/s at low speed, from Idle; sticky band |
| Backward (47) | signed travel along facing < −15 % of pace; sticky band |

Hysteresis is load-bearing: raw per-frame acceleration noise otherwise
flip-flops states, resets blends every frame, and measurably degrades
foot-lock quality (settled slide 0.223 → 0.055 m/s during development;
hysteresis restored 0.214 m/s).

Clip resolution walks a fallback chain per state
(`start→walk`, `turn→turn_in_place→idle`, `backward→walk→run`,
`sprinting→run→walk`), so content without dedicated clips degrades
instead of freezing. Playback rate matches the clip's measured root
speed to achieved speed (`gaitClipSpeed`, clamped), so stride length
and ground speed agree; in-place clips keep the legacy pace-fraction
heuristic.

## Foot lock (XZ ownership)

During authored contact windows (from the clip itself), each sole
anchor's world XZ is planted: the root is translated by the lock offset
so the foot stays fixed while the body travels over it. Attack/release
gains (~35 ms / ~60 ms) avoid strike snaps. **Foot lock owns horizontal
placement in every later stage** — IK below is deliberately restricted
so it can never fight the plant.

Since stage 48 a plant is captured only at **true touchdown** — the
sole anchor reaches the contact surface *and* its forward relative
speed is < 0.30 m/s — not on entry into the 40 mm contact band. On
run/sprint clips the band opens well before the real plant, so band
entry used to capture ~0.6 m early, saturate the offset clamp, and
read ~1 m/s of slide in the planted foot (steady-state sprint slide
is now 0.013 m/s; §Limits).

## Two-bone IK and foot IK (height + orientation)

`Graphics::solveTwoBoneIK` is an analytic law-of-cosines solver with
reach clamping, a flexion cap (`maxFlexionDeg`, 150° in the World
wiring), pole-vector bending plane, and (stage 47) **foot orientation**:
after the mid-bone solve, the end bone rotates about the solved end
point so the sole blends toward the desired surface normal
(`endNormal`, `soleNormalBind`, `endNormalWeight`) — position preserved
exactly. Verified at solver level: full weight aligns the sole to
`dot > 0.998` with end-position error < 1e-3 m; half weight lands
between identity and full alignment. The pole direction is smoothed per
foot from travel direction (70 %) + facing (30 %), ~100 ms settle, so
knees track strafes/turns without plane flips.

`updateFootLock` probes the ground once per foot per frame
(`groundBelow`, anchor + 0.6 m, 1.6 m range) and records the support
(`supportGroundY`, `groundNormalWorld`, penetration) from that same
probe — no extra raycasts. Foot IK engages in contact only for a
*material* height error (penetration > 12 mm or float > 45 mm — inside
the generator's 40 mm contact band the lock already owns placement and
bending would only add reach-clamp ripple), and during swing only as
riser clearance. The target keeps the lock's XZ; only height and
orientation are IK's. A fixed-point pass (≤3 iterations) re-anchors the
blend so the skinned sole lands on the target.

**Material filtering (47, revised 49):** `groundBelow` rejects surfaces
with `normal.y < 0.45` (≈63° — walls, not footing) and any hit inside
an entity whose name contains `IkIgnore` (collidable, but no footing
data). Since stage 49 a filtered hit no longer ends the probe: the
cast resumes below it — jumping clear under the whole `IkIgnore` box —
capped at 0.10 m below the first filtered hit. A thin ignored skin
over real ground therefore reports the footing beneath it, while a
thick ignored slab still reports none (stage-47 semantics preserved;
locked by `world_ground_probe_fallthrough`).

## Pelvis and step handling

- **Pelvis drop (46):** authored penetration past 12 mm is usually
  beyond leg reach; the root lowers by the excess (cap 0.15 m; attack
  50 ms, release 250 ms) so the surface re-enters reach.
- **Pelvis tilt (47):** roll (across feet) and pitch (along facing)
  toward the support-height line of the two feet, clamped ±0.10 rad,
  ~120 ms smoothing, applied as a premultiplied root rotation.
- **Step detection (47, animation-side):** a debounced (0.25 s)
  support-height jump > 5 cm records `stepHeight`/`stepAge`. Purely
  diagnostic/shaping — the physics body is never moved (the physics
  riser-pinning limit is documented in [Physics.md](Physics.md)).

## Warping

- **Stride warp:** when the rate clamp cannot express body speed in
  cadence, the residual is carried in leg-chain rotation amplitude
  (scaled about rest; contact timing untouched). Stage-47 profiles:
  Walk/Start/Backward `[0.85,1.15]`/0.20 s, Run `[0.80,1.25]`/0.15 s,
  Sprint `[0.75,1.35]`/0.12 s; non-travel gaits decay to 1. Measured:
  pace-12 amplitude +18.7 % over pace 4 (was +12.3 %).
- **Motion warp:** root XZ (+ yaw since 47) offset toward a target,
  smoothstep-ramped in/out over window + hold-fade, offset clamped to
  1.5 m, yaw delta clamped ±0.6 rad. `warpCharacterEx` accepts a moving
  target (constant-velocity prediction from the query-time snapshot;
  age clamped to the active span). Strike actions auto-warp to the
  *predicted* ball position. Measured moving-target proof: window-end
  offset 1.456 m vs 0.562 m static baseline; yaw 0.496 rad for a 0.5 ask;
  0.000 after fade. The physics body is never moved by warping.

## Inertialization

On a clip switch the outgoing pose **and velocity** are captured per
bone (position + rotation springs, weight by bone group: root/legs 1.0,
other 0.85, arms 0.7, head 0.4) and decay critically-damped onto the new
clip (~0.18 s settle) instead of cross-fading — both pose and velocity
stay continuous. Stage 47 budgets it by quality profile: **Low 24,
Medium 48, High unlimited** bones, selected by group weight via
`nth_element` over a reused scratch (capture is per-transition, never
per-frame). Budget proof: at maxBones=1 only the root carries the
offset; arm/head sit exactly on the new clip.

## Motion matching

`MotionMatching` (Graphics) builds a 30 Hz database (clip/time entries
with facing-frame features + 0.3 s/0.6 s trajectory) and searches under
an evaluation/time budget (`maxEvaluations`, `budgetMs`, `searchK`).
World wiring (`motionMatchSuggest`/`applyMotionMatch`) queries from the
posed pose history and seeks the animator inside the same clip;
measured scan of 3600 entries ≈ 0.10 ms.

## Quality profiles

`WorldEditor::AnimQuality` (default Medium):

| | Foot lock | Foot IK + pelvis + arm IK | Inertialization budget |
|---|---|---|---|
| Low | off | off | 24 bones |
| Medium | on | on | 48 bones |
| High | on | on | unlimited |

Stride/motion warp run in all profiles. The dial itself is API-level
(`WorldEditor::setAnimQuality`): no shipped application changes it
from the Medium default today, so treat the tiers as a tested
capability, not a shipped per-machine setting.

Measured on the steps protocol:
Medium penetration mean/p95 0.0068/0.0233 m vs Low 0.0296/0.1061 m
(≈4.4×), pelvis tilt 0.074 rad on Medium, absent on Low.

## Debug surface

`WorldEditor::animDebugState` exposes per-foot: anchors, lock plants and
gains, IK targets/engagement, support validity, ground normals, knee
positions, pole directions, achieved flexion, penetration, measured
stride lengths, arm targets/weights/engagement, hand tips and elbow
flexion; plus pelvis tilt, last step height/age, root drop,
stride scale, warp target/offset/yaw, and a 48-sample root-motion trail.
The editor overlay (`setAnimDebugDraw`, default off) draws plant (green),
IK target (cyan), warp destination (magenta), knee (orange), normal tip
(yellow), pole tip (violet), and arm hand target/tip (amber) markers.

## Limits (explicit)

- Foot-lock plants capture at true touchdown (stage 48): steady
  planted-foot slide measured walk 0.016 / run 0.176 / sprint 0.013 m/s.
  The authored in-band speed (the airborne roll-in reach before
  touchdown) is unchanged content behaviour and is not claimed away.
- Characters locomote on slopes up to 60 degrees (stage 48 plane support
  + ground snap — see [Physics.md](Physics.md)); steeper faces block.
- Backward is reachable in practice only when facing can lag velocity
  (a motor with finite `turnRate`); with snap-facing the state is
  transient-only.
- Arm chains are wired through caller-set world hand targets
  (`setArmIkTarget` / `clearArmIkTarget`, stage 48): smooth engagement
  ramps, reach-clamped targets, chain discovery by "hand" bone token at
  bind. Shipped content sets no targets by default, so arms stay fully
  authored until gameplay asks. Limb-vs-body self-collision is analytic
  only (pole + flexion limits).
