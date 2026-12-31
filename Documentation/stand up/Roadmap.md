# Roadmap and Status

> **خلاصه:** تا پایان مرحلهٔ ۴۹، پشتهٔ کامل انیمیشن (بارگذاری، gait،
> ‏Foot Lock/IK، وارپینگ، ‏Inertialization، ‏Motion Matching، ‏Arm IK)
> و پشتیبانی فیزیکی از شیب تا ۶۰ درجه روی معماری موجود کامل و
> تست‌شده است (۱۴۲۳ تست). محدودیت‌های باقی‌مانده: riser صعودی،
> شیب تندتر از ۶۰ درجه، و تأیید WebGL — در هر سند زیرسیستم صریح
> ثبت شده‌اند؛ این صفحه فقط نقشهٔ وضعیت و گام‌های بعدی محتمل است.

## Status snapshot (stage 49)

- Full suite: **1423/1423 pass** (native gate; see
  [Testing.md](../Testing.md)).
- Animation stack complete on the existing architecture: KCHAR/KANIM
  runtime, gait with Start/Turn/Backward, foot lock (true-touchdown
  capture since stage 48), two-bone foot IK with surface orientation,
  pelvis drop+tilt, per-gait stride warp, moving-target motion warp
  with yaw, budgeted inertialization in all quality profiles, motion
  matching, material-filtered footing probes with stage-49
  fall-through, and caller-target arm IK wired in stage 48.
- Physics: stage 48 added character slope support (walkable to 60°,
  0.5 m ground snap, step-up); stage 49 added the conservative
  rotated-collider AABB bake and probe fall-through (no solver
  changes). FBX path untouched throughout.
- Stage 49 also decided the Web/CI gate: keep the archived
  `.disabled` workflows (owner's 0.30 quota decision; local gate is
  the reference). A stage-50 architecture audit found the local
  gate's version/package guard red on stale docs; the stage-50
  documentation sync repaired it (see
  [2026-11-15-architecture-alignment-audit.md](2026-11-15-architecture-alignment-audit.md)).

## Known limitations (consolidated)

| Area | Limitation | Doc |
|---|---|---|
| Physics | Ascending risers can pin the character controller (pre-existing); descending works | [Physics.md](../Physics.md) |
| Physics | Planes steeper than 60° are not character footing; no true oriented colliders (rotated entities bake a conservative world AABB) | [Physics.md](../Physics.md) |
| Animation | Planted-foot slide is measured, not zero (walk 0.016 / run 0.176 / sprint 0.013 m/s); authored roll-in speed before touchdown is content behaviour and is not claimed away | [Animation.md](../Animation.md) |
| Animation | Backward reachable only with a finite-`turnRate` motor | [Animation.md](../Animation.md) |
| Animation | Arm IK needs caller-set targets (shipped content sets none, so arms stay authored until gameplay asks); no limb self-collision | [Animation.md](../Animation.md) |
| Probes | `groundBelow` fall-through is capped 0.10 m below the first filtered hit; thick `IkIgnore` slabs still report no footing | [Animation.md](../Animation.md) |
| Rendering | Clear-colour sky, ≤8 named point lights + 1 sun, scalar materials — no SSR/probes/IBL/GI | [Rendering.md](../Rendering.md) |
| Platforms | WebGL/device paths unverified by the native gate; GitHub Actions disabled by owner decision | [Platforms.md](../Platforms.md) |

## Next-step candidates (not commitments)

Ordered by leverage, each gated by its own stage rules (baseline first,
real implementation, executed tests, no silent scope creep):

1. **Riser step-up robustness** — the one remaining character-
   controller item from the stage-48 slope work (ascending risers
   can still pin in some configurations; descending works).
2. **WebGL/device verification** — promote the manual browser
   checks toward the reference gate when the toolchain is in the
   loop (CI itself stays archived per the stage-49 decision).
3. **Dormant-surface wiring, only on a demonstrated requirement:**
   the `AnimQuality` dial into app profiles, or adoption of the
   Physics mesh-experiment stack. Both work and are tested today;
   neither is wired into shipped worlds, and neither should be
   wired speculatively.

Done since the stage-47 snapshot: slope-factoring character
controller (48), true oriented-collider *bake* — conservative AABB,
deliberately not OBB (49), probe fall-through (49), arm-IK wiring
(48), and the CI decision (49, keep archived).

## Historical record

Pre-reset roadmaps/audits (KimiaRoadmap, LifeRoadmap, Phase0Cleanup,
FifaStreetAudit, the 2026-11-15 audit pack, and the old 2453-line
CHANGELOG) were removed in the stage-47 documentation reset. They
remain recoverable from git history (`git log -- Documentation/`)
and are deliberately not curated here: current truth lives in the
per-subsystem documents linked above.
