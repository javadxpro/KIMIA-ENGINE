# Experimental neural pass filter: moving defender

This is a **local, opt-in experiment**, not a replacement for the default AI.
An otherwise legal candidate pass is rejected for the neural-controlled side
if a defender continuing its current velocity would come within 0.7 metres of
an assumed straight, constant-speed ball path within the next 0.5 seconds.
The projection is limited to the distance the ball would travel in that time.
The existing static lane and receiver-space checks still apply. Another safe
receiver may be selected; if none is available, the policy's pass is masked.
The code-policy opponent and network play are unchanged. Predicted movement is
not actual future motion: the ball slows, bounces or is touched, defenders can
turn, and these tests do not establish pass completion or true interception.

The released models and their weights did not change. Each seed is played
once on each side against the code policy, with a stationary human, at most 90
seconds per game. The full IFS pack was absent; `world_text()` regenerated
its scene, but visual, animation and sound assets were unresolved. These are
headless simulation experiments, not a visual or full-package validation.

| Set | Model | Filter | Win/draw/loss | Goals for–against | Mean paired proxy | AI passes | First recorded action by opponent |
|---|---|---|---:|---:|---:|---:|---:|
| Initial 880001–880020 | v1 | off | 12/15/13 | 17–19 | −0.443810 | 1303 | 470 |
| Initial 880001–880020 | v1 | on | 16/12/12 | 20–15 | +1.278596 | 1227 | 418 |
| Initial 880001–880020 | v2 | off | 11/20/9 | 16–15 | +0.317932 | 1253 | 408 |
| Initial 880001–880020 | v2 | on | 10/18/12 | 16–19 | −0.625598 | 1239 | 374 |
| New seeds 990001–990020 | v1 | off | 12/16/12 | 16–16 | −0.048151 | 1370 | 443 |
| New seeds 990001–990020 | v1 | on | 15/22/3 | 21–6 | +3.804841 | 1265 | 344 |
| New seeds 990001–990020 | v2 | off | 11/20/9 | 15–13 | +0.527252 | 1321 | 443 |
| New seeds 990001–990020 | v2 | on | 9/21/10 | 11–11 | +0.077127 | 1185 | 348 |

The second set uses new seeds after the first comparison, with the candidate
unchanged. Mean paired proxy combines goal difference, ball territory and an
approximation to possession; it is not a competitive quality guarantee.
Observed first action by an opponent is not necessarily an interception; the
number of passes changes too. The model-v1 observation is encouraging in this
limited setup, but v2's mean proxy declines in both samples, so the filter
remains off by default for both models. Results may not generalize to other
maps, human input, trained weights or devices. No visual/phone test was run.

Per-game logs are adjacent to this file. Before/after are paired by seed and
team. Re-running the final opt-in CLI matched all eight prior evaluation logs
(excluding the new opt-in banner). This checks printed results, not every
frame. The two seed sets were not used for the originally shipped models'
training; they are now consumed by this experiment, not future blind tests.

## Reproduction (simulation only)

```sh
mkdir -p build/ifs-simulation-only/Worlds
python3 - <<'PY'
import sys
from pathlib import Path
sys.path.insert(0, 'Tools')
import build_ifs_game
Path('build/ifs-simulation-only/Worlds/ifs_full.kimia').write_text(build_ifs_game.world_text())
PY
build/bin/kimia_train_football \
  --world build/ifs-simulation-only/Worlds/ifs_full.kimia \
  --assets build/ifs-simulation-only \
  --evaluate Games/street_iran_full/models/ifs-neural-v1.kpolicy \
  --seed 990001 --seeds 20 --seconds 90 --pass-outcomes --predictive-pass
```

Omit `--predictive-pass` for the baseline; use the v2 model path for v2. The
simulation-only directory is not a complete or playable IFS game package.
