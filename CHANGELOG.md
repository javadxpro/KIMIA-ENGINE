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
