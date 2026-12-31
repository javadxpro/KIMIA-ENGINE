# Performance

> **خلاصه:** قرارداد عملکرد پروژه سه ستون دارد: بدون allocation در
> مسیر per-frame، بودجهٔ صریح برای کارهای سنگین (جستجوی Motion
> Matching، ‏Inertialization، ‏raycast) و پروفایل کیفیتی که هزینه‌ها
> را قابل خاموش‌کردن می‌کند. بنچ‌ها در `Tools/src` هستند و baseline
> هر مرحله در `build/bench*` ثبت می‌شود.

## Budgets and cost controls

| System | Control |
|---|---|
| Motion matching search | Hard caps: `maxEvaluations` and `budgetMs` per query (3600-entry scan measured ≈ 0.10 ms) |
| Inertialization | Per-profile bone budget (Low 24 / Medium 48 / High ∞), group-weight ordered; capture is per-transition, scratch is capacity-kept |
| Foot IK probes | One downward raycast per foot per frame, reused for support record, IK target, pelvis tilt/step detection, and debug state — no duplicate casts |
| Skinning | Job-pool parallelization only above a vertex threshold (16384); **parallel is slower on small meshes** (measured) — no speedup is claimed there. The pool path is exercised by benches/tests; shipped World posing currently skins serially (no pool is passed in) |
| Warping/matching triggers | Event-driven (actions, explicit calls), never per-frame scans |

## Allocation policy

Hot paths (per-frame animation, IK, physics, posing) reuse member
buffers; scratch vectors keep capacity across calls. New systems must
state their allocation behaviour in their module docs. The one
allocation accepted by design is on-demand caches (e.g. the motion
database per role entity), built once and reused.

## Benchmark tools

| Tool | Measures |
|---|---|
| `kimia_bench_anim` | KCHAR parse/load, pose evaluation, skinning (serial vs jobs pool), animator frame cost, validator counts, foot-slide statistics over scripted drives |
| `kimia_bench_frame` | Frame rendering/capture (`--dump` JPGs) |
| `kimia_bench_physics` | Physics throughput |

Protocol per stage: record `baseline_<commit>.txt` at the starting HEAD
**before** changing code, then compare `final.txt` after. Ratios inside
shared-machine load noise (±5–10 %) are reported as noise, not wins;
bit-identical runtime metrics are the strong no-regression signal.

Stage-47 example (vs stage-46 final `6126be4`): parse/load/skin ratios
×0.93–×1.11 (noise band), animator frame ×0.933, and the bench's
scripted-drive metrics **bit-identical** (settled walk slide 0.223 m/s,
run slide mean 2.245 m/s) — the new code paths cost ~nothing when the
drives don't exercise them.

## Quality profiles as the cost dial

Foot lock/foot IK are off at Low; inertialization bone budget scales by
profile (table in [Animation.md](Animation.md) §Quality profiles). Use
profiles to fit weak hardware instead of removing features per-machine.
Honest status: the tier selection is API-level (`setAnimQuality`) and
no shipped application changes it from the Medium default today — the
dial works and is tested, but it is not yet wired into app profiles
or settings UI.

## Profiling

`Core::Profiler` (samples + `ScopedProfile`) exists and is unit-tested,
but **no production path feeds it today** — nothing in the frame loop
or subsystems records samples, so it is not a live profiling hook.
Prefer the bench tools' printed counters (pair counts, µs/op,
settled-window statistics) over ad-hoc timing prints, and run benches
under `--sanitize` builds (see [Platforms.md](Platforms.md)) when
hunting memory errors. Wiring `ScopedProfile` into the frame loop is
future work, not current behaviour.
