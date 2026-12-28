# Zorah Court — a handcrafted sanctuary environment for KIMIA

`Worlds/zorah_court.kimia` is a fully explorable, hand-authored palace
court built to the "ZORAH level" brief: monumental ancient architecture
composed from scratch in the engine's own scene format — no
photogrammetry, no scans, no asset packs, no external models. Every
piece of geometry below was authored for this scene, either as placed
boxes/spheres in the generator or as lathe-turned OBJ meshes written by
it (`assets/zorah/*.obj`).

The reference composition (great foreground arch → arcaded wings →
reflecting pool → domed pavilion closing the axis) is reproduced as a
real, walkable layout, north to south:

- **Foreground arch** — twin pylons with niches, statue lamps and a
  segmented elliptical arch ring (21 voussoirs × 2 rings + gilded
  medallions), framing the spawn view.
- **Arcaded wings** (east and west) — 8 bays each: fluted lathe-turned
  columns on plinths, segmented bay arches with keystones, entablature,
  a balustraded balcony with 66 balusters per side, upper windows,
  cornice stack, parapet domelets, corner turrets with dome caps,
  timber doors with bronze straps, lit and dark windows with shutters,
  hanging lanterns and ivy.
- **Reflecting pool** (31 m) — individual coping stones with per-stone
  tone steps, entry steps, 56 lily pads in authored clusters, lotus
  buds, ripple rings and 12 floating bronze lamps.
- **Domed pavilion** — three-tier podium, 6-column portico with dentil
  frieze and pediment, cella with timber door, statue niches, offering
  bowls with fruit, a 12-window drum with gilded bands, a 16-rib dome
  and a gilded finial with a live flame.
- **Grounds** — jointed paving with inlaid medallions, grime drifts,
  round trees, tiered cypresses, flower planters, hedges, benches,
  terracotta amphorae, a fallen grooved column drum (storytelling
  prop), fallen-leaf drifts, dunes, mountains, clouds, birds and a
  banded sunset sky.

A second detail pass then layered authored ornament over the main
build (+459 entities): pilaster strips and gilded spandrel medallions
on both wings, 46 balcony corbels, flower boxes under every lit
window, statue niches in the dark bays, woven rugs at the door
thresholds, windows on the wing end walls, pediment acroteria, podium
stud bands, drum corbels, cella side windows, flank statues, festival
banners between the portico columns, quoins and niche statues on the
great arch with gilded bosses along its ring, a working pool fountain
(bronze bowl, central and arc jets, splash rings), four stone lanterns
at the pool corners, miniature amphorae, bench cushions, extra shrubs,
lilies and fallen leaves. Close-up QA of the pass (portico banners,
fountain, arcade rugs/niches) is in `build/zorah_tour2/`.

## Engine audit (verified before building, per the brief's §8)

Capabilities were checked against the source, not assumed:

- Scene entities are `cube`/`plane`/`sphere` plus `meshfile` OBJ loads
  (`Engine/Scene/src/SceneIO.cpp`, `Engine/Graphics/src/Mesh.cpp`).
  The OBJ loader reads `v`/`vn`/`vt` and polygonal faces; the MTL side
  reads `Kd`/`map_Kd` only (`Engine/Assets/src/AssetPipeline.cpp`).
  Sculpted round forms (columns, dome, drum, amphorae, statues,
  finial, bowls, drum bits) therefore exist as **lathe meshes authored
  by the generator** with computed smooth normals — real geometry,
  not normal-mapped fakes.
- Materials are scalar channels (`rough`, `metal`, `emissive`,
  `alpha`, `coat`, `wet`, `refl`, `sss`, `sheen`, `wind`) plus one
  albedo texture slot per entity. **There are no normal, roughness,
  metalness, AO or height maps anywhere in this pipeline, and none
  are claimed** — surface detail is carried by geometry and per-piece
  tone variation.
- Lighting: one directional sun driven by the profile `time`
  (18.2 = dusk here) and at most **8 point lights**, created only for
  entities whose name starts with `Lamp`, ends with `Head`, and whose
  emissive sum exceeds 3 (`Engine/View/src/RenderSceneBuilder.cpp`).
  This scene uses exactly 8: two wing lanterns per side, the pavilion
  door lamps and the portico lanterns. All other lanterns are
  emissive-only.
