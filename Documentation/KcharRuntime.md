# KCHAR/KANIM at runtime (stage 43)

The native text formats are now first-class runtime assets, **in parallel
with FBX** — nothing about the FBX path changed. A character authored as
`.kchar` + `.kanim` files (by a tool, a script, or an AI) loads, caches,
poses and plays through the same machinery an FBX character uses.

## What a world author writes

Nothing new in the scene format. `meshfile` may name a `.kchar`, and an
`anim` line's optional file field may name a `.kanim`:

```
e "Hero" mesh cube pos 0 0 0 scale 1 1 1 \
  meshfile "assets/characters/footballer.kchar" color 1 1 1 rough 0.6 \
  anim "idle" "idle" loop 1.0 "assets/characters/footballer/idle.kanim" \
  anim "walk" "walk" loop 1.0 "assets/characters/footballer/walk.kanim" \
  anim "kick" "kick" once 1.0 "assets/characters/footballer/kick.kanim"
```

Suggested pack layout (a convention, not an enforced format):

```
characters/footballer.kchar
characters/footballer/{idle,walk,run,kick}.kanim
characters/footballer/textures/*.png     (referenced by the kchar materials)
```

The same bindings work everywhere FBX clips work: entity triggers
(`fireTrigger`), `playClip(path, clip, "")` auto-targeting the first
compatible character, and match-character gait/action animation through a
role entity (`bindAnimComponent`) — a `.kchar` Squad with `.kanim` gait
bindings poses AI bodies exactly like the FBX version.

## How it is wired

- **Pipeline** (`AssetPipeline.h`): `loadCharacterAsset`, `loadAnimationAsset`,
  `characterToSkinnedAsset` / `characterToMeshAsset` (part merge: vertices
  concatenated with index offsets, per-part skins carried over, one material
  group per part; a part without skin lines is rigid, like an unskinned FBX
  node), `loadCharacterSkinned`, and `loadBoundKanim` (load + bind in one
  call). `detectType` reports `.kchar` → `Character`, `.kanim` → `Animation`.
  Material `albedo_texture` paths resolve against the `.kchar`'s directory,
  mirroring the OBJ/MTL rule.
- **AssetManager**: `character(file)` / `kanim(file)` cached loaders with the
  same stats, negative caching and `invalidate()` semantics as mesh/image.
  `skinned()` and `meshAsset()` dispatch `.kchar` paths (case-insensitive)
  through one shared parse per file — asking for character, mesh and skinned
  views of the same file reads it once. Missing files land in
  `missingAssets()` like any other asset.
- **World**: `WorldEditor::boundKanimFor` loads a `.kanim` through the
  manager and binds it by bone name to the target skeleton
  (`bindKanimToSkeleton`, retarget map applied), caching the bound
  `AnimationClip` per (entity, file) so Animator pointers stay stable.
  `startClipFrom`, `bindAnimComponent`, trigger firing, the auto-model-setup
  validator and `animationClips()` all understand `.kanim` sources; failures
  report which bones matched nothing instead of posing silently.

Units are consumed as authored (the format docs state this): author in
metres. `bindKanimToSkeleton` now fills its report on failure too, so
diagnostics can name the unmatched bones.

## Reference content

`Tools/build_kchar_footballer.py` generates a complete proof character —
`assets/characters/footballer.kchar` (11 bones, 17 rigid-box parts, 4
materials) with `idle/walk/run/kick.kanim` — and `Worlds/kchar_demo.kimia`
plays it. Rigid per-segment skinning is the simplest valid weighting; the
format carries up to 4 blended influences per vertex whenever an author
supplies them.

Verified by (all in `kimia_tests`, full suite 1385/1385):

- `pipeline_kchar_merges_into_skinned_and_mesh_assets`,
  `pipeline_kanim_loads_and_binds_to_a_skeleton`,
  `pipeline_kchar_conversion_rejects_out_of_range_skin_bone`,
  `pipeline_detects_types_case_insensitive`
- `asset_manager_dispatches_kchar_to_skinned_mesh_and_character`,
  `asset_manager_remembers_missing_kchar_and_kanim`
- `kchar_character_plays_kanim_through_world_triggers` (posed geometry
  actually moves; a bad-bone clip fails loudly and poses nothing),
  `kchar_squad_drives_character_gait_from_kanim_clips` (AI bodies pose from
  `.kanim` gait bindings through the real match loop)
- Frame render of `kchar_demo.kimia`: 21 draw objects, character drawn with
  its per-part materials (software rasteriser, sandbox).

## Explicitly NOT in stage 43

- **`manifest.json` pack loading** — the layout above is a proposal for the
  packaging phase; today each file is referenced directly from the world.
- **Animation events** — `event` lines parse and round-trip; the runtime
  does not publish them yet (phase 3).
- **Hair loading** — the `hair` reference is validated, not loaded (as
  before).
- **IK, root-motion extraction, additive blending layers** — unchanged
  engine capabilities; the Animator's cross-fade is what gait uses today.
- **Cooked binary conversion** — `kimia_assets` rejects `.kchar`/`.kanim`
  up front: they load directly, there is nothing to cook.

FBX remains fully supported everywhere it was. The two format families are
interchangeable at the `meshfile` / `anim` level: retargeting already binds
by bone name across skeletons, so an FBX character can play `.kanim` clips
whose track names match (the gait test's sample skeleton does exactly this
in reverse).
