# Changelog

> **خلاصه:** این فایل از نو شروع شده است. تاریخچهٔ کامل نسخه‌های قبلی
> (حدود ۲۴۵۳ خط) در تاریخچهٔ git موجود است و این‌جا فقط تغییرات از
> ریست اسناد به بعد ثبت می‌شوند تا changelog دوباره قابل اعتماد و
> خوانا بماند.

This changelog was restarted during the documentation reset. The full
pre-reset history (2,453 lines) remains in git history
(`git show <pre-reset-commit>:CHANGELOG.md`).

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
