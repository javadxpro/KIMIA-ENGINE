# Physics

> **خلاصه:** فیزیک یک سیستم AABB ساده و قطعی است: باکس‌های استاتیک و
> داینامیک، کره‌ها، صفحات زمین (افقی و شیب‌دار) و کاراکترهای کنترلی
> با step-up. دو محدودیت مهم که باید بدانید: کنترولر از riser پله
> بالا نمی‌تواند برود (باگ شناخته‌شده و قدیمی) و صفحات تندتر از ۶۰ درجه برای کاراکتر سطح ایستادن نیستند
> (شیب تا ۶۰ درجه از مرحلهٔ ۴۸ footing کاراکتر است با snap نیم‌متری)
> — هر دو در کد و تست قفل شده‌اند.

## World contents

`PhysicsWorld` (`Engine/Physics`) holds:

- **Static boxes** — axis-aligned (`center`, `halfExtents`), created by
  `WorldEditor` from `Block_*`/`Wall_*`/`Goal*` entities (see
  [Scene.md](Scene.md)).
- **Dynamic boxes and spheres** — simulated bodies with mass/friction.
- **Planes** — horizontal ground (`addPlane(y)`) and tilted planes
  (`addSlope(normal, offset)`). Raycasts and spheres see every plane.
  Since stage 48 the character controller also stands and walks on
  tilted planes whose slope is walkable (`normal.y >= kCharacterMaxSlopeCos`
  = 0.5, i.e. at most 60° from horizontal), snapping to plane height
  within `kCharacterGroundSnap` = 0.5 m; steeper planes stay
  raycast/sphere-only ground (below).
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

Since stage 54 the static-box part of `raycast` is indexed by a uniform
XZ grid (4 m cells; boxes spanning more than 1024 cells are tested by
every ray instead). Candidates are evaluated in ascending box-id order,
so answers — including tie-breaking on coplanar faces — are identical
to the old brute-force scan; the grid only skips boxes the segment
cannot reach. Measured in the sandbox at 5000 static boxes: 358 us/ray
brute-force vs 3.4 us/ray indexed (~100x), and `groundBelow` dropped
from 1.85 ms to 3.6 us per probe at 5000 entities because its `IkIgnore`
filter now scans a list baked by `rebuildPhysics` instead of walking
the whole scene. Locked by `physics_raycast_grid_matches_brute_force_scan`
(4000 rays vs an independent reference walk),
`physics_raycast_grid_survives_clear_and_oversized_boxes`, and
`world_ground_probe_ikignore_cache_follows_mutators`.

Since stage 55, world edits no longer pay for a whole-world rebuild
when only one entity changed. `WorldEditor` records the physics bodies
each entity owns at rebuild time (static box ids, its dynamic-box /
sphere id, and its `IkIgnore` volume handle), and localized mutators —
transform/rotate/scale edits, drags, nudges, body-component changes,
duplicate/rename/delete, creation, blueprint stamps, Logic
spawns/destroys — remove just that entity's bodies
(`PhysicsWorld::removeBox` unregisters the ray grid exactly, oversized
side list included; ids are never reused, so every remaining box keeps
its rebuild-relative order and answers stay identical) and rebuild
them in place. Bulk operations (world create/load, stage switches,
whole-scene undo restores, kickoff, lobby transitions) still take the
full `rebuildPhysics()` path, as do the two cases whose physics is
derived state rather than per-entity bodies: the Ball (its rest
placement is computed at rebuild, raised over whatever it would spawn
inside) and goals (their presence flags come from the goal scan). A
side benefit with teeth: a localized edit during play no longer clears
the physics world, which used to drop every squad character but the
primary player — only kickoff paths re-spawned them. Measured in the
sandbox at ~5000 entities: `setEntityTransform` 22.9 ms/op → ~0.001
ms/op (size-independent), `deleteEntity` 18.9 ms → ~0.06 ms typical,
`createObject("block")` 20.7 ms → ~0.8–1.5 ms (the remainder is the
pre-existing Scene name-probe cost: a `Scene::find` miss rebuilds the
whole name index, so the editor's numbering probes are O(N) per
creation regardless of physics). Locked by
`physics_remove_box_unregisters_grid_and_oversized_boxes`,
`world_localized_edits_keep_physics_counts_and_ground_truth`,
`world_localized_sync_matches_a_fresh_full_rebuild` (incremental state
vs a freshly loaded world over a probe grid), and
`world_localized_edit_during_play_keeps_every_character`. Known
unchanged behaviour: Logic `Move`/`MoveTo`/`Rotate` actions and the
crowd/net animation move entities without touching colliders — they
never synced before stage 55 and still do not. The scene is flat (no
parent-child entity hierarchy exists whose transforms would need
propagation).

## Character controller scope (honest limits)

The controller is a y-axis model: it steps and lands along Y.
Consequences, locked by tests so they cannot drift silently:

1. **Planes steeper than 60° are not character footing**
   (`physics_character_ignores_steep_plane`, a 70° test). Walkable
   slopes are full locomotion footing since stage 48: a character
   lands and stays on a 30° plane, walks uphill/downhill, and crosses
   flat↔slope transitions continuously via the 0.5 m ground snap
   (`physics_character_lands_and_stays_on_tilted_plane`,
   `physics_character_walks_uphill_and_downhill`,
   `physics_character_flat_to_slope_transition`). Steeper faces block:
   characters fall past them while spheres/raycasts still rest on
   them. Slopes additionally shape *animation* footing quality
   (foot IK, pelvis) through the same planes.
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
existing `addSlope`. Stage 48 then added the character plane support
described above; stage 49 changed no solver code (world-side probe and
collider-bake fixes only — see [Scene.md](Scene.md) §Transforms).

Two scope notes, so the API surface is not misread:

- The `Mesh*` simulation stack (`MeshBallGroundSimulation`,
  `MeshImpactStep`, `prepareSceneMeshBody`, …) is an opt-in,
  unit-tested Physics API for mesh-vs-ground experiments. **No
  shipped world enables it today**; shipped worlds simulate with the
  AABB/plane solver above.
- Character fall speed is capped (`kMaxCharacterFallSpeed` = 6 m/s at
  the fixed 1/120 s step), locked against tunnelling by
  `physics_character_high_fall_onto_slope_never_tunnels` and
  `physics_character_high_fall_onto_thin_box_never_tunnels` (stage 49).

## Determinism

Simulations are fixed-step and deterministic for a given input
sequence; the test suite relies on this (identical-drive A/B protocols
compare posed meshes frame by frame). Anti-tunnelling sweeps exist for
spheres/dynamic bodies; character movement is integration + contact
resolution per step.
