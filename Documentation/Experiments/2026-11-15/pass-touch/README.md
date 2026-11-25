# Ordered player actions after AI passes

Evaluation of the existing frozen IFS models, not a change to their weights or
simulation behavior. On `build/ifs-model-selector`, 20 previously used seeds
220001–220020, both teams, at most 90 seconds per game, code-policy opponent
and stationary human. These seeds are exploratory/reused, not an independent
final test; only one pitch/opponent was evaluated.

| Model | AI pass events | Passer next | Intended receiver next | Other teammate next | Opponent next | Expired | Goal reset | End censored |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| v1 | 1475 | 493 | 150 | 275 | 545 | 0 | 0 | 12 |
| v2 | 1309 | 459 | 122 | 283 | 442 | 0 | 0 | 3 |

Counts describe the **first recorded player action** after each event, including
other actions in the same frame. Repeated AI pass-style velocity writes during
cooldown count as actions, not new pass events. A pass in a goal frame is
conservatively marked goal-reset. End censored means the simulation ended
before another recorded player action. Expiration occurs at two seconds, before
actions exactly at that boundary. World geometry/ground/crate collisions,
ball resets, and external setters are not player actions and aren't captured;
the AI and network character bodies do not have generic ball collision solver
contacts. Action attribution does not establish pass completion, possession,
intent, or whether any world collision intervened. Recorded proximity and next
pass metrics are different, older diagnostics, not first-action counts.

The score, per-game summaries, and older proximity/next-pass results match the
previous `Games/street_iran_full/models/*-pass-proximity.log` runs. That is a
consistency check, not evidence of a better AI or generalization. See raw
[v1](v1.log) and [v2](v2.log) logs, and `Documentation/NeuralFootball.md`.

Reproduce with `build/bin/kimia_train_football --world
build/ifs-model-selector/Worlds/ifs_full.kimia --assets build/ifs-model-selector
--evaluate Games/street_iran_full/models/ifs-neural-v1.kpolicy --seed 220001
--seeds 20 --seconds 90 --pass-outcomes`; replace the model for v2. The full
asset package is external to Git.
