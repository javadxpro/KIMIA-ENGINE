# Cine finishing pass (KIMIA_CINE=1)

The twelve-item finishing track for Street League / Map 3 (the
KoocheAbuzar crossroads), applied to the live capture path. Turn it on
with `KIMIA_CINE=1` next to the other image-tech envs
(`KIMIA_TEXTURE_UPSCALE`, `KIMIA_TEXTURE_SHARPEN`, `KIMIA_EDGE_SMOOTH`,
`KIMIA_FRAME_GEN`). Everything defaults OFF: a scene built before this
pass renders byte-identically, and the full test suite guards that.

Lighting first, car second — as requested: a great model in flat light
still looks fake, so the sun, shadows, fog and finishes landed (and
were frame-verified) before the detailed car was modelled.

## The twelve items, as implemented

1. **Procedural noise** — world-space two-scale breakup (large soft
   blotches + fine grain, dominant-plane projection, so it cannot tile
   or swim) multiplies the albedo of textured AND flat surfaces.
   `CinePost.h proceduralDetailFactor`, strength `scene.proceduralNoise`.
2. **Normal mapping** — per-pixel shading-normal perturbation from the
   albedo height gradient (3→6 texel samples), so cracks catch the
   light; a real tangent-space normal texture (`RenderObject.normalTexture`,
   sampled raw, never sRGB-decoded) wins when an object carries one.
   GL mirrors it with Mikkelsen's derivative perturbation.
3. **Roughness mapping** — authored `wet` (entity field, IO keyword)
   drives dry (~0.85) → wet (0.2) → puddle (0.10 floor, near-mirror
   with item 8) from one low-frequency world mask, and darkens puddle
   albedo. Court `wet 1`, Ground `wet 0.6` in kooche_abuzar.kimia.
4. **SSAO** — screen-space, 8 hemisphere taps against the depth buffer
   (`applySsao`), normals oriented to the camera; darkens corners,
   contacts and wheel arches.
5. **Soft directional shadows** — the software rasteriser gains a real
   1024² shadow map (same scene-bounds fit as GL) with 5×5 PCF and a
   slope-scaled bias; the sun is pinned to **14° elevation** (profile
   azimuth kept) so shadows stretch long. The builder's blob discs are
   dropped while it is on.
6. **High-poly car** — `Tools/build_street_car.py` generates eleven
   part meshes under `Worlds/car/`: lofted body shell, glasshouse,
   roof+pillars, grille, chrome (slats/bumper strips/exhaust), bumper
   volumes with wheel-arch liners, head/tail lamps, mirrors, lathed
   tyres (centre groove) and symmetric five-spoke rims. Car1's seven
   cube parts are replaced by 17 entities. Car2/Car3 remain cubes.
7. **Clearcoat** — a second GGX lobe (`Pbr.h clearcoatRadiance`, F0
   4%, coat roughness follows the base down) over the paint; entity
   keyword `coat`. Mirrored in the GL shader.
8. **Planar reflection** — the mirrored world is rendered once
   (winding swapped, other cine features off for cost) and ground
   fragments project into it, blurred by roughness, Fresnel-weighted;
   entity keyword `refl` (Court 0.38, Ground 0.30). Fragments whose
   projection leaves the mirrored frame are left alone.
9. **Height fog** — density falls off with ray height (murk hugs the
   ground), fog colour forward-scatters toward the sun colour when
   looking into it. Light shafts are approximated by that sun-tinted
   forward scatter, not volumetric ray marching.
10. **Motion blur** — per-object screen velocity (object velocity
    minus camera velocity, so a tracked subject stays sharp while the
    road smears), depth-rejected taps, magnitude clamped; absurd
    velocities (camera cuts) are refused. Ball velocity is real
    physics; character velocities are tracked frame-to-frame (the
    editor exposes no squad-velocity getter).
11. **Emissive bloom** — only pixels whose LINEAR radiance exceeded
    1.0 before tone mapping feed a quarter-res blurred halo (lamps,
    headlights, taillights). A bright-but-legal white wall blooms not.
12. **ACES** — already the final step of both backends
    (`ColorPipeline.h`); the cine preset adds exposure just before it
    and the deepened golden-hour sun colour, so highlights roll into
    sunset instead of clipping.

## Brazil advanced finishing extension

The Brazil map also carries the advanced-materials pass from
`Advanced_3D_Rendering_Techniques.md`. The original twelve items stay
the foundation; the extension adds material response, motion in the
world, a display-space finishing stack and match-linked effects.

- **Sheen and subsurface wrap** — `Pbr.h sheenRadiance` adds the
  albedo-weighted cloth rim and `sssRadiance` wraps light past the
  terminator with a small back-scatter term. Both run for the
  directional light and for point lights in the software renderer and
  are mirrored in GLSL. Entity/render-object fields and IO keys are
  `sheen` and `sss`; both default to 0, so older worlds are unchanged.
  In Brazil, the player and squad slots use `sss 0.55 sheen 0.50` and
  the ball uses `sheen 0.25`.
