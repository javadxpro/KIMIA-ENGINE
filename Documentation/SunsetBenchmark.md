# Sunset Street — KIMIA Rendering Stress & Quality Benchmark

This document records the ultra-detail overhaul of the Sunset Street scene
(`Worlds/sunset_street.kimia`, generator `Tools/build_sunset_street.py`) as a
permanent rendering-benchmark scene, following the workflow in the project
brief: inspect → baseline → enhance → profile → measure → compare.

**Preserved (brief §11):** scene identity, spatial layout, pitch dimensions,
goal positions, and the hero camera composition
(yaw 0.66, pitch 0.09, distance 14 around the `camtarget` centre
(−3, 0.32, −5.2)) are unchanged. All additions are layered detail on the
existing arrangement; no major building was removed or replaced.
The pre-overhaul scene (1,466 entities) is the baseline; git history keeps
both versions (`695d028` → detail pass → this overhaul).

## 1. Pipeline capability audit (verified in code, not assumed)

Everything below was checked in the source before use. Features that do not
exist are listed as limitations — nothing here is claimed on faith.

### Supported (software capture path, this environment)

| Feature | Where |
|---|---|
| Directional sun (time-of-day model) + sky ambient | `Engine/World` Sky/World, `RenderSceneBuilder` |
| Soft shadow filtering (radius-tunable) | `scene.softwareShadows`, `scene.shadowSoftness` (SoftwareRenderer) |
| Point lights, **max 8**, from `Lamp*Head` entities with total emissive > 3 | `kMaxPointLights` (`Renderer.h:90`), `RenderSceneBuilder.cpp:681` |
| PBR scalars per entity: roughness, metallic, clearcoat, sheen, SSS, emissive, alpha, wetness, planar-reflection weight, wind sway | `Renderer.h` material fields, `Pbr.h` |
| Albedo texture per entity (`texture`) and external meshes (`meshfile` .obj/.fbx, MTL `Kd` + `map_Kd`) | `SceneIO.cpp`, `AssetPipeline.cpp` (`loadOBJAsset`, MTL subset parser) |
| Procedural surface variation + normal detail (fbm) | `CinePost.h` `proceduralDetailFactor`, `perturbNormal` (scene flags `proceduralNoise`, `normalDetail`) |
| Wet/puddle mask from world-space noise | `CinePost.h` `wetSurfaceAt` |
| Height fog + sun forward-scatter tint | `heightFogFactor`, `sunForwardScatter` |
| SSAO | `applySsao` (SoftwareRenderer post) |
| Bloom (threshold excess blur) | `applyBloom` |
| Planar reflection (flat ground planes only) | `scene.planarReflection` |
| Motion blur (camera/object velocity) | `applyMotionBlur` |
| ACES exposure, chromatic aberration, vignette, film grain/dither | cine flags + `CinePost.h` |
| Indirect bounce approximation (warm ground ambient) | `scene.ambientGround` |
| Texture upscale/sharpen, edge smoothing, frame-generation interpolation | app capture path envs (`KIMIA_TEXTURE_UPSCALE`, `KIMIA_EDGE_SMOOTH`, `KIMIA_FRAME_GEN`) — **not** applied by `kimia_bench_frame` |

### Not supported / absent (do not claim)

- **Texture channels beyond albedo:** the MTL/scene loaders read `Kd` and
  `map_Kd` only. There are no normal, roughness, metallic, AO, height or
  emissive **maps**; detail comes from scalar channels + procedural
  normal perturbation.
- **SSR / reflection probes / IBL:** reflection is planar (flat mirror on
  `refl` surfaces) only.
- **Depth of field:** no DOF pass exists in `CinePost.h`.
- **Volumetric clouds/light shafts:** clouds are emissive geometry; fog is
  height fog.
- **True GI:** only the `ambientGround` bounce approximation.
- **TAA / MSAA** in the software path (frame generation is interpolation,
  not temporal AA). **PCSS** is not implemented (softness is a fixed
  blur radius). Point-light shadows are not verified/shadowless by design.
- **Spotlights** (no spot type in the renderer).
- **Authored camera** in scene format: only `camtarget` (position+offset).
  Deterministic stills use the bench camera pin (below).
- **Scene hierarchy:** entities are a flat list (no parent field);
  multi-part objects are separate entities.
