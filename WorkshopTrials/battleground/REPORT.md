# First battleground prototype — report

## Delivered

An original, intentionally low-detail KIMIA world: `Worlds/battleground_prototype.kimia`. It starts directly in the engine's published play mode with a 40×40 m flat arena, physical cuboid cover, one human and three bots on two teams, health, hitscan shots and ammunition, reload, a clock, an elimination-without-respawn rule, an alive HUD and a round winner/restart. This is a **two-team elimination prototype**, not yet a full battle royale.

The elimination option is serialized as `# profile elimination on` and defaults off; the existing respawning arena is not replaced. Reusable WorldEditor methods expose team alive counts and winner; a raycast option skips eliminated characters so they neither block shots nor award repeated kills. Reload no longer resets the football match, Q/E turn arena aim, F works as held and tapped input, the arena chase camera follows the player instead of the football, and the ball is no longer drawn in arena mode. The published game cannot back into the editor through the menu. Eliminated fighters' physical movement/collision behaviour remains basic and requires further work.

## Testing

- Test-first checks were added for profile round-trip, no respawn, team victory and restart, reload without resetting the match, aim controls and arena camera. Further tests cover eliminated bodies and repeated scoring, touch fire and the actual published prototype world.
- Full `kimia_tests`: **1005/1005 passed**. The existing suite skipped EGL/OpenGL and optional external assets.
- `Tests/test_battleground_http.py` passed with an AI-disabled disposable copy and a separate server: page and JPEG, F held, ammunition decrement, reload and blocked editor API. It mutates the test match and must not point at someone's live game.
- Preview JPEG and state were checked for the final server. This is software-rendered server-side output, not a verified real browser, GPU, PC release or mobile app. The screenshot is an inspection artifact, not evidence of commercial visual quality or performance.

## Controls and access

Arrow keys move, Q/E turn aim, hold F to fire and R reloads. Touch controls appear on the page; a tap or hold on fire works, but the control layout is an early prototype. After a round use the on-screen new-round button or 1. The hosted preview is one shared session, not networked multiplayer. Its local proxy does not authenticate users; anyone with access can control the game. Do not expose it to the public internet.

The commercial-scale roadmap and remaining missing features are documented in `ROADMAP.md`. In particular there is no shrinking zone, loot, vehicles, large terrain, production asset suite, authoritative multiplayer, anti-cheat, device-specific release or AI-agent tool yet. The other ongoing architecture previews were not restarted or modified.
