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
- Car placement: the authored Car1 slot sat behind the south
  perimeter wall (invisible from the court). The detailed car stands
  on the apron behind the north goal, inside the wall, facing +X —
  same car, visible in play.

## Frame evidence

`images/crossroads-cine-frame.jpg` — Map 3 at golden hour with the
cine pass on: 14° sun, long soft shadows, wet reflective asphalt,
blooming lamps, the detailed red car behind the far goal.
