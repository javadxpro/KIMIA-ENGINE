# Physics

> **خلاصه:** فیزیک یک سیستم AABB ساده و قطعی است: باکس‌های استاتیک و
> داینامیک، کره‌ها، صفحات زمین (افقی و شیب‌دار) و کاراکترهای کنترلی
> با step-up. دو محدودیت مهم که باید بدانید: کنترولر از riser پله
> بالا نمی‌تواند برود (باگ شناخته‌شده و قدیمی) و صفحات شیب‌دار برای
> حرکت کاراکتر نادیده گرفته می‌شوند — هر دو در کد و تست قفل شده‌اند.

## World contents

`PhysicsWorld` (`Engine/Physics`) holds:

- **Static boxes** — axis-aligned (`center`, `halfExtents`), created by
  `WorldEditor` from `Block_*`/`Wall_*`/`Goal*` entities (see
  [Scene.md](Scene.md)).
- **Dynamic boxes and spheres** — simulated bodies with mass/friction.
- **Planes** — horizontal ground (`addPlane(y)`) and tilted planes
  (`addSlope(normal, offset)`). Raycasts and spheres see tilted planes;
  the character controller deliberately does not (below).
- **Characters** — AABB proxy bodies (`position`, `halfExtents`,
  `velocity`) with `stepHeight` (default `kCharacterStepHeight` =
  0.35 m), mass (derived from size when unset), balance/stagger/knock
  duel fields, and team numbers.

## Queries

`PhysicsWorld::raycast(origin, direction, maxDistance, ignoreCharacter,
ignoredCharacters)` returns the nearest hit among static boxes,
characters, and planes (`RayHit{hit, distance, point, normal,
character, box, ground}`). World-level consumers wrap it:
`WorldEditor::groundBelow` adds stage-47 material filtering on top
(slope filter + `IkIgnore` entity exclusion — see
[Animation.md](Animation.md) §Foot IK). Since stage 49 a filtered hit
does not end the probe: the cast resumes below it (an `IkIgnore` hit
jumps clear under its whole box), capped at 0.10 m below the first
filtered hit — a thin ignored skin over real ground now reports the
footing under it, while a thick ignored slab still reports none
(phase-47 semantics). Locked by `world_ground_probe_fallthrough`.

## Character controller scope (honest limits)

The controller is a y-axis model: it steps and lands along Y.
Consequences, locked by tests so they cannot drift silently:

1. **Tilted planes are ignored by characters**
   (`physics_character_ignores_tilted_plane`). Slopes therefore shape
   *animation* footing (foot IK, pelvis), not body locomotion; walking
   up a slope needs future controller work.
2. **Riser step-up can pin.** `characterGroundBelow`/`characterStepUp`
   can catch on risers when ascending — even a 0.1 m tread edge can stop
   the body, while descending the same steps works. This is a
   pre-existing, documented behaviour, *not* something animation stages
   paper over: stage-47 step detection/tilt is animation-side and does
   not depend on physics step-up. Animation tests therefore use
   descending protocols.
3. There are no oriented box colliders in Physics; a rotated entity
   bakes a conservative world AABB (`half'_i = sum_j |R_ij| * half_j`)
   at `rebuildPhysics` (stage 49), covering the rendered box. Truly
   oriented geometry beyond that is planes (raycast/sphere ground)
   only. Locked by `kchar_runtime_rotated_collider`.

Stage 47 changed **no Physics code** (explicit phase boundary); the
slope authoring API used by animation (`addGroundSlope`) calls the
existing `addSlope`.

## Determinism

Simulations are fixed-step and deterministic for a given input
sequence; the test suite relies on this (identical-drive A/B protocols
compare posed meshes frame by frame). Anti-tunnelling sweeps exist for
spheres/dynamic bodies; character movement is integration + contact
resolution per step.
