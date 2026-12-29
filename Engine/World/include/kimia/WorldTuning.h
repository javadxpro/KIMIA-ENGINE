#pragma once

#include <kimia/Types.h>

// Every number the world simulation is tuned by, in one place: kick reach,
// dribbling, skill moves, the computer players, gaits, the camera director,
// the laws of the game, arena mode, the clock and the builder's menu sizes.
// (Player speeds, the kick formula, jump height, ball presets and the sandbox
// floor size live in GameProfile.h — a world copies them from its profile.)
// World.h includes this, so nothing that used these names has to change.

namespace kimia {

// --- Kicking and collisions ---
inline constexpr f64 kWorldKickReach = 0.55;         // horizontal distance player-ball
inline constexpr f64 kWorldPlayerRadius = 0.35;      // XZ radius the ball collides with
inline constexpr f64 kWorldPlayerRestitution = 0.4;  // bounce off a still player
// How much speed the ball keeps off the boards. The street pitch is a cage, so
// the boards are real: a ball hits them and comes back. Letting the clamp kill
// the velocity instead parks the ball ON the line, and a ball on the line is
// unreachable — pushing it back into play needs a player between the ball and
// the boards, and the pitch ends first.
inline constexpr f64 kWorldBoardRestitution = 0.55;

// --- Ball control (stage 23) ---
// Dribbling: a ball this close to a walking player is nudged along instead
// of blasted, so the ball stays at the feet rather than running away.
inline constexpr f64 kWorldDribbleReach = 0.85;
// The dribbled ball is kept at this distance ahead of the feet and never
// pushed faster than the player's own speed times this.
inline constexpr f64 kWorldDribbleHold = 0.42;
inline constexpr f64 kWorldDribbleSpeed = 1.15;
// Curl: a shot with the curl stick fully over gets this much side spin
// (rad/s). Positive curls to the right of the aim.
inline constexpr f64 kWorldMaxCurl = 14.0;

// --- Skill moves (stage 26) ---
// A trick takes real time: you are committed the moment you start one, and
// a defender can take the ball off you while you are showing off. That is
// what makes it a risk and not a free win.
inline constexpr f64 kTrickNutmegTime = 0.45;    // knock it through their legs
inline constexpr f64 kTrickRouletteTime = 0.70;  // spin away with the ball
inline constexpr f64 kTrickJuggleTime = 0.55;    // flick it up and keep it up
// How far in front the ball is pushed by a nutmeg, in meters.
inline constexpr f64 kTrickNutmegPush = 3.2;
// A roulette turns the player this far (radians) — a half turn away.
inline constexpr f64 kTrickRouletteTurn = 3.14159265358979323846;
// Upward speed of a juggle flick, m/s.
inline constexpr f64 kTrickJuggleLift = 4.5;
// Style points, awarded only when the trick COMPLETES.
inline constexpr u32 kTrickNutmegPoints = 50U;
inline constexpr u32 kTrickRoulettePoints = 30U;
inline constexpr u32 kTrickJugglePoints = 10U;
// A nutmeg only counts against an opponent within this range.
inline constexpr f64 kTrickNutmegRange = 2.5;
// How long a refused trick keeps its reason on the HUD.
inline constexpr f64 kTrickRefusalSeconds = 2.5;
// Camera collision: keep this much air between the eye and the wall that
// would otherwise fill the screen, and never let the eye drop below this.
inline constexpr f64 kCameraWallGap = 0.3;
inline constexpr f64 kCameraMinClearance = 0.6;
inline constexpr f64 kCameraMinHeight = 0.25;
// Get the ball this far from your feet mid-trick and the move is lost.
inline constexpr f64 kTrickLoseBall = 2.0;

// --- Panna (the street nutmeg, stage 36) ---
// The ball slips through a defender's stance: it enters their leg zone (this
// far from their centre — just wider than the collision disc, so a ball
// squeezed past at touching distance counts) and comes out the other side,
// on the deck, at pace, with an opponent last to touch it. Capsule bodies
// cannot model the gap between legs; this is the honest arcade stand-in: a
// state tracker per defender catches the enter-through-exit across frames.
inline constexpr f64 kPannaLegReach = 0.75;
// The ball must come out at least this far from where it went in — a real
// pass through the stance, not a graze of its rim.
inline constexpr f64 kPannaChord = 0.75;
// A rolling nudge through nobody's legs is not a panna.
inline constexpr f64 kPannaMinSpeed = 2.0;
// The same defender is only nutmegged once in this long.
inline constexpr f64 kPannaCooldown = 3.0;
// After the nutmeg TRICK lands, its own push-through must not count twice.
inline constexpr f64 kPannaTrickSuppress = 0.8;
// Style points for a pure (unplanned) panna.
inline constexpr u32 kPannaPoints = 25U;
// How long a HUD announcement (a landed trick, a panna, half time) stays up.
inline constexpr f64 kHudAnnounceSeconds = 2.5;

// --- Street tournament (stage 37) ---
// Four crews, a knockout ladder. The player's crew plays their own fixtures
// for real; the fixtures they cannot play (the other semi-final, and the
// final when the player is not in it) are simulated as LABELLED results —
// deterministic in the crews, the same tournament every run.
// Crew order: 0 = MA (the player), 1 = ANHA, 2 = BACHEHA, 3 = KOOCH.
inline constexpr u32 kTournamentCrews = 4U;
// What the computer opponents bring to a real match, per crew.
inline constexpr f64 kTournamentOpponentSkill[kTournamentCrews] = {0.70, 0.80, 0.70, 0.90};
// Crew strength for the simulated fixtures (goals scale with the gap).
inline constexpr i32 kTournamentStrength[kTournamentCrews] = {3, 3, 2, 4};

// --- Gamebreaker (stage 38) ---
// Landed tricks and pannas pour their style points into the meter; this
// many points fills it and arms the Gamebreaker.
inline constexpr u32 kGamebreakerStyle = 100U;
// The powered-up window, seconds.
inline constexpr f64 kGamebreakerSeconds = 8.0;
// The special shot's power multiplier on the player's kick.
inline constexpr f64 kGamebreakerShotBoost = 1.75;

// --- Computer players (stage 27) ---
// Only the closest team-mate on each side actually goes for the ball. The
// rest hold their shape, or a match turns into every player chasing the
// same ball in a heap — which is what school football looks like, not a
// game worth playing against.
// How fast a computer player runs, as a share of the human's speed. Even
// a perfect one is a shade slower so a good player can beat them.
inline constexpr f64 kAiMaxSpeedFactor = 0.92;
// A chaser this close to the ball is considered to be ON it.
inline constexpr f64 kAiTackleReach = 0.75;
// How hard a tackle knocks the ball away, m/s at full skill.
inline constexpr f64 kAiTacklePush = 4.0;
// A keeper never strays further than this from its own line.
inline constexpr f64 kAiKeeperRange = 2.5;
// How far PAST the goal line the attack aims. Aiming AT the line parked
// delivered balls exactly on it: visibly in the mouth (and inside the net's
// box), never across the line, so the strict capture never credited them.
inline constexpr f64 kAiAimPastGoalLine = 0.55;
// Support players hold this far behind the ball, up their own half.
inline constexpr f64 kAiSupportGap = 3.0;
// Below this skill the computer players do not move at all.
inline constexpr f64 kAiIdleSkill = 0.05;

// --- Keeping the computer players unstuck (stage 27.1) ---
// Players push each other apart when they get closer than this, so two of
// them can never occupy the same spot and deadlock.
inline constexpr f64 kAiPersonalSpace = 1.1;
// How hard that push is, relative to running pace.
inline constexpr f64 kAiSeparationForce = 1.4;
// A chaser aims for a spot this far BEHIND the ball (on its own goal
// side), so it arrives able to push the ball forward instead of standing
// on top of it — which is what made two chasers meet and stop dead.
inline constexpr f64 kAiApproachOffset = 0.45;
// A player that wants to move but has covered less than this in
// kAiStuckTime seconds is jammed, and sidesteps to get around whatever is
// in the way.
inline constexpr f64 kAiStuckDistance = 0.25;
inline constexpr f64 kAiStuckTime = 0.6;
// How long a player keeps sidestepping once it decides it is stuck.
inline constexpr f64 kAiUnstickTime = 0.7;
// A player carrying the ball drives it at goal from this far out.
inline constexpr f64 kAiShootRange = 6.0;
// A ball this close to a SIDE wall is trapped: the attacker takes it back
// toward the middle instead of pinning it against the boards. The end
// walls are deliberately excluded — that is where the goals are, and
// treating them as trouble is what stopped anyone ever scoring.
inline constexpr f64 kAiWallEscape = 1.2;
// Where the attacker aims: the mouth of the opposition goal.
inline constexpr f64 kAiGoalAim = 0.9;
// How far toward a post the attacker aims, as a share of the half width.
// Shooting straight down the middle is where the keeper already stands.
inline constexpr f64 kAiGoalCorner = 0.7;
// How hard the player on the ball nudges it along, m/s. Without this the
// ball only ever moves when somebody collides with it by luck.
inline constexpr f64 kAiDribblePush = 2.6;
// Inside this range of the net the attacker stops dribbling and SHOOTS.
// Walking the ball in never worked: at dribble pace the defence always got
// back first, so one side could dominate possession and still never score.
inline constexpr f64 kAiShootFrom = 4.5;
inline constexpr f64 kAiShootSpeed = 9.0;

// --- Passing (stage 37) ---
//
// Until this existed the player on the ball always drove it at the net, so a
// side with a team-mate standing free in front of goal still walked into the
// defence alone. Passing is what makes a five-a-side team a team: the carrier
// now picks between shooting, passing to a chosen team-mate and carrying the
// ball, and the choice is a SCORE (see WorldEditor::aiDecision) rather than a
// chain of ifs, so it can be printed, tested and tuned.
// How wide a cone down a pass lane must be clear for the pass to count as easy.
inline constexpr f64 kAiPassLaneClear = 1.4;
// Minimum forward gain for the normal attacking-pass score. Under pressure a
// safe square or short backward pass can also be preferable to losing the ball.
inline constexpr f64 kAiPassMinGain = 1.0;
// Pressure is local and continuous, rather than a random change of tactics.
inline constexpr f64 kAiPressureRadius = 3.0;
inline constexpr f64 kAiReliefPassMaxBack = 3.0;
inline constexpr f64 kAiReliefPassMinDistance = 1.5;
inline constexpr f64 kAiReliefPassScore = 0.75;
inline constexpr f64 kAiSafePassMinQuality = 0.5;
// Pass speed: proportional to the distance, then clamped. A pass fired at a
// fixed speed either arrives late or arrives as a rocket, and both look wrong.
inline constexpr f64 kAiPassSpeedPerMeter = 2.2;
inline constexpr f64 kAiPassMinSpeed = 4.0;
inline constexpr f64 kAiPassMaxSpeed = 12.0;
// A receiver can change direction, so limit extrapolation instead of treating
// its present velocity as certain for a long pass.
inline constexpr f64 kAiPassLeadMaxSeconds = 0.5;
// The carrier drives the ball itself when nothing better exists (this is the
// old dribble-at-goal behaviour, kept as the fallback rather than the default).
inline constexpr f64 kAiCarryScore = 0.35;
// How much the decision prefers the safe option when the skill is low: a weak
// side plays the simple ball, a strong one tries the harder pass.
inline constexpr f64 kAiPassSkillWeight = 0.6;
// How long after playing the ball before the same player may fire another
// pass/kick/tackle EVENT. A carrier cannot overwrite a pass or shot during
// this cooldown; ordinary carrying still nudges the ball every frame:
// without this a three-minute match reported 687 passes and 3996 tackles, which
// would machine-gun any animation, sound or user rule hanging off them.
inline constexpr f64 kAiTouchCooldown = 0.6;
// How hard a keeper clears a caught ball (m/s), and how many seconds of the
// ball's flight the keeper is allowed to read when choosing where to stand.
// A keeper that only watches the ball's CURRENT position is a cone to run
// around; one that reads the whole flight is a wall. The cap keeps the read
// local (and the decision stable), the clear speed puts the ball back in play
// instead of on the roof.
inline constexpr f64 kAiKeeperClearSpeed = 9.0;
// A diving keeper's lateral burst, as a multiple of the AI run speed. Shots
// cross the line faster than a shuffle can cover; without the dive whether a
// corner shot goes in depends on FP rounding rather than the keeper.
inline constexpr f64 kAiKeeperDiveFactor = 1.8;
// Extra catch radius while diving: a keeper flat out reaches further.
inline constexpr f64 kAiKeeperDiveReach = 0.2;
inline constexpr f64 kAiKeeperPredict = 0.5;
// When the other side has the ball, supporting players form a line this
// fraction of the way from their own goal to the ball, instead of holding an
// attacking shape around a ball they do not have.
inline constexpr f64 kAiDefendLineFraction = 0.35;

// --- The shape a squad holds (stage 38 / 38.1) ---
// An authored `slot` line decides WHERE a side starts (spawnSquads) and WHO
// guards the net (aiKeeper). During play it contributes DEPTH, and only through
// the profile's `shape hold` — whose shipped default is 0, so what actually runs
// is the support maths below unless a profile asks for the shape.
//
// Both ways of going further have been measured, and both lost:
//   * replacing these rules with a per-role follow (0.30/0.45/0.55, then
//     0.55/0.70/0.80 with a 0.12 push in possession) — two bodies on the ball, a
//     chaser that never arrived, the ball parked in one half for over 85% of a
//     three-minute match, 0-0: six gates in WorldAiTests went red;
//   * blending the authored depth into the line these constants build
//     (`shape hold` 0.10 to 1.00, at three horizons) — on the alley a match moved
//     between 2 and 12 goals per 0.05 of the knob, and on grass passes fell from
//     164 to 15-38 with the ball stuck in one half. Crowding did drop, three
//     bodies near the ball to two, which is the one result worth keeping.
// So: the shape is data, the kickoff is real, the keeper's shirt is stable, and
// the line during play stays here until these numbers move. Tables:
// Documentation/StreetIran.md §7.7.
// Gait speed bands, as fractions of the profile's running speed, and the
// deceleration that counts as "stopping" (m/s per second). Fractions, not
// metres per second, so a fast profile sprints later than a slow one.
inline constexpr f64 kGaitWalkFraction = 0.30;
inline constexpr f64 kGaitRunFraction = 0.75;
inline constexpr f64 kGaitStopDecel = 6.0;
inline constexpr f64 kGaitBlendTime = 0.25;

// Locomotion clip playback. The rate follows the character's REAL speed as a
// fraction of the profile's run speed, clamped at both ends: crossing a band
// boundary (a jog that becomes a run) must not make the cycle crawl or race,
// and a walk is not played at a fifth speed just because the walk band starts
// low. Idle and stopping keep the authored rate — breathing and a braking step
// are not strides.
inline constexpr f64 kGaitClipSpeedMin = 0.35;
inline constexpr f64 kGaitClipSpeedMax = 1.60;

// Phase 45 foot lock (kanim locomotion): a planted foot whose world error
// exceeds this is not a plant error, it is a direction/transition mismatch —
// lock rejects it instead of dragging the root after it. The applied root
// offset is clamped to the same bound for the same reason.
inline constexpr f64 kFootLockMaxError = 0.40;
inline constexpr f64 kFootLockMaxOffset = 0.40;

// --- Camera director (stage 28) ---
// How fast the camera swings to follow the aim, 1/s.
inline constexpr f64 kCameraFollowRate = 6.0;
// A broadcast camera pulls back as the ball and player separate: this is
// the closest it ever gets, and how much further per meter between them.
inline constexpr f64 kCameraBroadcastNear = 7.0;
// A broadcast camera stays a touchline camera: the old pull-back ran to 18
// metres and turned the match into a drone shot of a toy box. It now eases
// out gently and never leaves the cinematic band.
inline constexpr f64 kCameraBroadcastPerMeter = 0.4;
inline constexpr f64 kCameraBroadcastFar = 10.5;
// The broadcast camera settles at this height above the horizon — low
// enough that the street's own walls frame the shot instead of sky.
inline constexpr f64 kCameraHomePitch = 0.40;
// The menu's cover shot: low and close on the street's hero, the way a
// street-football cover frames them — not the wide broadcast view the match
// needs to see the whole pitch.
inline constexpr f64 kMenuCameraPitch = 0.16;
inline constexpr f64 kMenuCameraDistance = 4.2;
// --- The laws of the game (stage 29) ---
// How long play is stopped for a restart (throw-in, free kick) before the
// ball is live again, in seconds.
inline constexpr f64 kRulesRestartPause = 1.2;
// A throw-in is taken from where the ball left, pulled this far back
// inside the touchline so it restarts in play rather than on the line.
inline constexpr f64 kRulesRestartInset = 0.3;
// Where a goal kick is taken from: this far back from the end line, in
// front of the goal. Further than a throw-in because a keeper plays it
// out of the six-yard area, not from the paint.
inline constexpr f64 kRulesGoalKickInset = 2.0;

// Running into an opponent faster than this is a foul, not a fair
// challenge. A tackle is legal; a charge is not.
inline constexpr f64 kRulesFoulSpeed = 3.4;
// An attacker must be at least this far beyond the last defender before
// the flag goes up: level is onside, and a hair's breadth is not offside.
inline constexpr f64 kRulesOffsideMargin = 0.5;
// Sprinting drains stamina this fast at profile stamina 1.0, per second;
// standing still recovers at this rate.
inline constexpr f64 kRulesStaminaDrain = 0.10;
inline constexpr f64 kRulesStaminaRecover = 0.06;
// A completely spent player still runs at this share of full pace: you
// tire, you do not stop dead.
inline constexpr f64 kRulesTiredPace = 0.55;

// How long a triggered animation clip runs before it retires, in seconds.
// Real clip lengths arrive with the skeleton work; this keeps a triggered
// move visible for a sensible beat in the meantime.
inline constexpr f64 kTriggerClipSeconds = 0.8;
// Cross-fade between two clips on the same rig instead of snapping from the
// old pose to the new one. The clip files in assets are separate one-clip
// FBX exports, so the transition is owned by the runtime, not the importer.
inline constexpr f64 kAnimationBlendSeconds = 0.15;

// --- Arena mode (stage 30) ---
// A shot leaves the muzzle at about chest height, not from the floor.
inline constexpr f64 kArenaMuzzleHeight = 0.35;
// A downed fighter respawns after this long, at their own end.
inline constexpr f64 kArenaRespawnTime = 3.0;
// How wide the computer fighters' aim wanders at skill 0, in radians.
// A perfect AI is a dead shot, so skill has to spoil the aim.
inline constexpr f64 kArenaAiSpread = 0.30;
// Computer fighters only shoot when the target is roughly in front.
inline constexpr f64 kArenaAiAimCone = 0.9;
// How far a computer fighter holds off its target: close enough to shoot,
// far enough that a firefight is not decided by who bumped into whom.
inline constexpr f64 kArenaEngageRange = 8.0;
// Sideways offset so a squad advances spread out, not in single file.
inline constexpr f64 kArenaSpreadOut = 3.0;

// The match clock blows a whistle at kick-off and at full time, and warns
// when the last stretch begins.
inline constexpr f64 kMatchFinalWhistleWarning = 30.0;
// A broadcast shot frames the midpoint of the play, biased toward the ball
// because that is what the viewer is watching.
inline constexpr f64 kCameraBallBias = 0.65;

// --- Weather and the clock (stage 24) ---
// The hours the sun crosses the horizon. They are also the gameplay night
// boundaries, and they are the same crossings the sun's arc in kimia/Sky.h
// makes: an arc that peaks at 12:00 is symmetric about it, so a 06:00 sunrise
// puts sunset at 18:00. (It used to say 19:00, which made the editor call the
// hour "day" while its own daylight had already fallen to the floodlight
// floor — and while the offline renderer had the sun down.)
inline constexpr f64 kWorldSunrise = 6.0;      // before this it is night
inline constexpr f64 kWorldSunset = 18.0;      // from this hour it is night
inline constexpr f64 kWorldNightLight = 0.12;  // floodlights: never pitch black

// --- Object builder constants (all chosen from menus) ---
inline constexpr f64 kWorldBlockSmall = 0.5;
inline constexpr f64 kWorldBlockMedium = 1.0;
inline constexpr f64 kWorldBlockLarge = 2.0;
inline constexpr f64 kWorldWallShort = 3.0;
inline constexpr f64 kWorldWallMedium = 6.0;
inline constexpr f64 kWorldWallLong = 9.0;
inline constexpr f64 kWorldGoalSmall = 2.0;
inline constexpr f64 kWorldGoalMedium = 3.0;
inline constexpr f64 kWorldGoalLarge = 4.0;
inline constexpr f64 kWorldGoalHeight = 2.0;
// Hole («سوراخ», golf scoring): the ball is in when its centre is within
// kWorldHoleCapture of the cup centre AND slower than kWorldHoleCaptureSpeed —
// the reference golf rule. Drawn as a flat dark disc of kWorldHoleRadius.
inline constexpr f64 kWorldHoleRadius = 0.22;
inline constexpr f64 kWorldHoleCapture = 0.28;
inline constexpr f64 kWorldHoleCaptureSpeed = 5.0;
inline constexpr f64 kWorldHoleDepth = 0.02;  // disc thickness (sits flush in the ground)
// Shot mode («mode shot»): aim turns at this rate, the charge fills 0 -> 1
// in 1/kWorldChargeRate seconds and wraps, and a rolling ball is "at rest"
// below kWorldShotStopSpeed (the next shot is taken from there).
inline constexpr f64 kWorldAimRate = 0.9;     // radians per second
inline constexpr f64 kWorldChargeRate = 0.9;  // power per second
inline constexpr f64 kWorldShotStopSpeed = 0.05;
inline constexpr f64 kWorldPlaceSpeed = 2.0;      // ghost/move speed
inline constexpr f64 kWorldPlaceSpeedFine = 0.5;  // with Shift (ریز)
inline constexpr f64 kWorldNudgeStep = 0.1;       // inspector: position/scale per tap

}  // namespace kimia
