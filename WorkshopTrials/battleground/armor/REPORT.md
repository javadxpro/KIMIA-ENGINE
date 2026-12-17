# Battleground iteration: armor, elimination drops and shot feedback

## Scope

This is a small, opt-in continuation of the native KIMIA battleground vertical slice, not a finished battle royale or a networked product. Existing game, zone, loot and architecture preview processes were not deliberately stopped or mutated. `Worlds/battleground_survival_prototype.kimia` is a separate copy with the new features enabled; older worlds are retained.

## Armor

Reusable `Armor.h/.cpp` provide bounded transfers and integer bullet-damage mitigation, with alias/overflow and invalid-percentage handling. `armor on` is optional and only active when arena, elimination and loot are all on. An entity with only `pickup_armor` is an intangible cyan pickup worth 50 armor, and maximum durability is 100. For a 17-damage bullet, floor(17 × 50%) = 8 armor units absorb 8 damage, leaving 9 HP damage. Mitigation is capped by remaining durability; tiny amounts round down. Zone damage bypasses armor. Characters start with no armor and cannot collect while downed or paused; partial stacks remain. Ambiguous recognized pickup tags are ignored; legacy worlds with armor off do not treat its tag as an armor pickup. The HUD and status include armor only in this mode.

## Elimination drops

Reusable loot-bundle helpers move and collect reserves and medkits without duplication, keeping items that do not fit. `loot-drops on` is independently optional and requires elimination/loot. On bullet or zone elimination, the victim's **reserve and medkits only** move once to a runtime orange box at the death position. It is not an authored entity, does not collide, and is not saved in the project. Alive characters collect it automatically within the same proximity rules as other loot; partial contents remain until collected. Equipment in the magazine and armor durability are not dropped. A new round clears drops; editing/creating/loading another world clears them too. IDs and iteration order are stable, and the drop state is included in the opt-in state hash, but no network synchronization, anti-cheat or general replay guarantee is implied.

An injured or empty-ammo bot can seek a nearby safe drop using the same short-range direct steering used for placed pickups. The search favours needed medkits over ammo, filters the current zone, and chooses the nearest candidate, with stable ordering for ties. There is no obstacle-aware route planning or avoidance and a drop outside the zone is not sought.

## Combat feedback

A short-lived tracer replaces the old permanent beam. A human bullet hit briefly shows `HIT`, `ARMOR HIT` or `ELIMINATED`; misses clear the previous cue. The indicator belongs to the human's shot, not the bot's most recent shot. Pause freezes these presentation timers and a new round clears them. HUD/status output can show feedback, but the timers are presentation only and not used for gameplay or proof of replay/network behavior.

## Verification

The detailed final verification results are recorded after the current build and tests complete. Focused tests cover damage, pickups, partial and ambiguous stacks, zone bypass, reset, profile serialization, disabled-mode compatibility, shooting/zone deaths, no-duplication, bot search, draw-list appearance and removal, and deterministic identical-input state hashes. HTTP tests run only against disposable fixtures; their generators refuse to overwrite a file. An earlier disposable armor HTTP test and a disposable shoot-and-loot HTTP test passed. These do not replace real-browser, device, GPU, load or security testing.

## Known limits

The fixed numbers and colored cubes are prototypes, not final balance, assets or UX. No weapon switching, attachment inventory, randomized distribution, aircraft, vehicles, armor tiers, death-drop weapon/magazine/armor recovery, persistence between matches or authentic large-scale battle royale. Drop and pickup searches scan entities; no large-world performance claims. There is no production authoritative server, validated multiplayer protocol or anti-cheat. All viewers of the private preview share one player, and the proxy lacks independent authentication; do not expose it publicly.
