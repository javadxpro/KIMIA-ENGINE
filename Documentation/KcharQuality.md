# KCHAR/KANIM Quality Engineering — Phase 44

Phase 43 wired the parallel `.kchar`/`.kanim` runtime path next to FBX
(see `Documentation/KcharRuntime.md`). Phase 44 makes the assets that path
carries *measurable*: a character validator, an animation validator, a
deformation/foot-slide measurement, a rebuilt footballer with a continuous
skin-weight field, and runtime regression tests for gait hand-offs and
retargeting. No new animation system, no new format — the FBX path and the
existing `.kchar`/`.kanim` files keep working unchanged.

## What shipped

- **`Engine/Assets/include/kimia/CharacterValidation.h` +
  `Engine/Assets/src/CharacterValidation.cpp`** — `validateCharacter`,
  `validateAnimation`, `measureDeformation`, `measureFootSlide`. Every
  diagnostic names the part, bone, vertex, track or key time it refers to.
- **Pipeline indexed-split fix** (`splitSkinnedMaterialGroups` in
  `AssetPipeline.cpp`): the material splitter used to assume identity-index
  buffers (the FBX soup layout), so indexed `.kchar` geometry rendered
  white/posed-wrong. Both topologies are now handled; a face straddling a
  material boundary is rejected instead of being silently mis-split.
- **Footballer v2** (`Tools/build_kchar_footballer.py` rewritten): ring-strip
  geometry with fine rings inside blend zones, and a *continuous* weight
  field — smooth blend bands at waist, neck, shoulder, elbow, hip and knee
  replace v1's rigid per-part assignment. Same 17 parts, 11 bones, 4
  materials; the shoe stays rigid to `Foot`. Weights are capped at 4
  influences, normalized, and the rounding residue is compensated onto the
  largest influence so every vertex sums to exactly 1.0 (the loader's
  tolerance is 1e-6 and coarse rounding broke it).
- **`kimia_bench_frame --trigger <name>`**: enters Play and fires a trigger
  so a posed mid-action frame can be captured headlessly.
- **Tests** (`Tests/src/CharacterValidationTests.cpp` + additions):
  `character_validator_accepts_a_clean_character`,
  `character_validator_reports_planted_faults`,
  `animation_validator_measures_continuity_and_compatibility`,
  `animation_validator_measures_foot_slide_on_a_figure_rig`,
  `deformation_measure_reads_stretch`,
  `shipped_footballer_validates_and_deforms_within_budget`,
  `pipeline_split_handles_indexed_geometry_and_rejects_straddling_faces`,
  plus gait and runtime-retarget coverage in `CharacterFormatTests.cpp`.

## Validator coverage (measured, not aspirational)

Character: `invalid_parent`, `duplicate_bone_name`, `duplicate_part_name`,
`empty_bone_name`, `index_out_of_range`, `skin_bone_out_of_range`,
`skin_count_mismatch`, `skin_without_skeleton`, `skin_weight_negative`,
`skin_weight_nonfinite`, `skin_weight_sum`, `rigid_vertex_in_skinned_part`,
`missing_material_reference`, `mesh_size_mismatch`, `degenerate_triangle`,
`unused_bone`, `cross_branch_blend`.

Animation: `duplicate_track`, `unmatched_track`, `missing_tracks`,
`root_track_missing`, `key_times_not_increasing`, `keys_beyond_duration`,
`nonfinite_key`, `position_jump`, `rotation_step`, `angular_velocity`,
`loop_seam`, `event_out_of_range`, `retarget_unknown_bone`, plus measured
`foot_slide_unmeasured` when a foot track cannot be resolved.

One rule needed care: a vertex blending spine→thigh across the pelvis line
legitimately reports the hips as the lowest common ancestor. The
`cross_branch_blend` warning therefore only fires when two bones meet
*above* the parent of both (a genuinely mis-bound limb), not when the LCA
is one bone's parent — the natural shape of a hip/shoulder blend.

## Before / after (v1 rigid per-part → v2 blended), shipped footballer

| metric | v1 | v2 |
|---|---|---|
| vertices | 408 | 2080 |
| skinned vertices | 408 | 2080 |
| blended (>1 influence) | 0 | 1524 |
| validator warnings / errors | 0 / 0 | 0 / 0 |
| kick strike (t=0.38) max edge stretch | 1.000 *(see note)* | 1.421 |
| joint-separation pairs sampled | 108 | 480 |
| joint separation, max | 0.0648 m | 0.0288 m |
| joint separation, mean | 0.0303 m | 0.0193 m |
| load time | 3683.8 µs/file | 23054.4 µs/file |
| poseMesh (kick) | 85.3 µs/pose | 553.6 µs/pose |

Rendered proof, same camera and trigger (`--trigger kick`, frame 23):
`images/kchar-kick-v1.jpg` vs `images/kchar-kick-v2.jpg`.

Notes, honestly:

- **Stretch alone lies.** v1's rigid skin scores a perfect 1.000 because
  rigid vertices never deform — while the hip joint tears open 6.5 cm.
  Joint separation is the metric that catches it; v2 trades a bounded
  1.42× worst-edge stretch (traced to the pelvis field) for a joint gap
  cut by more than half. Both metrics ship in `measureDeformation`.
- **Cost grew with the vertex count** (×5 vertices → ×~6 load/pose time),
  but both numbers stay interactive: ~23 ms one-time load (amortized by
  the asset cache) and ~0.55 ms per posed mesh.
- **Foot slide did not change**, because the clips did not change:
  idle 0.000, walk 1.802, run 4.560, kick 5.659 m/s. The clips carry no
  root motion — locomotion comes from the gait/runtime — so planted feet
  drift. This is recorded as a clip limitation below, not a success.

## Runtime verification (real frames, real World updates)

- **Gait hand-offs on `.kanim`**: one continuous Play session observes
  Idle → Walk → Run on bodies posed from `.kanim` gait bindings
  (`kchar_squad_drives_character_gait_from_kanim_clips`). The Walk band is
  reached by lowering AI skill to 0.2, because AI pace is
  `playerSpeed × 0.92 × skill` and a full-speed chase jumps over the band
  (10–30% of the run reference) entirely.
- **Runtime retarget**: a clip authored on `Arm_L` plays onto a
  `mixamorig:Arm` skeleton through the World's trigger path with a
  retarget map; mismatches fail loudly with the bone named.
- **Deformation probes** at representative poses: edge stretch ≈1.12–1.19
  across idle/walk/run probes, 1.317 at kick t=0.36, 1.421 at strike.
- **Loop seams** measure zero on all four shipped clips.

## Limitations & remaining work

- **Foot sliding** (walk 1.8 m/s, run 4.6 m/s, kick 5.7 m/s): the shipped
  clips have no root motion. Fixing this means authoring root translation
  into the clips or extracting it at load — neither is done; the number
  above is the measured truth.
- **Pelvis stretch at kick strike (1.42×)** is the worst deformation edge
  in the shipped asset; the hip blend band can be widened further, at the
  cost of more blended vertices.
- **Weight authoring is procedural** (generator blend bands), not an
  interactive paint tool. The validator catches bad output; it does not
  author weights.
- **The validator is a library API + tests**, not an editor panel. Wiring
  it into an editor/inspector UI is future work.
- Still out of scope, unchanged from phase 43: executing `.kanim` events
  at runtime (descriptive only), hair loading, IK, additive layers,
  root-motion extraction, cooked conversion, manifest-driven pack loading.

## Regression state

Full suite after phase 44: **1392/1392 passed** (1385 going in, +7 new).
FBX skinned/material tests unchanged and green — the parallel path did
not regress the original.