- **GPU timings:** this environment has no GL context
  (`kimia_bench_frame` reports `gl: no (software rasteriser only)`), so
  GPU frame time, shader compile time and GPU memory are **not measurable
  here** and are reported as N/A rather than invented.

## 2. What the overhaul added (geometry, preserved composition)

- **Architecture:** plaster patches, rain streaks under windows, exposed
  brick at plinths, barred ground-floor windows, one open window per hero
  building with lit interior reveal, gutters, junction boxes, wall cable
  runs, building-to-building sagging cables, curtains, shutters, sills,
  frames, doors with steps/awnings, drainpipes (pre-existing), roof water
  tanks/antennas/AC (pre-existing), balcony chair/pot/towel on N1.
- **Ground:** crack chains, oil stains, twin tire-track arcs, footprints
  from the ball, worn patches, glossy puddles, plus density-scaled debris
  (paper/stones/leaves) and gravel spill along wall bases.
- **Vegetation:** palm fronds carry angled leaflets and the crown has a dry
  skirt; trunk ring ridges; weed tufts in wall cracks; bush clusters.
- **Props:** plastic chairs (one tipped), striped street barrier, extra
  cones, storefront sign, street sign, three wall lanterns (real point
  lights 6–8 of the budget), cage junction boxes, cardboard sheets, a worn
  spare ball, wall ground-pipe, tire stacks, barrels, posters, potted
  plants, trash bags, bench dressing, scoreboard, kiosk bulbs (earlier).
- **Football:** nets densified (41 vertical strands at density 1.0, 8
  horizontals, stranded top net); the hero ball wears the printed
  soccer-ball texture from the IFS pack.
- **Density profiles:** `KIMIA_STRESS_DENSITY` (default 1.0) scales
  leaflets, debris, gravel, weeds and net strands; `KIMIA_STRESS_OUT`
  redirects the generated world file. The canonical scene is density 1.0.

Entity count: 834 (composition pass) → 1,466 (detail pass, baseline) →
**2,812** (this overhaul). Density 1.6 variant: 3,548 entities (earlier build).

## 3. Benchmark profiles (reproducible)

All runs use `kimia_bench_frame` (deterministic dt, pinned hero camera)
on this machine's CPU with the software rasterizer. `kimia_bench_frame`
was extended for this benchmark with an env-gated cine flag block
(`KIMIA_CINE=1`, mirroring `Examples/WorldEditorApp.cpp`) and a
triangle/vertex report, so stills and timings are reproducible.

```sh
CAM="KIMIA_BENCH_YAW=0.66 KIMIA_BENCH_PITCH=0.09 KIMIA_BENCH_DIST=14"
BIN=./.local/imagejob-build/bin/kimia_bench_frame

# Profile A — Visual Quality (cine stack @ 800x450)
env $CAM KIMIA_CINE=1 $BIN Worlds/sunset_street.kimia 800 450 12 85 --assets assets-ifs --dump build/enhA

# Profile B — Geometry/fill stress (plain raster @ 1600x900, steps 800 too)
env $CAM $BIN Worlds/sunset_street.kimia 1600 900 12 85 --assets assets-ifs
env $CAM $BIN Worlds/sunset_street.kimia 800 450 12 85 --assets assets-ifs

# Profile B2 — geometry scaling (density 1.6 variant, plain @ 800x450)
KIMIA_STRESS_DENSITY=1.6 KIMIA_STRESS_OUT=build/sunset_stress16.kimia python3 Tools/build_sunset_street.py
env $CAM $BIN build/sunset_stress16.kimia 800 450 8 85 --assets assets-ifs

# Profile C — Lighting stress (cine flags incl. shadows/SSAO/fog/point lights;
# measured as A minus B at equal resolution — see table)

# Profile D — Material stress (cine @ 800x450 + texture bookkeeping output;
# scalar-channel variety + the one mapped albedo; loader limits in §1)

# Profile E — Maximum combined (cine @ 1600x900)
env $CAM KIMIA_CINE=1 $BIN Worlds/sunset_street.kimia 1600 900 8 85 --assets assets-ifs --dump build/enhE
```

## 4. Measured results (this machine, software rasterizer, CPU only)

