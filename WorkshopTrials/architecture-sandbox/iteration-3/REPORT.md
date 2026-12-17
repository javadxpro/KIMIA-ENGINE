# Architecture sandbox — iteration 3

## Engine-first changes

- `kimia/Architecture.h` and `Architecture.cpp` expose reusable, UI-independent plans for quadratic Bézier wall segments, straight stairs and opening walls, plus atomic creation of their KIMIA scene assemblies. Existing studio routes delegate to these APIs.
- `Scene::clone()` now carries the handle high-water mark even when the last entity was deleted or the handle space exhausted. `restoreSnapshot()` preserves the higher of the current and snapshot allocation counters. `SceneIO::saveExact()` adds round-trip precision while the existing serialized output remains unchanged.
- `SceneHistory` stores scene transactions and checks precise scene signatures before restore to avoid overwriting an out-of-band edit. It retains at most 32 entries under an approximate 32 MiB history budget; if a snapshot cannot be retained, editing still works and the UI reports the limit. It is not a hard cap on process memory. History is scene-only and not a collaborative revision protocol. Loading, changing stage or starting play clears it.
- Studio routes integrate history for architecture construction, individual and group transformations, cut, group/ungroup, duplicate, rename, delete and relevant object controls. Existing Workbench actions outside this list may invalidate history; they are not automatically covered.
- Arbitrary existing ungrouped entities can be multi-selected (2–128 per command), grouped with persistent tags, ungrouped, moved or deleted as a group. Reserved names, duplicate names and objects already in an architecture group are refused.
- An opening can replace an existing upright, plain cuboid (yaw allowed). Its color, roughness and metalness transfer to the new pieces. It deliberately rejects tagged, textured, imported, component-bearing, tilted and gameplay entities. The original entity name disappears and external name references are not rewritten; the UI confirms this before the operation. Undo restores the original scene.
- A POST project-import route reads up to 32 MiB, checks a supported `.kimia` header and loads into memory only after successful parsing. It leaves the configured save path unchanged and clears edit history. It does not package referenced assets and the underlying reader remains tolerant of some unknown data. Its route is POST-only and shares the same origin protection as other mutating endpoints.
- The architecture UI now uses engine history, supports multi-selection/grouping, cut-opening and loading a local `.kimia` file, and lets text inputs handle their native Ctrl+Z.

## Testing

- Red/green checks covered extraction of the engine API, clone identity, precise snapshot serialization, history transactions, arbitrary grouping, cut-opening, oversized history behavior and project import.
- Final native aggregate: **992/992** tests passed. EGL/OpenGL checks without a driver and checks requiring optional external assets were skipped; this is not a GPU validation.
- `Tests/ArchitectureUiTests.cjs` ran against an isolated KIMIA server with jsdom: grouping/ungroup, cut/undo, measurements, stairs, curve, group delete/undo/redo, PBR editing, file import and bad-file preservation, search and keyboard behavior. It is simulated DOM, not a real browser.
- `Tests/test_architecture_http.py` ran on a disposable project and exercised geometry, materials, grouped movement, save/load and a 128-part curve. Under concurrent native tests, the last run took about 0.46 seconds for that operation on a small scene; it is not a capacity benchmark.
- Build, JS syntax and `git diff --check` passed. A one-shot build command reached its time limit while compilation continued; its log subsequently showed all 50 build steps complete, and the final rebuild and tests passed.
- The live previous session was exported to `projects/iteration3-20261204-080128.kimia` and used as the new preview's starting copy. Earlier preview sessions remain open and do not synchronize with it.

## Remaining boundaries

Not yet a complete professional architecture editor: general Boolean cutting, structural floor/roof tools, terrain, advanced material/asset workflows, interactive first-person/fly camera, semantic floor management, collision aligned to rotated visual walls, and comprehensive history for every editor subsystem remain unfinished. Preview access is unauthenticated at the proxy layer and requires a trusted environment.