- Sky is a flat environment clear colour (`sand` here); the sunset
  gradient is backdrop band geometry. The cine pass
  (`KIMIA_CINE=1`) adds soft shadows, SSAO, height fog, bloom, planar
  reflection and ACES (`Documentation/SunsetBenchmark.md`).
- Cameras: profile styles `orbit`/`chase`/`broadcast`; deterministic
  framing via the bench pin (`KIMIA_BENCH_YAW/PITCH/DIST`); first-
  person/follow walking via the agent walker (`Documentation/
  AgentWalker.md`).
- Field size is clamped to 4–80 m by the profile loader; this court
  is 56 × 40 m.

## Authored meshes (`assets/zorah/`)

| mesh | construction | segments |
|---|---|---|
| `column.obj` | lathe: plinth mould, tapered shaft, 18-flute modulation, capital rings | 18 |
| `dome.obj` | lathe: ribbed dome profile, 16 ribs | 96 |
| `drum.obj` | lathe: window drum with moulded base/cornice | 48 |
| `amphora.obj` | lathe: pointed-base jar with flared rim | 16 |
| `statue.obj` | lathe: robed figure on a socle | 18 |
| `finial.obj` | lathe: gilded temple finial | 16 |
| `bowl.obj` | lathe: offering/lamp bowl with foot | 18 |
| `drumbit.obj` | lathe: grooved fallen column drum | 20 |

## Numbers (measured, this sandbox, software rasteriser)

| metric | value |
|---|---|
| entities | 2,236 |
| draw objects | 2,249 |
| triangles / vertices | 200,444 / 144,828 |
| point-light heads (`Lamp*Head`, hot) | 8 (engine cap) |
| authored meshes | 8 OBJ+MTL pairs |
| bench frame time (800×450, cine, llvmpipe) | ≈3.4–8.3 s/frame across runs (CPU variance; not a GPU figure; latest detail-pass run 4.1 s) |

## QA actually performed

- Bench renders in **published (`--play`) mode** so the profile dusk
  sun applies (editor mode renders a higher, flatter sun — the two
  paths differ and both were inspected):
  hero axis view and an elevated three-quarter through the arch.
- First-person agent walks: spawn vista, portico close-up (flutes,
  capitals, statues, door), arcade interior along the colonnade,
  pool-edge elevation, fallen-drum close-up.
- Defects found by inspection and fixed during the pass: pavilion
  lamps initially named so the engine's `Head` suffix rule missed
  them; a submerged pool medallion intruding into the first-person
  view at the steps; profile weather reading `RAIN WET` in the HUD
  (now dry); sun disc occluded by the west wing (moved); arcade back
  walls darkened for depth.

## Known limits (honest)

- The sun is frontal-left from the hero camera, so dome ribs read
  subtly at distance; they are clear at mid range and in the app's
  dusk grade.
- Sphere foliage shows segment banding at very close range.
- Sky-band seams can be caught at extreme wide angles; the bands are
  flat backdrop geometry, as in Sunset Street.
- No GI/SSR/probes exist in the engine; reflections are the cine
  planar pass. Nothing unsupported is presented as present.

## Rebuild, render, walk

```sh
python3 Tools/build_zorah_court.py      # rewrites the world + meshes (deterministic)
mkdir -p build/zorah-hero
KIMIA_CINE=1 KIMIA_BENCH_YAW=0 KIMIA_BENCH_PITCH=0.01 KIMIA_BENCH_DIST=48 \
  ./build/bin/kimia_bench_frame Worlds/zorah_court.kimia 800 450 12 85 \
  --play --assets . --dump build/zorah-hero

./build/bin/kimia_world --port 18231 --bind 127.0.0.1 \
  --world Worlds/zorah_court.kimia --assets . --width 960 --height 540
python3 Tools/kimia_agent.py --url http://127.0.0.1:18231 start
python3 Tools/kimia_agent.py --url http://127.0.0.1:18231 camera --mode first
python3 Tools/kimia_agent.py --url http://127.0.0.1:18231 goto --at=6.2,-15
python3 Tools/kimia_agent.py --url http://127.0.0.1:18231 screenshot --out view.jpg --wait 2
```

Delivered frames: `images/zorah-court-frame.jpg` (hero axis, detail pass),
`images/zorah-court-aerial.jpg` (elevated three-quarter),
`images/zorah-portico.jpg` (first-person portico close-up with banners),
`images/zorah-fountain.jpg` (pool fountain close-up).
