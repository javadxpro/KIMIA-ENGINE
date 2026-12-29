# Rendering and View

> **خلاصه:** فریم در View (`RenderSceneBuilder`) از snapshot دنیال
> مونتاژ می‌شود و به Renderer می‌رسد. کاراکترهای اسکین‌شده با
> `posedCharacterMesh` پوز می‌گیرند و به‌صورت مش‌های جدا رندر
> می‌شوند. محدودیت‌های فعلی رندرر (آسمان، نورها، متریال) صریحاً
> پایین ثبت شده‌اند — ادعای قابلیتِ ناموجود ممنوع است.

## Frame assembly (View)

`RenderSceneBuilder` turns a `WorldEditor` snapshot into a
`RenderScene`: static entities become instanced objects; characters are
posed through `posedCharacterMesh` (full skin matrices computed in
World/Graphics) and drawn as skinned meshes; the editor's animation
debug overlay (plant/target/warp markers and, since stage 47, knee,
surface-normal-tip, and pole-tip markers) is emitted here when
`animDebugDraw` is on. Camera control and input routing live beside it
(`CameraController`, `InputRouter`).

## Backends (Renderer)

- **D3D11** (`D3D11Renderer`) and **EGL/GL** (`EGL`, `GLFunctions`)
  backends with a shared `GpuMesh` upload path.
- Software-rendering path with adaptive quality scaling
  (`AdaptiveSoftwareQuality`) and software culling — the reference for
  low-end/device runs.
- Post: `CinePost` (cinematic grade), `ColorPipeline`, frame
  interpolation/generation stages. The standalone software
  `Raytracer` (`kimia_raytrace_cli`) is a separate tool, not the game
  renderer.

## Current renderer limits (explicit)

These are properties of the shipped renderer, recorded so content and
tests do not assume more:

- Sky is a clear colour only (no skybox/cloud pass in the world path).
- At most **8 point lights**, recognised only on entities named
  `Head` whose emissive sum exceeds 3, plus **one** directional sun.
- Entities are cube/plane/sphere primitives or a `meshfile`; materials
  are scalar (`color`, `rough`) plus an optional painted texture
  (`map_Kd`). There is no SSR, light probe, IBL, or GI pass.

## KGL: manifests and the test DSL

KGL (`Engine/KGL`, tools `kimia_kgl` / `KTests`) is the project's
manifest language frontend: `.kgame` files declare a game (currently
the Street Iran web target), and `.kgltest` suites are executed by the
standalone `KTests` runner — the CMake `check` target invokes it, and
CTest is not used by this project. Validate with:

```sh
./build/bin/kimia_kgl validate Games/street_iran.kgame --root .
```

A `.kgltest` suite runs trusted developer commands; it is a test DSL,
not a sandboxed gameplay language. Do not claim a new target/world is
supported by KGL without engine support and a real test behind it.

## Frame capture for visual checks

`kimia_bench_frame <world> <w> <h> <frames> <quality> --play --move
--dump <dir>` writes per-frame JPGs; stage captures used for docs live
under `images/` (e.g. `kchar-anim47-steps.jpg`).
