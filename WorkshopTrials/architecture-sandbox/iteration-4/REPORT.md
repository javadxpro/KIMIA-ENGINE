# Architecture sandbox — iteration 4

## Scope

Added persistent named architecture levels to KIMIA WorldData/WorldEditor and WorldIO, then connected them to the existing engine-backed architecture viewport. Old projects without level records remain supported. The `.kimia` file stores level records in comments and membership in scene entity tags. Levels use stable string identifiers, finite elevations within ±1,000,000 metres, a 256-level project limit and validated names. Assignment validates the whole batch before applying tags (1–128 unambiguous, unprotected objects). Removing a level removes its membership tags, not geometry. Create/update/delete clear scene history because scene snapshots do not include world metadata; assignment and construction remain undoable scene changes.

Selecting a level sets the drawing elevation; new walls, floors, boxes, openings, curves and stairs join it automatically. Membership is independent of physical height, so changing the base or editing the level does not move objects. The level filter affects the list, not visibility in the viewport. Cutting a simple existing wall preserves its valid level tag; other restrictions on cut opening remain in force. ID allocation also avoids colliding with tags already present in the scene.

## Tests

- Red/green tests for persistence, malformed/duplicate level records, non-finite input, limits, failed import preserving the current world, assignment atomicity/undo, construction on a level, and cut-opening preservation.
- Full engine suite: **998/998 passed**. GPU/EGL and optional external assets were skipped by the existing suite.
- `Tests/ArchitectureUiTests.cjs`: jsdom integrated with the real HTTP API and a disposable project; checks level creation, automatic membership, multi-assignment, filter, undo/redo, import and deletion alongside existing tools.
- `Tests/test_architecture_http.py`: passed against the disposable server, including a 128-part operation.
- JavaScript syntax and `git diff --check` passed. No real browser/GPU interaction was verified in this environment.

## Preview and safety

The new preview uses `WorkshopTrials/architecture-sandbox/projects/iteration4-20261205-102010.kimia`, created exclusively from an export of the live iteration-3 preview. Its initial SHA-256 was `e9e507c187a6157ce7df16f18f8e6afb8935344079241ff963ef542ab5f6d901`; HTML, level API, JPEG and equality of initial exported scene were checked. Previous previews were not restarted or modified. The proxy is not independently authenticated: anyone who can access a preview can edit and save its project.

This is still not a complete professional architecture editor: levels do not automatically generate slabs or basements, move members with elevation changes, or hide geometry; arbitrary Boolean cuts and real browser/GPU verification remain future work. See `Documentation/WorldEditor.md` for operational details and limitations.
