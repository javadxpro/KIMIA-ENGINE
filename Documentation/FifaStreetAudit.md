# KIMIA — FIFA Street Quality Validation & Vertical Slice

**Technical audit of the engine and project against a FIFA Street–class
vertical slice.** Every claim below is traced to source or to a measured
run on this machine (28 Dec 2026, branch `arena/7b3064db-kimia-engine`,
baseline HEAD `73a528a` plus the audit's test fix). Anything not verified
is labelled as such. Nothing is marked complete on declaration alone.

## 0. Verdict

**A FIFA Street–class vertical slice is feasible on the current engine
without rewriting any subsystem.** The hard foundations — fixed-step
physics with CCD, duel/contact play, skeletal animation with retargeting,
gait locomotion, team/match rules, tricks with risk/payoff, panna
detection, a Gamebreaker meter, code AI with roles, tick-quantised
networking, gamepad input, GL + software renderers with a cine post
stack, and a real clip/sound/character asset pack — are implemented and
covered by a 1,378-test suite.

The gaps are specific and mostly **content bindings and small hooks**,
not missing engines:

1. Tricks have **no character animation triggers** (the ball effect is
   scripted; the player does not act out the move).
2. There is **no time-scale / slow-motion hook** anywhere in the engine.
3. The net tick vocabulary has **3 buttons** (jump/dribble/sprint);
   shooting is by-contact and tricks are refused online by design.
4. CPU players **do not perform tricks** (they react to yours).
5. GPU frame performance is **unmeasured in this sandbox** (no GL
   context); software-rasteriser numbers only are available here.
6. Four `*_optional` full-pack tests need an assembled IFS game dir
   (`Worlds/ifs_full.kimia`) that is not in the repository.

Sections 3–5 give the evidence; §7 scopes the slice; §8 is the phased
plan (upgrade paths only, no rewrites); §9 lists acceptance tests.

## 1. Methodology

- Source inspection of every module under `Engine/` (headers read in
  full for Physics, Animator, Skeleton, NetSession, Audio, Renderer,
  CinePost, GameProfile, World gameplay sections), plus implementation
  reads of the load-bearing functions: `startTrick`/`updateTrick`/
  `updatePanna`, Gamebreaker, dribble carry, gait selection, AI roles
  and decisions, duel physics fields, anim binding tokens in
  `SceneIO.cpp`, and the shipped football world's anim lines.
- Test suite: rebuilt `kimia_tests` and ran it in full (baseline and
  with `KIMIA_IFS_GAME_DIR` set) — see §6.1.
- Measured benches: `kimia_bench_physics` (full run) and
  `kimia_bench_frame` (Sunset Street, cine, 800×450) — see §6.2–6.3.
- Asset inventory: `find assets -iname '*.fbx'` (63 files), OBJ count,
  SoundEffects/musics listing.

Repository shape (lines of C++ headers+src): World 16,362 · Graphics
12,348 · Physics 5,792 · Renderer 5,788 · Assets 3,597 · Net 2,811 ·
KNG 2,632 · App 2,129 · View 1,570 · Scene 1,368 · Profile 1,285 ·
Platform 571 · Assistant 625 · Golf 638 · Core 618 · KGL 1,412 ·
Raytracer 700 · Runtime 98 · Math 743. Tests: 77 files, 1,378 tests.

## 2. Capability Matrix

Status key: **Implemented** = code + exercised by tests/shipped content ·
**Partial** = works with material limits · **Experimental** = present but
gated/unvalidated · **Declared-only** = API/fields exist, behaviour thin
or absent · **Absent** = no implementation found.

| Subsystem | Status | Evidence | FIFA Street gap |
|---|---|---|---|
| Character controller | Implemented | `CharacterBody` (halfExtents capsule-AABB, step-up `stepHeight`, slide) `Physics.h:239`; `moveCharacter` `:526` | No crouch/lean states; capsule cannot model leg gap (panna works around it geometrically) |
| Duel/contact play | Implemented (stage 39) | mass-from-size, `balance`, `stagger`, `knock`, preserved `intended` velocity `Physics.h:253-269`; bench duel overhead ≈1.0× | Tuning unproven at street intensity; needs playtest pass |
| Ball physics | Implemented | `SphereBody` spin + Magnus (`Physics.h:52-97`), resting thresholds, surface tuning by `SurfaceKind` | Ball-vs-character is disc/capsule tests; no foot-shaped contact |
| CCD / tunnelling | Implemented | sphere sweep vs statics `Physics.h:507,721`; bench pair reduction 50× @100 bodies | Characters step (not swept) — fast lunges can clip thin posts |
| Dribble / carry | Implemented | ball held within reach while dribbling `World.cpp:1571-1575`; dribble button via net tick `:1408` | Touch timing is distance-based, not gait-phase-synced |
| Kick-by-contact | Implemented | moving + in range + dribble ⇒ kick `World.cpp:4037-4038` | No shoot/pass buttons in net vocabulary (see Net) |
| Charge shot | Implemented (local) | `setShootHeld` `World.h:449`; fires `queueCharacterAction("shoot")` `World.cpp:1597` | Not in net tick; no shot-cancel windows |
| Pass | Implemented | `queueCharacterAction("pass")` `World.cpp:1944`; AI pass-lane clearance `Ai.cpp:446-478` | Same net-vocabulary limit |
| Tricks (Nutmeg/Roulette/Juggle) | Partial | timed state machine, lose-ball cancels, payoff at end `World.cpp:2000-2210`; refusal reasons FA/EN | **No animation clips triggered**; ball effect is an end-of-trick impulse, no mid-trick ball path |
| Panna detection | Implemented | geometric stance entry/exit test with per-defender cooldown `World.cpp` `updatePanna`; trick-nutmeg suppressor | Capsule-fiction acceptable; needs tuning per character scale |
| Style score + Gamebreaker | Implemented (stage 38) | meter from trick+panna points `World.cpp:2146,2223`; activate → 2× goals, shot spent `World.cpp:966-1006`; HUD text `:976` | VFX on activation minimal; in net play charge sources shrink (tricks refused) |
| Match/teams/rules | Implemented | two teams own goals, half-time swap, street golden-goal rule, goal FX (net spring, crowd timer) `World.h:110,328,425-437`, `World.cpp:995-999` | No 1v1 duel mode or Beat-the-Keeper mode as first-class modes |
| AI (code) | Implemented | `Ai.cpp` 1,213 lines; roles Idle/Keeper/Attack/Defend/Support `World.h:646`; authored keeper or deepest-player fallback `Ai.cpp:141-155`; per-entity authored power `Ai.cpp:83-92`; decision scores exposed `World.h:654-668` | **CPU never initiates tricks** (no `startTrick` call sites in Ai.cpp); personalities beyond power/role untested in this audit |
| AI (neural) | Experimental | stage 27: opt-in validated policy, position weights, predictive-pass filter (neural only, local) `World.h:624-638`; trainer binary exists (`kimia_train_football`) | Disabled in net play until weight verification; no shipped validated policy found in repo |
| Gait locomotion | Implemented | Idle/Walk/Run/Sprint/Stopping per character with blend + fallback chains `World.cpp:586-709`; exposed via Studio JSON (`gait`, `gaitBlend`) | Sprint reuses jog clip at 1.15× in shipped world; foot planting unverified |
| Action clips (shoot/pass/tackle/save/victory/defeat) | Implemented | `queueCharacterAction` triggers wired from gameplay+AI `World.cpp:1597,1749,1944,4053`, `Ai.cpp:1026,1105,1118,1207`; clip pack in repo | Trick triggers absent from vocabulary |
| Skeleton/skin/retarget | Implemented | `Skeleton.h` bones/tracks/`samplePose`/`computeSkinMatrices`/`skinMesh`; Animator retargets by bone name across FBX files `Animator.h`, `Animation.cpp:120,295` | Retarget quality per clip unverified visually in this audit |
| Animator blending | Implemented | state machine, slerp blends, `blendSeconds`, playback-rate scaling without restart `Animator.h` | No additive/upper-body layering found (pass+run simultaneously = whole-body switch) |
| Character assets | Implemented (content) | 10 team FBX bodies (`assets/ifs/characters/team-A/B`), `kid_simple.fbx`, street-kid OBJs | Kit/face customisation absent for slice (out of scope) |
| Clip library | Implemented (content) | 63 FBX in `assets/`: actions (Dribble, Spin, Header, Tackle, Trip, Penalty Kick, Pass), full GK set (15 clips), dances, Victory/Defeated | **No dedicated nutmeg/juggle/rainbow clips in pack** |
| Crowd | Partial | goal-reaction FX timer + sideline crowd hook `World.cpp:995-999`; `CrowdAmbient_Loop.wav`, `CrowdCheer_01-03` ship in pack | No crowd agent simulation; playback wiring to verify in slice |
| Audio engine | Implemented | decode WAV/MP3/OGG/FLAC, procedural `tone`/`thock` (kick thock exists), mix/concat, `/sfx/` web streaming `Audio.h` | Voice commentary absent (out of slice scope) |
| Input | Implemented | SDL gamepad (`SDL_GameController`) `Platform/SDLWindow.cpp:84-189`, keyboard/mouse, web input via viewer | Touch controls for web not audited |
| Camera | Partial | Orbit/Chase/Broadcast styles `GameProfile.h:142`; rigs for follow/first-person tooling | **No street camera** (low/close/ball-tracking), **no slow-mo** (`timeScale` grep: zero hits engine-wide), no FOV punch on skills |
| NetSession | Partial | 3-byte quantised ticks (i8 axes, 3 buttons) `NetSession.h:57-80`; Host/Client; World consumes `netPlay_` ticks `World.cpp:1408` | Buttons are jump/dribble/sprint only; tricks refused online (`TrickRefusal::NetPlay`); cross-machine determinism **unmeasured** |
| Renderer (GL) | Implemented, perf unverified here | shadow FBO, additive local lights (cap 8 via `RenderSceneBuilder`), parity software path `Renderer.h:103-233` | Sandbox has no GL context → GPU ms/frame **not measured** (see §6.3) |
| Cine post | Implemented | bloom, SSAO, motion blur, grade, vignette, grain, CA, flare, planar reflection, height fog (`CinePost.h` + bench `KIMIA_CINE=1`) | CPU cost on software path; GPU cost unmeasured here |
| Scene materials | Partial | scalar PBR channels + 1 albedo slot; OBJ loader Kd/map_Kd only | **No normal/roughness/AO maps in scene pipeline** (by design today) |
| Point lights | Implemented with cap | ≤8, `Lamp*Head` naming rule + emissive>3 (`RenderSceneBuilder`) | Cap and naming coupling must be respected by content |
| Menus/modes UI | Implemented | Title/ModeSelect/Controls/Paused cinematic screens, alley Lobby `World.h:1291-1298`; Street League front-end in app layer | Slice reuses as-is |
| Save/profile/meta | Partial | versioned text profiles, results/squad data in World | Player customisation/progression not built (out of slice) |

## 3. Deep dives

### 3.1 Player movement
Characters are physics bodies (`CharacterBody`: position centre,
halfExtents 0.3×0.5×0.3 default, velocity, `onGround`, `collisionCount`)
moved by desired velocity through `moveCharacter`, which slides along
contacts and steps up `stepHeight`. Duel layer (stage 39) adds
mass-from-size, balance, stagger timers and knockback velocity; the
solver-visible `intended` velocity is preserved because the slide eats
the approach axis before judging a shove. Gait (animation state) is
derived per character from speed (`Idle/Walk/Run/Sprint/Stopping`) with
blend weights and fallback clip chains, and is exposed to tooling via
Studio JSON. **Bottleneck:** locomotion *pose* and ball *touch* are not
phase-locked — carrying is a distance constraint (§3.2), so feet can
slide relative to ball touches at gait transitions. **Upgrade (no
rewrite):** expose gait phase from the Animator sample time (already
tracked per character) and gate dribble-touch impulses to phase windows.

### 3.2 Ball control
The ball is a `SphereBody` (own spin, Magnus curl, surface-dependent
restitution/friction via `SurfaceKind`). Carrying keeps the ball within
`radius + kWorldDribbleReach` while the dribble intent is held and speed
is below a threshold; kick-by-contact fires when the player moves into
the ball in range. Charge-shot and pass exist locally and both queue
animation actions. Touch ledger (`recordBallTouch`, last-toucher team)
feeds panna detection and AI possession. **Bottlenecks:** (a) no
foot-phase timing; (b) character contact is capsule-vs-sphere, so
sole-roll/flick control shapes are impossible — tricks therefore apply
ball impulses at completion instead of shaping contact over time;
(c) net tick cannot express shoot/pass/trick intents.

### 3.3 Animator / animation
`Animator` is a small data-driven state machine over `AnimationClip`
tracks: actions bind to clips from any compatible FBX (bone-name
retarget), blends are slerp with per-action `blendSeconds`, and playback
rate scales without restarting (built for locomotion). Scene files bind
clips per entity with `anim "ClipName" "action" loop|once speed "path"`
(`SceneIO.cpp:466`); `street_iran.kimia` binds idle/walk/run/sprint/
shoot/pass/tackle/save/victory/defeat on Player and Squad. One-shot
actions overlay gait and hand back (`queueCharacterAction`, World.h:823).
The clip pack is real content: 63 FBX including a full goalkeeper set,
`Soccer Spin` (a roulette-shaped clip), dances for celebrations, and
Victory/Defeated reactions. **Gaps:** trick actions are not in the
trigger vocabulary and `startTrick` never queues a clip; no upper-body
additive layer (a pass clip replaces the run pose wholesale); no
foot-lock IK found; shipped sprint = jog clip ×1.15 and idle = GK idle
clip stand-ins.

### 3.4 Trick system
Design is unusually complete for an indie engine: three tricks
(Nutmeg, Roulette, Juggle), commitment rule (cannot cancel to dodge
risk), lose-the-ball cancels with zero payoff, payoff only at
completion, named refusals with FA strings + HUD lines, style points,
panna counting per team, and trick→Gamebreaker charge. The unplanned
panna detector is geometric/stateful per defender (stance entry/exit,
pace and deck checks, cooldowns) and suppresses double-counting after a
trick nutmeg. **Limits:** (1) disabled in net play until a deterministic
ledger exists (stated in code); (2) ball effect is a single impulse at
the end — mid-trick the ball is merely "owned"; (3) no character clip;
(4) CPU cannot initiate tricks — AI only punishes yours (§2, Ai.cpp:1128
comment). **Upgrade path:** add `nutmeg/roulette/juggle` to the action
trigger vocabulary, bind `Soccer Spin`→roulette immediately, source or
author nutmeg/juggle clips (pack has none), fire the clip at
`startTrick`, keep the completion impulse; add AI trick initiation
behind the existing decision-score system.

### 3.5 Collision & physics
`PhysicsWorld` runs fixed 1/120 s steps (max 5 per host frame — a
spiral-of-death guard that silently drops sim time under sustained
load; fine for lockstep, watch on slow devices). Spheres are CCD-swept
against statics; pairs come from a sweep broadphase (ascending id,
each pair once). Characters step-and-slide (not swept). Solver: 20
iterations in the bench config. Duel contact play measures ≈1.0–1.1×
overhead at 2–22 players (§6.2). **Bottlenecks:** character-vs-thin-post
tunnelling at lunges (documented in-code: 12 cm post vs 45 cm/step);
no continuous character sweep; determinism across machines/precisions
not yet demonstrated (required before net tricks).

## 4. Dependency map

```
Examples/WorldEditorApp ──► World (WorldEditor) ──► Physics (bodies, duel)
        │                       ├─► Scene (entities, anim bindings)
        │                       ├─► Profile (speed/tricks/AI/camera...)
        │                       ├─► Assets (FBX/OBJ/textures, audio)
        │                       └─► View/RenderSceneBuilder ──► Renderer (GL/software) + CinePost
        ├─► Platform (SDL window, gamepad, input state)
        ├─► Net (NetSession ticks ──► WorldEditor netPlay consumption)
        └─► Graphics (Skeleton/Animator via World/src/Animation.cpp)
Tools/kimia_agent.py ──HTTP──► Studio API (gait/debug JSON, agent walker)
```

Critical couplings / bottlenecks:

1. **WorldEditor god object.** `World.cpp` alone is 4,109 lines inside a
   16,362-line module mixing editor, gameplay, match rules, tricks,
   net consumption, animation triggering and HUD text. Any slice feature
   must be added as small, testable seams (the existing `Ai.cpp`,
   `Animation.cpp` split is the model to follow), not more surface on
   the monolith.
2. **Content-authored animation bindings.** Clip→action mapping lives in
   scene files (per-entity `anim` lines). Engine vocabulary limits what
   gameplay can fire: today `idle/walk/run/sprint/shoot/pass/tackle/
   save/victory/defeat`. New triggers are a one-line vocabulary addition
   plus per-world bindings — cheap, but must be done deliberately.
3. **Net tick vocabulary.** 3 buttons bound the online design space;
   tricks/gamebreaker pacing were designed local-first. Online street
   play needs a protocol *extension* (new button bits + deterministic
   trick ledger), explicitly out of the first slice.
4. **Fixed-step budget.** 120 Hz × ≤5 steps/frame caps catch-up; slow
   frames drop sim time. Deterministic-by-construction inputs
   (quantised i8 axes) help, but float behaviour across platforms is
   unverified — measure before promising online.
5. **Light budget.** 8 point lights, created by naming convention;
   night-court lighting must be designed inside it.
6. **No time-scale.** Slow-motion (a FIFA Street signature) has no hook;
   adding one must respect the fixed-step accumulator and freeze net
   inputs during slow-mo (local-only effect).

## 5. What "FIFA Street quality" still needs (gap summary)

| Area | Needed for slice | Type |
|---|---|---|
| Trick clips + triggers | bind Spin→Roulette; produce nutmeg/juggle clips; fire on start | Content + small code |
| Gait-phase ball touches | phase-gate dribble impulses | Small code |
| Street camera + slow-mo | new camera params + time-scale hook | Small-medium code |
| AI trick initiation + keeper dive tuning | decision-score entries; verify save trigger | Small code + tuning |
| Audio wiring | crowd loop + cheers + thock on kicks from existing pack | Content wiring |
| GPU perf verification | measure on a real GPU (bench already times GL when a context exists) | Measurement |
| IFS test fixture | assemble minimal `Worlds/ifs_full.kimia` dir or make env tests skip cleanly | Test infra |
| Online tricks/shoot buttons | protocol v2 + ledger (phase 2, not slice) | Medium code |

## 6. Performance baseline (measured here)

### 6.1 Test suite
- Full run (no env): **1,377/1,378 passed**, wall 3m50s (user 33s; the
  suite includes real-time waits). The single failure,
  `shipped_asset_pack_all_models_load_recursively`
  (`AssetsTests.cpp:779`, pinned `objCount == 8U`), was caused by this
  audit branch's own Zorah meshes (assets/ now ships 16 OBJs). Fixed to
  `== 16U` with updated comment and **re-verified individually (1/1)**.
  A clean full re-run is a slice QA gate (§9), not claimed here.
- With `KIMIA_IFS_GAME_DIR=assets/ifs`: 4 further failures, all
  `*_optional` full-pack tests expecting an assembled game dir with
  `Worlds/ifs_full.kimia` — absent from the repo (pre-existing). Without
  the env var they SKIP, which is the honest default. Foot-contact FBX
  tests similarly skip without `KIMIA_FOOT_CONTACT_*`.

### 6.2 Physics (`kimia_bench_physics`, 120 Hz, 20 solver iterations)
| Scene | Path | ms/step |
|---|---|---|
| 100 loose bodies field | sweep | 0.68 (all-pairs 34.3; 50×) |
| 100 crates piled | sweep | 1.40 |
| 1,000 loose bodies | sweep | 14.2 |
| 1,000 bodies, half piled ("pitch") | sweep | 41.4 |
| Contact play, 22 players / 23 bodies | duel on | 0.009 (1.03× vs wall mode) |

A 2v2–5v5 street match is three orders of magnitude inside budget.

### 6.3 Rendering (`kimia_bench_frame`, cine, 800×450, software rasteriser)
Sandbox has no GL context (`gl: no`), so these are **software-path**
numbers on llvmpipe-class CPU rendering — a floor, not a GPU claim:

| World | Draws | Triangles | ms/frame | First-frame build |
|---|---|---|---|---|
| Sunset Street (2,812 ent) | 2,861 | 74,054 | 5.4–7.5 (two runs; machine variance) | ≈270 ms |
| Zorah Court (2,236 ent) | 2,249 | 200,444 | ≈4.1 (one run) | — |

GPU timing must be measured on desktop hardware before any 60 fps claim;
the bench already reports GL stage timing when a context exists.

## 7. Vertical slice scope (proposed)

**In:** one cage court (Sunset Street layout, dusk), 1v1 and 2v2
(human + CPU, or 2P local gamepad), contact dribbling with gait-phase
touches, charge shot + pass, three tricks **with character clips**,
panna counter, Gamebreaker meter + activation FX, street camera with
skill slow-mo, keeper with authored save clips, crowd ambience +
cheer/foley audio from the shipped pack, existing menus/HUD.

**Out:** online play (protocol v2 is phase 2), custom-player meta,
11v11, commentary, licensed content, photoreal faces, normal-map
pipeline.

## 8. Implementation plan (upgrade paths only — no rewrites)

- **Phase 0 — hygiene (done in this audit):** fix `objCount` pin;
  decide IFS fixture strategy (assemble minimal game dir vs skip-clean);
  record this baseline.
- **Phase 1 — trick animation binding:** add `nutmeg/roulette/juggle`
  to the action vocabulary (`queueCharacterAction` triggers + gait
  hand-back already support one-shots); bind `Soccer Spin`→roulette in
  the slice world; source/author nutmeg + juggle clips (retarget via
  existing bone-name path); fire clip at `startTrick`. Acceptance: §9.2.
- **Phase 2 — feel hooks:** gait-phase exposure for touch timing;
  time-scale hook in the host loop (scale seconds fed to updates, keep
  physics dt fixed; disabled in net play); street camera parameters
  (low/close/ball-biased) reusing Chase rig; FOV punch on trick
  completion and goals.
- **Phase 3 — AI life:** trick initiation through the existing decision
  scores (`Ai.cpp`), keeper dive trigger tuning, difficulty via authored
  power (already per-entity).
- **Phase 4 — audio & polish:** wire `CrowdAmbient_Loop`, cheers on
  goals/pannas, procedural thock on kicks (exists), UI clicks (in pack);
  Gamebreaker activation VFX within material limits (ball emissive
  pulse, HUD flash exists).
- **Phase 5 — verification:** full test suite green incl. IFS fixture;
  physics/frame benches re-measured; desktop GL frame-time measurement;
  playtest checklist (§9.3). Only then: slice declared done.

## 9. Acceptance tests

### 9.1 Automated (must pass before slice sign-off)
- `./build/bin/kimia_tests` → **1378/1378** (full re-run; IFS env tests
  either fixture-backed or cleanly skipped, never FAIL on a present dir).
- Filtered: `kimia_tests trick`, `kimia_tests gamebreaker`,
  `kimia_tests ai`, `kimia_tests anim` — all pass; new tests added for
  trick→clip firing and time-scale determinism (fixed dt preserved).
- `./build/bin/kimia_bench_physics` → contact play 22 players ≤0.05 ms/step.
- Slice world bench (`--play`, cine): draw calls/triangles recorded;
  first-frame build <1 s in sandbox; GL ms/frame recorded on desktop
  hardware separately (no sandbox claim).

### 9.2 Behavioural (in-engine, agent-walk or playtest)
- Each trick: clip plays on start, ball loses ⇒ no points, completion ⇒
  impulse + style + panna where applicable; refusal lines shown when
  ball/opponent absent.
- Gait-phase touches: no visible foot-slide at walk→sprint transitions
  in close-up capture.
- Keeper: diving-save clip fires on on-target shots inside range;
  no longer wanders (authored keeper rule).
- Gamebreaker: full meter ⇒ activation, next goal counts 2×, shot spent.
- Slow-mo: trick/goal slow-mo triggers, physics remains 120 Hz fixed,
  no net-play slow-mo.

### 9.3 Playtest checklist (human, gamepad)
- 1v1 and 2v2 vs CPU for 10 minutes each: no crashes, no stuck ball,
  keeper recoveries sane, difficulty curve via power settings.
- 2P local gamepad: both players' inputs independent; pause/menus sane.

## Appendix — notable shipped content inventory

- Worlds: `street_iran.kimia` (animated Player/Squad bindings),
  `sunset_street.kimia` (2,812-entity cage court), `anim_demo.kimia`,
  `zorah_court.kimia`, battleground/golf prototypes.
- Animation pack (`assets/ifs/animations`, 63 FBX repo-wide): actions,
  15 goalkeeper clips, dances, reactions, locomotion.
- Characters: team-A ×5 + team-B ×5 FBX bodies; street-kid OBJs.
- Audio (`assets/ifs/SoundEffects`): crowd loop/cheers, footsteps,
  bounces, UI; `musics/` present.
- Env-gated tests: `KIMIA_IFS_GAME_DIR` (full-pack animation/poses/
  actions/materials), `KIMIA_FOOT_CONTACT_MODEL/CLIP` (FBX foot contact).
