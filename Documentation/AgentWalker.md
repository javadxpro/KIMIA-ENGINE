# Agent Walker — an AI walks the scene like a person

An outside agent (a script, an AI assistant, a test) can now drive the
primary character around a KIMIA world with its own hands: held,
heading-relative movement through the real character controller
(gravity, collisions, field bounds, gait animation), a buffered jump,
sprint, look directions, two cameras (behind the walker, and the
walker's own eyes), and a JSON observation of where it stands and what
is near it. It walks; it does not teleport state. The only teleport is
the explicit spawn/`goto`, which says so.

Pieces, where they live:

| Piece | File |
|---|---|
| The pilot (`AgentWalker`) | `Engine/World/include/kimia/AgentWalker.h`, `Engine/World/src/AgentWalker.cpp` |
| Session on the editor | `WorldEditor::agentWalker()` (`Engine/World/include/kimia/World.h`) |
| HTTP surface (`/api/agent/*`) | `Engine/World/src/Studio.cpp` |
| Frame-loop wiring | `Examples/WorldEditorApp.cpp` (applies the pilot before the step, puts its camera rig after) |
| Hand tool | `Tools/kimia_agent.py` |
| Tests | `Tests/src/WorldPlayerTests.cpp` (`agent_walker_*`, 6 tests) |

## Conventions

Everything uses the engine's aim convention, so there is one compass
in the whole system:

- **yaw 0 faces −Z; a positive yaw turns left** (toward −X). This is
  what `WorldEditor::aimDirection()` already meant.
- **pitch is look elevation**: positive looks up, clamped to ±80°.
- API angles are **degrees**; the C++ API is radians.
- `forward` is where the eyes point; `strafe +` is the walker's own
  right hand. `(forward, strafe)` is a unit stick — diagonals are a
  direction at full speed, not √2 times it.
- `bearingDeg` in the observation is the turn instruction: 0 = straight
  ahead, positive = to the walker's left. Turn by the bearing and the
  thing is in front of you.

## The pilot in code

```cpp
editor.agentWalker().start(editor, AgentCameraMode::FirstPerson, yawRad, 0.0);
editor.agentWalker().setMove(1.0, 0.0, /*sprint=*/false);  // held, like a pushed gamepad
editor.agentWalker().turn(deg2rad(-30.0), 0.0);             // look right
editor.agentWalker().queueJump();
// per frame:  editor.agentWalker().applyTo(editor, dt);  editor.update(dt);
// camera:     cameraController.setRig(editor.agentWalker().rigFor(editor));
editor.agentWalker().stop(editor);  // stick up, sprint pace restored
```

Details that are deliberate:

- **Ramp, not a switch.** The held stick is smoothed toward its target
  at 8 stick-units/second, so starts and stops look like feet. Worlds
  whose Player entity carries a character motor keep their own
  acceleration on top — the pilot's ramp is the floor.
- **Sprint is the pace.** While held, the pilot raises the player pace
  by ×1.45 (the same setting the کند/معمولی/تند menu writes through
  `setPlayerPace`) and restores the pace captured at `start` on release
  or `stop`. Locally there is no sprint wire in the fixed step the way
  the network ledger has one; this is the honest local equivalent.
- **Jump is buffered** by the character controller exactly like a
  pressed Space: tap airborne, land, and the jump still fires.
- **The body turns when it walks.** Facing follows velocity as it does
  for a human player; turning in place turns the head and aim, and the
  body follows the first walking step. Standing still never moonwalks.
- **Cameras.** `follow` is the chase rig (behind/above, height follows
  look pitch, distance zoomable). `first` puts the orbit rig's eye at
  the walker's head (body centre + 1.05 m) looking down its gaze, so the
  published frame is what a person standing there would see.

## HTTP surface (`/api/agent/*`)

Same rules as the rest of the Studio API: a server started with
`--auth` wants the Bearer token (or the `?token=` bootstrap), and
cross-site pages are refused. Angles are degrees.

| Route | What it does |
|---|---|
| `GET /api/agent/start?mode=follow\|first&yaw=&pitch=&x=&z=&near=` | Enters PLAY (creating the world if needed) and starts the session; optional spawn point |
| `GET /api/agent/move?forward=-1..1&strafe=-1..1&sprint=0\|1` | Holds the stick (auto-starts a follow session if none) |
| `GET /api/agent/look?yaw=&pitch=` (absolute) or `?dyaw=&dpitch=` (relative), `&zoom=` | Turns the head; zoom is the follow camera |
| `GET /api/agent/jump` | Queues one buffered jump |
| `GET /api/agent/camera?mode=follow\|first` | Switches the walker's camera |
| `GET /api/agent/step?count=N&dt=seconds` | Advances the sim by N exact fixed steps with the stick held — the deterministic walk, immune to render-loop pace |
| `GET /api/agent/goto?x=&z=` | Teleports to a ground point (repositioning; velocity zeroed) |
| `GET /api/agent/observe?near=N&radius=M` | The observation document (below) |
| `GET /api/agent/state` | The walker's own state, no surroundings |
| `GET /api/agent/stop` | Ends the session: stick up, pace restored |

The observation:

```json
{"ok":true,"playing":true,"paused":false,"world":"…","agentActive":true,
 "cameraMode":"follow","position":[x,y,z],"yawDeg":0,"pitchDeg":0,
 "aimYawDeg":0,"forwardInput":0,"strafeInput":0,"sprint":false,
 "speed":3.91,"pace":4.0,"onGround":true,"gait":"sprint",
 "bounds":{"halfWidth":6.5,"halfLength":12.0},
 "near":[{"name":"Ball","dist":2.26,"bearingDeg":-169.4,"position":[…]}]}
```

`near` is sorted by distance; the ball and crates report their live
physics positions, everything else its placed position, and the
walker's own `Player` rest transform is never listed as a sight.
The picture itself is the existing `GET /frame.jpg` — the walker
changes where that frame is taken from, not what serves it.

## Hand tool

```bash
python3 Tools/kimia_agent.py start --mode follow
python3 Tools/kimia_agent.py observe
python3 Tools/kimia_agent.py walk --seconds 2 --sprint     # then lets go
python3 Tools/kimia_agent.py move --forward 1 --strafe 0.2 # held until told otherwise
python3 Tools/kimia_agent.py look --dyaw -78               # face the thing at bearing -78
python3 Tools/kimia_agent.py jump
python3 Tools/kimia_agent.py step --count 90               # exactly 1.5 sim-seconds
python3 Tools/kimia_agent.py screenshot --out view.jpg
python3 Tools/kimia_agent.py stop
```

`--url` (or `$KIMIA_AGENT_URL`) points at the server;
`--token`/`$KIMIA_AGENT_TOKEN` sends the auth Bearer.

## Running it

The agent surface lives on the editor side of the server, so serve the
world as an editor world, not a published game (`--play` refuses the
Studio API by design — a published game must not leak its builder):

```bash
.local/imagejob-build/bin/kimia_world --world Worlds/sunset_street.kimia \
    --assets assets-ifs --bind 0.0.0.0 --port 8131 --no-intro
python3 Tools/kimia_agent.py --url http://127.0.0.1:8131 start --mode follow
python3 Tools/kimia_agent.py --url http://127.0.0.1:8131 walk --seconds 2
python3 Tools/kimia_agent.py --url http://127.0.0.1:8131 screenshot --out view.jpg
```

(A non-loopback bind without `--auth` needs `KIMIA_WEB_NO_AUTH=1` in the
server's environment, exactly as for every other route.)

## Limitations, stated plainly

- **The field bounds are the fence.** The character controller clamps
  the player to the profile's pitch (`halfWidth` × `halfLength` in the
  observation); the walker walks the court and its surroundings only as
  far as that rectangle. Walking a whole city needs a world whose
  profile field is the city, or a bounds change in World.cpp — neither
  is smuggled in here.
- **No agent sessions in networked matches.** `setAimYaw` is local
  flavour the lockstep ledger does not carry, so in a net match the
  look would desync; the pilot changes no net code and is simply not a
  net driver. Use it locally/editor-side, as intended.
- **Live walking pace follows the render loop.** On the software
  rasterizer at a few fps the frame loop clamps its dt, so held-stick
  walking runs in slow motion against the wall clock. `/api/agent/step`
  exists precisely for agents that need exact distances: it advances
  the same fixed steps synchronously.
- **The avatar is the human player's body.** Where the world gives the
  Player entity a skinned model with gait clips, the walker strides in
  it; where it does not (Sunset Street ships stick figures for the
  squads), the walker is the same stick figure the player always was.
  No new rig was invented for this feature.
- **One walker per editor.** The session drives the primary character;
  a second remote pilot would fight over the same stick. Multi-agent
  bodies are a net-match feature, not this one's.
- **Published games refuse the surface.** `--play` servers answer
  `/api/agent/*` with the same "published game" refusal as the rest of
  the Studio API. That is the existing security posture, kept.

## Verified

- Unit: 6 new `agent_walker_*` tests (forward/strafe/turn directions,
  ramp + sprint pace restore, buffered jump, both camera rigs,
  refuse-outside-play). Full suite **1378/1378**.
- Live, Sunset Street (editor server, port 8131): session started at
  spawn [0, 0.5, 4]; `move forward` + `step 90` (1.5 sim-seconds) ended
  at z ≈ −3.4 walking (gait `sprint` at 3.9 m/s); `look` turned by the
  ball's reported bearing; first-person screenshot taken at head
  height; `jump` + `step 18` read y = 2.19 airborne, `step 90` more
  read landed at y = 0.5; `stop` restored pace 4.0 byte-for-byte.
  Stills: `images/agent-before.jpg`, `images/agent-after-walk.jpg`,
  `images/agent-first-person.jpg`.