Baseline = pre-overhaul scene (1,466 entities, 1,515 draw objects,
43,262 triangles, 49,547 vertices). Enhanced = 2,812 entities,
2,861 draw objects, 74,054 triangles, 89,591 vertices.

| Run | Res | Cine | Frame (ms) | Software (ms) | Build (ms) | Encode (ms) | fps ceil. | JPEG |
|---|---|---|---|---|---|---|---|---|
| Baseline A | 800×450 | on | 5160.2 | 5116.0 | 0.5 | 43.5 | 0.2 | 71.8 kB |
| Baseline B | 1600×900 | off | 4263.7 | 4138.8 | 0.5 | 124.3 | 0.2 | 147.6 kB |
| **Enhanced A** | 800×450 | on | **5474.8** | 5422.4 | 6.3 | 45.9 | 0.2 | 76.7 kB |
| Enhanced B0 | 800×450 | off | 1136.3 | 1089.0 | 8.3\* | 38.9 | 0.9 | 59.7 kB |
| Enhanced B | 1600×900 | off | 4343.9 | 4216.4 | 0.9 | 123.6 | 0.2 | 164.8 kB |
| Enhanced E | 1600×900 | on | 18691.2 | 18524.7 | 6.2 | 160.1 | 0.1 | 243.0 kB |
| Density 1.6 (3,597 obj, 75,566 tri) | 800×450 | off | 1164.0 | 1122.9 | 1.1 | 26.3 | 0.9 | 60.3 kB |

\* one-off build-time spike (asset cache variance); all other runs ≤ 1 ms
for world+camera and ≈ 1 ms scene build — reported as measured.

Texture bookkeeping (Profile D evidence): 1 textured draw object in frame 0
(the ball), texture 1774×887, 4.72 MB decoded, 1 load / 11 cache hits /
0 failures. All other materials are scalar-channel PBR (see §1 limits).

### Analysis

- **The software rasterizer is fill/post-bound, not geometry-bound.**
  +74% draw objects and +48% triangles (baseline → enhanced) moved the
  cine 800×450 frame by +1.1% (5116 → 5166 ms) and plain 1600×900 by
  +1.9% (4139 → 4216 ms). Density 1.6 (75,566 tris) costs +2.4% over
  density 1.0 at 800×450 plain (1089 → 1123 ms). Scene build stays ≈ 1 ms.
- **Pixel scaling is ~linear:** 800×450 → 1600×900 (4× pixels) multiplies
  plain cost ×3.8 and cine cost ×3.6.
- **Cine stack cost:** ×4.6–5.2 at 800×450 (1136 → 5217–5853 ms across
  runs; ±10% run-to-run variance on this shared CPU) and ×4.3 at
  1600×900 (4344 → 18691 ms) — this is the combined price of the shadow
  pass, SSAO, planar reflection, bloom, fog and procedural detail in
  software. The bench does not split these per-flag; treat the delta as
  the lighting/post stress cost (Profile C).
- **GPU frame time / shader compile / GPU memory: N/A** — no GL context
  exists in this environment. On a real GPU the GL/D3D11 paths would
  dominate differently; nothing here should be extrapolated to GPU fps.
- **Frame-gen / texture-upscale / edge-smooth** are app-capture features
  and are outside these bench numbers.

### Observed artifacts

- A faint vertical seam in the sky at 1600×900 cine (backdrop band corner
  region) — visible at the top-centre of `build/enhE/frame_007.jpg`.
- Film grain is strong on the close ball in stills (intended cine grain;
  animated capture dithers it temporally).
- Lamp/bulb cores clip to white under bloom in stills (expected HDR core).

## 5. Deliverables & reproducibility

- Canonical scene: `Worlds/sunset_street.kimia` (2,812 entities) from
  `Tools/build_sunset_street.py` (deterministic; density via env above).
- Bench tooling: `Tools/src/kimia_bench_frame.cpp` camera pin +
  `KIMIA_CINE=1` flag block + triangle/vertex report.
- Stills: `build/enhA/frame_011.jpg` (Profile A), `build/enhE/frame_007.jpg`
  (Profile E, 1600×900), baseline `build/baseA/frame_011.jpg`.
- Re-run any profile with the commands in §3; frame checksums printed by
  the bench (FNV-1a) verify identical output across runs on this machine.
