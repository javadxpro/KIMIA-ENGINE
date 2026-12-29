# KIMIA-ENGINE Documentation

> **خلاصه:** این پوشه کل مستندات پروژه است — از نو و بر اساس کد فعلی
> موتور نوشته شده است. هر سند با یک خلاصهٔ فارسی کوتاه شروع می‌شود و
> متن اصلی انگلیسی است (هم‌سبک کامنت‌های کد). برای شروع،
> `GettingStarted.md` و بعد `Architecture.md` را بخوانید.

This folder is the project's complete documentation set, rewritten from
scratch against the current code (post stage 47). Every document opens
with a short Persian summary (خلاصه), followed by the English body that
matches the codebase's comment convention.

## Contents

| Document | Covers |
|---|---|
| [Architecture.md](Architecture.md) | Module map, layering, data flow, conventions |
| [GettingStarted.md](GettingStarted.md) | Building, running, testing, tooling |
| [Scene.md](Scene.md) | Scene data model and the `.kimia` world format |
| [Assets.md](Assets.md) | Asset pipeline, formats (KNG/KWG/KCHAR/KANIM), validation |
| [Rendering.md](Rendering.md) | Renderer, view/scene building, KGL manifests, known limits |
| [Physics.md](Physics.md) | Physics world, characters, raycasts, documented limits |
| [Animation.md](Animation.md) | Skeleton/animation runtime: gait, foot lock/IK, warping, profiles |
| [WorldEditor.md](WorldEditor.md) | WorldEditor, play mode, character motor, AI/logic surface |
| [StreetIran.md](StreetIran.md) | The shipped street-football games and worlds |
| [Platforms.md](Platforms.md) | Windows, Android, Termux, WebGL, PS4 status; CI policy |
| [Performance.md](Performance.md) | Budgets, job system, benchmark tools, quality profiles |
| [Testing.md](Testing.md) | Test suite layout, how to run, fixtures |

## Standup folder — time-bound reports

[`stand up/`](stand%20up/README.md) holds dated, now-bound material:
status snapshots and reports — currently the
[Roadmap](stand%20up/Roadmap.md) and dated status reports. These are
expected to age. The permanent, always-current reference set is the
table above; when code changes, update those documents in place.

Root documents: [`../README.md`](../README.md) (project overview),
[`../CHANGELOG.md`](../CHANGELOG.md).

Agent/developer skill: [`../skills/kimia-engine-dev/SKILL.md`](../skills/kimia-engine-dev/SKILL.md).

## Conventions used in these documents

- **Verified vs. unverified** is called out explicitly. The native C++
  test gate is the reference; the WebGL/device path is not gated by it.
- Numbers (test counts, benchmark timings) are dated measurements, not
  guarantees; benchmark ratios within shared-machine noise are labelled
  as such.
- Known limitations are documented per subsystem instead of being
  hidden — see especially [Physics.md](Physics.md) §Limits and
  [Animation.md](Animation.md) §Limits.
