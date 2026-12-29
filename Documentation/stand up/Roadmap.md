# Roadmap and Status

> **خلاصه:** تا پایان مرحلهٔ ۴۷، پشتهٔ کامل انیمیشن (بارگذاری، gait،
> ‏Foot Lock/IK، وارپینگ، ‏Inertialization، ‏Motion Matching) روی
> معماری موجود کامل و تست‌شده است (۱۴۱۲ تست). محدودیت‌های باقی‌مانده
> عمدتاً فیزیکی‌اند (riser و شیب) و در هر سند زیرسیستم صریح ثبت
> شده‌اند؛ این صفحه فقط نقشهٔ وضعیت و گام‌های بعدی محتمل است.

## Status snapshot (stage 47)

- Full suite: **1412/1412 pass** (native gate; see
  [Testing.md](../Testing.md)).
- Animation stack complete on the existing architecture: KCHAR/KANIM
  runtime, gait with Start/Turn/Backward, foot lock, two-bone foot IK
  with surface orientation, pelvis drop+tilt, per-gait stride warp,
  moving-target motion warp with yaw, budgeted inertialization in all
  quality profiles, motion matching, material-filtered footing probes.
- FBX path untouched throughout; **no Physics Engine changes** in
  stages 46–47 (phase boundary).

## Known limitations (consolidated)

| Area | Limitation | Doc |
|---|---|---|
| Physics | Ascending risers can pin the character controller (pre-existing); descending works | [Physics.md](../Physics.md) |
| Physics | Tilted planes ignored by characters; no rotated colliders — slopes are animation footing only | [Physics.md](../Physics.md) |
| Animation | Settled sprint foot slide 1.284 m/s remains (authored clip vs clamp mismatch); elimination not claimed | [Animation.md](../Animation.md) |
| Animation | Backward reachable only with a finite-`turnRate` motor | [Animation.md](../Animation.md) |
| Animation | Arm/elbow IK chains not wired in World; no limb self-collision | [Animation.md](../Animation.md) |
| Probes | `IkIgnore` surfaces report no footing (no fall-through re-cast) | [Animation.md](../Animation.md) |
| Rendering | Clear-colour sky, ≤8 named point lights + 1 sun, scalar materials — no SSR/probes/IBL/GI | [Rendering.md](../Rendering.md) |
| Platforms | WebGL/device paths unverified by the native gate; GitHub Actions disabled by owner decision | [Platforms.md](../Platforms.md) |

## Next-step candidates (not commitments)

Ordered by leverage, each gated by its own stage rules (baseline first,
real implementation, executed tests, no silent scope creep):

1. **Physics follow-up:** riser step-up robustness and slope-factoring
   character controller (unlocks walking up steps/slopes physically;
   animation already handles the visual side).
2. **Rotated colliders** (OBB) so slopes are real geometry, not planes.
3. **Probe fall-through** for filtered surfaces (re-cast below an
   `IkIgnore` hit).
4. **Arm IK wiring** with authored hand targets, reusing the generic
   two-bone solver and pole smoothing.
5. **WebGL gate** promotion (browser checks into the reference gate)
   and a fresh CI decision (re-enable workflows or keep local-only).

## Historical record

Pre-reset roadmaps/audits (KimiaRoadmap, LifeRoadmap, Phase0Cleanup,
FifaStreetAudit, the 2026-11-15 audit pack, and the old 2453-line
CHANGELOG) were removed in the stage-47 documentation reset. They
remain recoverable from git history (`git log -- Documentation/`)
and are deliberately not curated here: current truth lives in the
per-subsystem documents linked above.
