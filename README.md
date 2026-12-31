# KIMIA-ENGINE

> **خلاصه:** ‏KIMIA-ENGINE یک موتور بازی C++17 است که در حال حاضر روی
> اجرای runtime انیمیشن کاراکتر (‏KCHAR/KANIM، gait کامل، ‏Foot
> Lock/IK، وارپینگ و Motion Matching) و دنیای فوتبال خیابانی
> «Street Iran» متمرکز است. گیت تست محلی ۱۴۲۳ تست را اجرا می‌کند.
> مستندات کامل در `Documentation/` است.

A C++17 game engine (19 modules under `Engine/`) with a complete
character-animation runtime and a playable street-football world.
Current status: **stage 49 complete — 1423/1423 native tests pass.**

نسخهٔ فعلی موتور: **`0.44.0`**

## Quick start

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
bash Tools/run_tests.sh                    # reference test gate
./build/bin/kimia_world_app Worlds/street_iran.kimia
./build/bin/kimia_tests foot_lock          # single-test inner loop
```

## Documentation

Start at [`Documentation/README.md`](Documentation/README.md) (index),
then [GettingStarted](Documentation/GettingStarted.md) →
[Architecture](Documentation/Architecture.md). Highlights:

- [Animation](Documentation/Animation.md) — gait, foot lock/IK,
  pelvis, warping, inertialization, motion matching, quality profiles.
- [Physics](Documentation/Physics.md) — including the explicit
  controller limits (risers, slopes).
- [StreetIran](Documentation/StreetIran.md) — shipped worlds/games.
- [Roadmap](Documentation/stand%20up/Roadmap.md) — status and honest limitations (time-bound; lives in `Documentation/stand up/`).

Every document opens with a short Persian summary (خلاصه); bodies are in
English, matching the codebase.

## Repository layout

```
Engine/        19 engine modules (Core, Math, Scene, Assets, Graphics,
               Physics, World, View, Renderer, Platform, Runtime, App,
               Profile, Net, Assistant, Golf, KGL, KNG, Raytracer)
Games/         Game manifests (street_iran.kgame) and packaging
Worlds/        .kimia world files
assets/        Characters, clips, IFS packs
Tools/         C++ tools (src/) and Python authoring scripts
Tests/         C++ test suite + KGL suite (engine.kgltest)
Documentation/ This documentation set
ThirdParty/    Vendored libraries (stb, dr_libs, ufbx)
WorkshopTrials/, Backups/   Historical experiment archives
```

## Notes

- GitHub Actions workflows are intentionally archived/disabled; the
  local gate above is the reference check (see
  [Platforms](Documentation/Platforms.md)).
- The FBX animation path was deliberately left untouched in stages
  48–49; physics gained character slope support (48) and the
  conservative rotated-collider bake (49). Documented limits are in
  the subsystem docs, not hidden (see [Physics](Documentation/Physics.md)).