- **Hemisphere ground bounce** — `RenderScene.ambientGround` blends
  the flat ambient by surface orientation (down-facing surfaces take
  the warm sand colour, up-facing surfaces take the sky scalar). The
  cine app preset sets it to `(0.22, 0.155, 0.08)`; a zero vector keeps
  the previous flat-ambient path. GLSL mirrors the blend with
  `uAmbientGround`.
- **Wind sway** — `CinePost.h windOffsetAt` displaces vertices by
  world height, so bases stay planted while flags, umbrella canopies
  and palm crowns travel. A slow gust term keeps neighbouring objects
  out of phase. The software rasteriser and GLSL vertex shader use the
  same formula; `RenderSceneBuilder` feeds it from `editor.fxTime()`.
  Brazil assigns `wind 1.0` to wall flags and umbrellas, `0.8` to
  corner-flag cloth and `0.55/0.45` to palm crowns.
- **Water motion** — for reflective objects only, the procedural
  detail coordinates drift with `scene.timeSeconds`
  (`x += 0.35t`, `z += 0.22t`) in both software shading sites, so the
  ocean/foam breakup moves instead of looking printed on. The ocean
  planes keep their authored reflection weight.
- **Finishing stack** — after motion blur, SSAO and bloom, and only
  when the cine preset has enabled procedural noise, the software
  path applies `applyColorGrade` (saturation 1.11, warm shadow tint
  0.042), `applyLensFlare` (0.16; warm sun glow plus a faint cool
  ghost, suppressed when the projected sun is well outside the
  frame), `applyChromaticAberration` (0.9 px), `applyVignette`
  (0.18), animated `applyFilmGrain` (0.018, seed from
  `timeSeconds * 24`) and 4×4 Bayer `applyDither`.
- **Real lamp light** — hot `*Lamp*Head` emissives now also emit a
  warm `PointLight` (emissive ×1.6, radius 11) through the renderer's
  fixed eight-light budget. Cooler heads remain emissive-only.
- **Match FX** — `World::updateMatchFx` is the living layer between
  the simulation and the picture: hard ball-ground impacts raise
  sand-coloured dust scaled by impact velocity; sprinting at the
  player's feet puffs dust in Play; a goal kicks a damped net spring
  (`-110·disp − 9·vel`) on the correct `NetGoalS/N` set, makes the
  sideline fans jump for 2.4 s and adds a decaying camera-shake
  envelope that `CameraController` merges with the Gamebreaker shake.
  Rest transforms are captured on first use, so springs and crowd
  bobbing return exactly home.

### Brazil map material/dressing evidence

`Tools/build_brazil_street.py` deterministically rebuilds
`Worlds/brazil_street.kimia` with **788 entities**. Besides the
material assignments above, the six goal-frame pieces are rusted
(`rough 0.72`, `metal 0.55`, brown-orange albedo), and the map gains
51 dressing entities: wall posters, graffiti stripes, bottles/cans/
cardboard clutter, four emissive cloud clusters and two wet foam
lines. Two live frames three seconds apart changed 28.83% of pixels
in the far-wall flag band, confirming the wind term on screen rather
than only in unit tests.

## Honest approximations / limits

- Software-capture path only for the post passes (SSAO/bloom/motion/
  planar reflection). With `KIMIA_CINE=1` the app forces the software
  path; the GL per-pixel terms (noise, normals, wet roughness,
  clearcoat, height fog, PCF radius, exposure) are mirrored in the
  shader, but GL gets no normal-texture slot and no post passes.
- The reflection sample is the mirrored render (display-encoded,
  sRGB-decoded back to linear) — one extra render per frame.
- Height samples use nearest-neighbour texels (the software sampler
  is nearest by design), so normal detail still sparkles more than a
  bilinear+mip path would; strength is tuned down for it.
- Frame cost on this sandbox is several seconds per 800×450 frame
  (shadow map + mirrored render + post). The preview is a slideshow
  with `KIMIA_CINE=1`, smooth again without it.
- The Brazil extension is intentionally approximate: sheen is a
  retroreflective rim lobe (not a fibre model), SSS is a
  terminator-wrap plus back-scatter term (no thickness/transmission
  solve), wind is a height-weighted vertex sway (no cloth or foliage
  simulation), the lens flare is a two-Gaussian display-space cue,
  and the finishing stack runs only on the software capture path.
- Car placement: the authored Car1 slot sat behind the south
  perimeter wall (invisible from the court). The detailed car stands
  on the apron behind the north goal, inside the wall, facing +X —
  same car, visible in play.

## Frame evidence

`images/crossroads-cine-frame.jpg` — Map 3 at golden hour with the
cine pass on: 14° sun, long soft shadows, wet reflective asphalt,
blooming lamps, the detailed red car behind the far goal.

`images/brazil-street-advanced-frame.jpg` — Brazil Street in live
play with the extension on: sprinting posed players, animated flags,
warm sand bounce, restrained flare/vignette/grain and the graded
golden-hour finish. The frame is a local verification artifact;
`images/` is intentionally not committed.
