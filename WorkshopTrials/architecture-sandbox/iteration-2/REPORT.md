# Architecture sandbox — development iteration 2

## Implemented

- Wall with a centered door/window opening constructed from real independent cuboids. Wall length, thickness, height, opening width/height, sill and along-wall center are validated before mutation. This builds a new wall; it does not subtract from an existing entity.
- Quadratic Bézier wall approximated by straight KIMIA cubes. The user picks start, end, then control point. Staircase is a straight run of solid cuboid steps, with configurable total rise, width and count. Curve/stairs permit up to 128 pieces per operation as a guard, not a project-size limit. Multi-part plans are validated before creation; failure removes already-created parts.
- These assemblies get collision-avoiding persistent scene tags. Members can be moved or deleted together; individual edits still work. Duplicate retains group membership. Group deletion refuses protected or ambiguous names. Group movement checks finiteness and rolls back if a setter fails.
- The UI offers point measurement, construction-line feedback, quick elevation changes, scene search, rename, and numeric PBR roughness/metallic. Values enter the real `RenderSceneBuilder` material and persist with the world. Group translation can be undone/redone within the current browser session; membership is checked first. The rest of history remains limited, and is not collaborative.

## Verification

- Red/green tests were performed independently for wall opening (972/973 then 973/973), curve and stairs (973/975 then 975/975), PBR material (975/976 then 976/976), and grouped assemblies (977/978 then 978/978). Further renderer and group collision/protection tests brought the suite to **979/979**.
- The aggregate C++ test runner skips EGL/OpenGL cases without a driver and skips cases requiring optional external assets. The passing count does not imply those paths were exercised.
- `Tests/test_architecture_http.py` ran against a disposable copy, checking invalid inputs, opening geometry, stair geometry, group operations, PBR, save/load and a 128-piece curve. The last measured 128-piece operation took approximately 0.01 seconds on this small scene; it is not a capacity guarantee.
- `Tests/ArchitectureUiTests.cjs` used jsdom with a real disposable KIMIA HTTP server to exercise measurement, preview, elevation, opening, curve, stairs, group move/undo/redo, changed-membership rejection, material edits/undo/redo, search and Escape. This is DOM simulation, not a real-browser or GPU interaction test. The optional dependency was installed outside source control in `.local/architecture/ui-test`; invoke with `NODE_PATH` pointing to its node_modules and `ARCHITECTURE_TEST_URL` pointing only to a disposable server.
- `node --check` for page JS and test harness, Python compile, `git diff --check`, live page, rack, JPEG and exported project were checked. The original running preview and its project were not overwritten. The developed preview started from an exported copy in `projects/session-20261204-071329.kimia`; changes in the two running sessions do not synchronize.

## Boundaries

The generated curved wall is faceted, and openings are assembled from pieces rather than general Boolean editing. There is no arbitrary grouping of existing entities, undo for create/delete, semantic floors, advanced asset/material library, terrain editor, lighting workflow, fly/first-person camera, or general browser file import. Group operations and undo are not collaborative. Render and picking retain the existing KIMIA limitations: rotated physics boxes remain axis-aligned and drawing plane picking has a distance limit. The preview proxy has no user authentication and must be limited to a trusted environment.
