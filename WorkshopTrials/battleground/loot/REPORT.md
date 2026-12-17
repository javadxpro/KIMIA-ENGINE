# Battleground iteration: opt-in pickups and inventory

## Delivered

`Loot.h/.cpp` implement reusable, renderer-independent stack transfer, limited reserve-to-magazine reload and medkit consumption. Transfers cap at available space, leave the remainder on the ground, reject invalid/aliased inputs and avoid unsigned overflow. These are ordinary inventory primitives, not a general equipment system.

The optional `loot on` profile setting applies only to an arena with `elimination on`. Profiles without it keep their existing unlimited-reload rules and their previous serialized bytes. `loot on` round-trips through profile/world IO; malformed recognized loot records fail loading. A character starts with one full magazine and one magazine of reserve. Reserve capacity is three magazines (saturating at the integer limit), medkit capacity is three, and each kit restores up to 40 HP without reviving or consuming at full health. Manual and automatic reloads transfer actual reserve when the timer completes. A downed fighter cannot complete a reload, heal or collect. Pause blocks loot interaction, healing and shooting in this mode.

A scene entity tagged **exactly one** of `pickup_ammo` or `pickup_medkit` becomes an intangible pickup: an ammo stack contains one magazine, a medkit stack one kit. Within 1.25 m horizontally and 1.5 m vertically, living fighters collect in ascending character-ID and scene-handle order. Partial stacks remain visible; an exhausted pickup is hidden in play but is never removed from authoring data. Both inventories and ground stacks reset on a new round. Conflicting tags are ignored as ambiguous and the entity retains its ordinary physics. Because the visual's authored body is deliberately suppressed for an eligible pickup, do not tag an object that must remain solid. Player and bot inventory, ground stacks, ammo, reload timers and cooldowns contribute to the opt-in state hash; that alone is not a networking or replay guarantee.

An injured bot with no kit may seek a safe kit within 12 m; a bot with both magazine and reserve empty may seek ammunition. Ties use handle order, outside-zone pickups are excluded and returning to the zone takes priority. An active bot uses a kit at or below half HP. This is direct steering, not pathfinding, cover, tactical planning or realistic medical timing. Human medkit use is disabled in the existing network session mode, whose input ledger does not carry it.

`Worlds/battleground_loot_prototype.kimia` is a separate zone-world copy with yellow ammo and red medkit cubes. Movement is arrows, Q/E aim, F fires, R reloads, H heals; on-screen pads include healing. Pickups are collected by proximity, not an inventory screen. Port 3011 is a new independent preview; existing game and architecture sessions were not restarted. The proxy has no independent authentication and all viewers share one player: use only in a trusted private environment, not as multiplayer.

## Verification

- Unit and integration tests cover partial stacks, capacity, aliasing and integer extremes, empty/partial reloads, healing, persistence of authored objects, malformed settings, old-mode compatibility, pause, reset, no collection after death, deterministic competition, bot behaviour, input and consumed-object rendering.
- A disposable server with AI disabled and a fast-damaging zone passed `Tests/test_battleground_loot_http.py`: pickup, HUD, H healing, firing, finite reload, JPEG and editor-route isolation. It intentionally mutates the disposable game and must not be run against a shared session. `Tests/make_battleground_loot_http_world.py` generates the fixture without overwriting an existing file.

To repeat the HTTP test, create a new temporary directory and run the proxy on an unused pair of ports, then execute the test in another terminal:

```sh
fixture_dir=$(mktemp -d)
python3 Tests/make_battleground_loot_http_world.py "$fixture_dir/world.kimia"
KIMIA_BINARY=build/bin/kimia_world KIMIA_GAME="$fixture_dir/world.kimia" PORT=3010 KIMIA_ENGINE_PORT=8101 node WorkshopTrials/battleground/preview.cjs
# In a second terminal after the server has started:
BATTLEGROUND_TEST_URL=http://127.0.0.1:3010 python3 Tests/test_battleground_loot_http.py
```

Stop that disposable proxy afterward. The binary path and ports must be adapted to the local build/environment. The test expects a *fresh* game; it is not safe to point at a shared preview.

The new preview's status, menu and JPEG were checked; the screenshot was visually inspected. The final full native suite passed **1038/1038** tests; existing EGL and optional asset tests were skipped. The final HTTP smoke test passed again against the generated disposable fixture. `git diff --check` and syntax checks passed. These are not real-browser, mobile-device, GPU, load or security tests.

## Known limits

No randomized loot placement, backpack/equipment UI, weapon switching, armor, attachments, looting defeated players, animation, audio, loot interaction prompts or persistence between rounds. Fixed balance, tiny map and placeholder geometry are for testing. Pickup search scans all pickup entities for each character, and AI has no obstacle-aware navigation; neither is profiled for large worlds. Only the existing two-team elimination format is present. The implementation is not server-authoritative multiplayer and is not ready for public deployment or commercial release. Browser controls and mobile hardware still need hands-on validation.
