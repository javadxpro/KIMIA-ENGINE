# Battleground iteration: safe zone

## Delivered

`SafeZoneSpec` is optional profile data, with validated finite, bounded parameters: start/end radii, wait and shrink durations, and damage rate. `SafeZone.h/.cpp` provide reusable radius and stationary-distance exposure calculations independent of rendering. World/profile IO round-trips the settings; a malformed recognized zone record fails loading and an invalid enabled zone is refused before world/profile file saving. Existing profiles without a zone retain their previous behaviour. `ProfileIO::save` returns an empty string for an invalid enabled zone.

In the opt-in elimination arena, a fixed-centre circle shrinks linearly after its wait, then stays at the end radius. Living characters outside lose health with per-character fractional damage accumulation; the boundary is safe, and simultaneous elimination produces a draw. The zone stops with pause/round end, is reset on the next round, processes time remaining before match timeout, and contributes state to the elimination hash. A bot outside attempts to move toward the centre. A cached 64-segment blue ring is submitted as one render object; the HUD and stats show the radius and outside warning.

`Worlds/battleground_zone_prototype.kimia` is a separate copy of the earlier prototype, not a replacement of a live session. It waits 20 seconds at 18 m, shrinks to 6 m over 90 seconds and inflicts 6 HP/s outside. Both original and safe-zone world files remain available.

## Verification

- Added tests for schedule and exposure boundaries, invalid and persisted profiles/worlds, unchanged world after a failed import, health damage and fractional accumulation, pausing/resetting, timeout, simultaneous draw, bot target, and cached ring geometry.
- Full final `kimia_tests`: **1014/1014 passed**. Existing EGL and optional asset checks were skipped.
- `Tests/test_battleground_zone_http.py` passed on a separate disposable world/server: live OUTSIDE warning, decreasing HP and JPEG. Preview stats and JPEG were also checked. Syntax and `git diff --check` passed. This does not constitute real-browser, mobile, GPU or performance validation.
- An earlier full test run segfaulted after sources and class layout were edited while that build was still compiling. A subsequent dependency-aware rebuild and focused and full test runs passed. No debugger was available; simultaneous build edits are the likely cause but were not independently proven.

## Limits

This is not full battle royale or authoritative networking. The zone does not change centre or have multiple phases; the rendered perimeter is a polygonal approximation. Exposure integration assumes a character remains at its position sampled at the start of each update; large time steps and fast boundary crossing are approximate. Bot return-to-centre is not obstacle-aware pathfinding. The zone uses the existing team's elimination rules, and health effects do not credit kills to another player. GPU/real-device performance is not benchmarked. See `../ROADMAP.md` for remaining scope.

Preview on port 3009 is a new shared play session; earlier previews (including port 3007) were left running and are independent. The proxy lacks independent authentication and is suitable only for a private, trusted environment; everyone with access controls the same player.
