#pragma once

#include <kimia/AgentWalker.h>
#include <kimia/Loot.h>
#include <kimia/Animator.h>
#include <kimia/MotionMatching.h>
#include <kimia/Architecture.h>
#include <kimia/AssetManager.h>
#include <kimia/AssetPipeline.h>
#include <kimia/GameProfile.h>
#include <kimia/Hud.h>
#include <kimia/Input.h>
#include <kimia/Library.h>
#include <kimia/Lobby.h>
#include <kimia/WorldTuning.h>  // kTournamentCrews: the tournament book
#include <kimia/NetSession.h>
#include <kimia/NeuralPolicy.h>
#include <kimia/Particles.h>
#include <kimia/Logic.h>
#include <kimia/Picking.h>
#include <kimia/Physics.h>
#include <kimia/Scene.h>
#include <kimia/SceneHistory.h>
#include <kimia/Types.h>
#include <kimia/Vec.h>
#include <kimia/WorldTuning.h>

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace kimia {

// Game-object kinds, inferred from entity names (fully SceneIO-v1
// compatible — nothing extra is stored in the file):
//   "Player" -> player, "Ball" -> ball, "Wall_*" -> wall,
//   "Block_*" -> block, "Goal*" -> goal, "Crate_*" -> dynamic crate,
//   "Model_*" -> placed mesh file (OBJ/FBX), "Hole_*" -> golf cup,
//   anything else -> decoration.
enum class ObjectKind { Player, Ball, Block, Wall, Goal, Crate, Model, Hole, Decoration };

ObjectKind objectKindForName(const std::string& name);
bool isPhysicsObject(ObjectKind kind);           // block/wall/goal: static colliders
bool isLegacyGoalPart(const std::string& name);  // GoalPostLeft/Right/Bar

// Dynamic crates: a fixed 1x1x1 box the player can shove and kick. Crates
// fall under gravity, rest on the floor/blocks, stack on each other and
// collide with the ball (they can push it into the goal).
inline constexpr f64 kWorldCrateSize = 1.0;
inline constexpr f64 kWorldCrateMass = 1.0;
inline constexpr f64 kWorldCrateRestitution = 0.25;
inline constexpr f64 kWorldCrateFriction = 0.5;
inline constexpr f64 kWorldCrateRollingFriction = 0.05;
inline constexpr f64 kWorldCrateKickScale = 0.6;  // kick speed = ball kick * 0.6
inline constexpr f64 kWorldCrateKickUp = 0.8;     // plus a small pop
inline constexpr f64 kWorldBallMass = 0.4;        // the ball is lighter than a crate

// Placed model files (OBJ/FBX): uniform size multiplier chosen from a menu.
inline constexpr f64 kWorldModelSmall = 0.5;
inline constexpr f64 kWorldModelMedium = 1.0;
inline constexpr f64 kWorldModelLarge = 2.0;

struct PlayerConfig {
  f64 speed = kWorldPlayerNormal;
  Vec3 color{0.2, 0.5, 0.9};
};

struct BallConfig {
  BallType type = BallType::Accurate;
  f64 radius = 0.12;
  f64 restitution = 0.40;
  f64 friction = 0.40;
  f64 rollingFriction = 0.22;
  Vec3 color{0.95, 0.95, 0.92};
};

struct EnvironmentColors {
  Vec3 floor{0.22, 0.45, 0.24};
  Vec3 clear{0.40, 0.62, 0.88};
};

// The user-authored world: the answers to the editor's questions plus a
// SceneIO-v1 scene (ground + the objects the user built). Worlds serialize
// through WorldIO.
struct WorldData {
  std::string name = "MyWorld";
  // The rules and variables that make this world a GAME rather than a
  // scene (visual logic). Empty for every world built before it existed.
  LogicBook logic;
  // The interface the user laid out for their own game. Empty means the
  // engine's built-in HUD, exactly as before.
  HudLayout hud;
  // Particle recipes belonging to this game.
  EmitterBook emitters;
  // The game's controls: actions and how they are triggered.
  InputMap input;
  std::map<u32, f64> characterAiPowers;  // stable team/formation-slot keys, authored overrides
  std::vector<architecture::Level> architectureLevels;
  GameProfile profile;  // the game this world belongs to (copied on create)
  PlayerConfig player;
  BallConfig ball;
  EnvironmentKind environment = EnvironmentKind::Grass;
  Scene scene;
  u32 score = 0U;
  // Hole scoring: the best (lowest) completed round on this course, kept in
  // the world file so a personal record survives closing the game. 0 = no
  // round finished yet. A round only counts when every cup was holed.
  u32 bestRound = 0U;
  // Match mode (stage 22): goals per side, saved with the world so a match
  // in progress survives a save/load. Team 1 is the human's side.
  u32 scoreTeam1 = 0U;
  u32 scoreTeam2 = 0U;

  f64 halfLength() const { return profile.halfLength(); }  // Z
  f64 halfWidth() const { return profile.halfWidth(); }    // X
};

void applyBallType(BallConfig& ball, BallType type);
EnvironmentColors environmentColors(EnvironmentKind kind);

// Resets the world to its profile's defaults (player speed, ball type,
// environment) — the answers the user has not given yet.
void applyProfileDefaults(WorldData& world);

// Fills world.scene with an EMPTY ground (just the floor plane, sized by the
// profile's field) — the user builds their game on it object by object.
void buildEmptyWorldScene(WorldData& world);

// Runtime-only belongings from one eliminated fighter. Never serialized as
// scene geometry. The map key used by WorldEditor is the fighter ID.
struct ArenaLootDrop {
  Vec3 position;
  LootInventory contents;
};

// The option-driven editor / builder. Every interaction is a menu option
// (Num1..Num6 taps) or a named action; nothing requires a keyboard.
//
//   Main ─ Create World ─ «کدام بازی؟» (profile) ─> Builder ─ Catalog ─ questions ─> Place
//                                                       ├─ Manage (list/move/delete/color)
//                                                       ├─ Environment
//                                                       ├─ PLAY ─> Play <-> Goal
//                                                       └─ Save / Main
class WorldEditor {
 public:
  WorldEditor();

  // --- Game profiles (the games this engine can make) ---
  // Built-ins plus every *.kimiaprofile in the profile directory; the menu
  // «دنیای جدید» lists them all (5 per page + «بیشتر…»/«بازگشت»), the empty
  // project first and the built-in games right after it.
  void setProfileDirectory(const std::string& dir);
  const std::string& profileDirectory() const { return profileDir_; }
  void refreshProfiles();
  usize profileCount() const { return profiles_.size(); }
  const GameProfile& profileAt(usize index) const { return profiles_[index]; }
  const GameProfile& profile() const { return world_.profile; }  // the current world's game
  bool choosingProfile() const { return screen_ == Screen::AskProfile; }

  // --- Menu model (what the web page shows) ---
  std::string menuTitle() const;
  std::vector<std::string> optionLabels() const;                     // bound to Num1..Num6
  std::vector<std::pair<std::string, std::string>> holdPad() const;  // label, key
  std::vector<std::pair<std::string, std::string>> tapPad() const;   // label, key

  void choose(i32 optionIndex);  // a menu option was tapped
  void resetBall();              // play: put the ball back at its spawn
  void backToMenu();             // play: leave the game, back to the builder
  bool quitRequested() const { return quitRequested_; }

  // --- The published game's menu (Title/ModeSelect/Controls/Paused) ---
  void showTitle();              // published game with a menu: land on Title
  void pauseGame();              // Play -> Paused (keeps the match state)
  void resumeGame();             // Paused -> Play
  bool menuCinematic() const;    // menu screens orbit the scene slowly
  const char* currentScreenName() const { return screenName(screen_); }
  i32 menuMode() const { return menuMode_; }
  static const char* menuModeName(i32 mode);
  i32 menuRegion() const { return menuRegion_; }
  static const char* menuRegionName(i32 region);
  // Loads a district's world (menuRegionName) as the playable scene and
  // lands on the title. False (scene untouched) when the file won't load.
  bool chooseRegion(i32 region);

  // --- Import directory (files the user can place in the scene) ---
  // The editor lists OBJ/FBX files from this directory in the catalog and
  // the user places them as Model_* entities (Unity-style: drop a file into
  // the project assets folder, place it in the scene).
  // Where a world's stored asset paths are looked up. Setting it also points
  // the editor's asset manager at the same folder, so the editor, the frame's
  // draw-list builder and the Workbench all resolve through one cache.
  void setImportDirectory(const std::string& dir) {
    importDir_ = dir;
    assets_.setProjectRoot(dir);
  }
  const std::string& importDirectory() const { return importDir_; }
  // The one place this world's meshes, material tables, skeletons and images
  // are read (Documentation/Assets.md). The frame loop asks the same
  // manager, so a file is parsed once for the whole session.
  AssetManager& assetManager() { return assets_; }
  const AssetManager& assetManager() const { return assets_; }
  // Resolves a world-stored asset path against the configured project assets
  // folder without changing the path saved in the .kimia file, returning the
  // caller's own spelling when the file is nowhere (so a missing-file message
  // stays readable). World files may outlive the process working directory
  // (especially published games), so anything that opens a file by hand must
  // go through this. Anything that goes through assetManager() does not need
  // to: the manager resolves internally.
  std::string assetPath(const std::string& file) const;
  void refreshImportFiles();
  usize importFileCount() const { return importFiles_.size(); }
  const std::string& importFileAt(usize index) const { return importFiles_[index]; }

  // --- World lifecycle ---
  const WorldData& world() const { return world_; }
  bool hasWorld() const { return hasWorld_; }
  void setWorldPath(const std::string& path) { worldPath_ = path; }
  const std::string& worldPath() const { return worldPath_; }
  void createWorld();                            // fresh EMPTY ground with the current profile
  void createWorld(const GameProfile& profile);  // fresh EMPTY ground for this game
  bool loadWorld(const std::string& path, std::string& error);
  // Import project text transactionally without changing the configured save path.
  bool loadWorldText(const std::string& text, std::string& error);
  bool saveWorld(const std::string& path, std::string& error);
  std::string lastError() const { return lastError_; }

  // Scene-only edit transactions. Call under the editor lock, and do not
  // mutate the scene between begin and commit except for the intended edit.
  SceneHistory::Transaction beginSceneEdit();
  bool commitSceneEdit(SceneHistory::Transaction transaction);
  bool undoSceneEdit(std::string& error);
  bool redoSceneEdit(std::string& error);
  bool canUndoSceneEdit() const;
  bool canRedoSceneEdit() const;
  bool sceneHistoryLimited() const { return sceneHistory_.limited(); }
  void clearSceneHistory() { sceneHistory_.clear(); }

  const std::vector<architecture::Level>& architectureLevels() const { return world_.architectureLevels; }
  bool createArchitectureLevel(const std::string& name, f64 elevation, std::string& id, std::string& error);
  bool updateArchitectureLevel(const std::string& id, const std::string& name, f64 elevation, std::string& error);
  bool deleteArchitectureLevel(const std::string& id, std::string& error);
  // Empty id unassigns. Validates the entire batch before changing any tag.
  bool assignArchitectureLevel(const std::string& id, const std::vector<std::string>& names, std::string& error);

  // --- Builder info (for rendering) ---
  Vec3 ghostPosition() const { return ghost_; }
  void setGhostPosition(const Vec3& position) { ghost_ = position; }
  ObjectKind ghostKind() const { return pendingKind_; }
  f64 ghostSize() const { return pendingSize_; }     // block size / wall length / goal width
  bool ghostAxisZ() const { return pendingAxisZ_; }  // wall axis
  const EntityData* selectedEntity() const;          // in manage screens
  bool placing() const { return screen_ == Screen::Place; }
  bool movingObject() const { return screen_ == Screen::Move; }
  bool selectingObject() const {
    return screen_ == Screen::Manage || screen_ == Screen::Inspector || screen_ == Screen::Move ||
           screen_ == Screen::ConfirmDelete || screen_ == Screen::AskColor;
  }
  // Screens where the arrow keys orbit the camera instead of moving anything.
  bool cameraControlled() const {
    return screen_ == Screen::Builder || screen_ == Screen::Manage || screen_ == Screen::Inspector ||
           screen_ == Screen::AskColor || screen_ == Screen::ConfirmDelete ||
           screen_ == Screen::AskEnvironment;
  }
  usize managedCount() const { return managed_.size(); }
  usize managedIndex() const { return managedIndex_; }
  std::string managedName() const;
  std::string managedKindName() const;
  void selectManagedAt(usize listIndex);  // hierarchy pick -> Inspector
  void nudgeSelectedPosition(f64 dx, f64 dy, f64 dz);
  void nudgeSelectedScale(f64 delta);
  usize goalCount() const;    // goal groups (legacy trios count as one)
  usize objectCount() const;  // all entities except the ground
  usize physicsBoxCount() const { return physics_.boxCount(); }
  // Stage 39: is this world playing contact? True when the profile said
  // `contact on`; the HUD and the tests read it instead of guessing from the
  // number of bodies that moved.
  bool contactPlay() const { return world_.profile.contactPhysics; }
  usize characterCount() const { return physics_.characterCount(); }
  // The player ids, ascending — the deterministic walk the HUD and the
  // Workbench count on instead of assuming the ids are dense.
  std::vector<u32> characterIds() const { return physics_.characterIds(); }
  bool characterStaggered(u32 id) const { return physics_.characterStaggered(id); }
  CharacterMotion characterMotion(u32 id) const { return physics_.characterMotion(id); }
  usize physicsDynamicCount() const { return physics_.dynamicBoxCount(); }
  usize dynamicBoxCount() const { return physics_.dynamicBoxCount(); }
  // A crate's position: the physics body while playing, the placed entity
  // position while building (crates reset to their placed spots on PLAY).
  Vec3 cratePosition(const std::string& name) const;
  f64 ballMassKg() const;
  f64 crateMassKg(const std::string& name) const;

  // --- Play simulation ---
  void update(f64 hostSeconds);
  // The world's player pace (the editor's کند/معمولی/تند menu). When the
  // controlled entity carries a motor, this writes the motor's top speed too:
  // one number the menu and the feet agree on.
  void setPlayerPace(f64 speed);
  f64 playerPace() const;
  void setMoveInput(f64 x, f64 z);  // held direction (-1..1 per axis)
  void setFineMove(bool fine) { fine_ = fine; }
  bool playing() const {
    return screen_ == Screen::Play || screen_ == Screen::Goal || screen_ == Screen::RoundEnd;
  }
  bool celebrating() const { return screen_ == Screen::Goal; }
  // Where the person this phone plays stands. Outside the net match that is
  // the primary character, exactly as always; in one it is this phone's
  // seat. A VIEW question (camera, Player figure, HUD) — the simulation
  // reads playerPos_ internally and never this, which is what keeps phones
  // with different seats bit-identical.
  Vec3 playerPosition() const;
  // The remote pilot (kimia/AgentWalker.h): an outside agent's hands on
  // this same player — held heading-relative movement, look, jump and
  // camera, driven through the very setters a keyboard uses. Inactive
  // until an agent session starts one; owns no simulation of its own.
  AgentWalker& agentWalker() { return agentWalker_; }
  const AgentWalker& agentWalker() const { return agentWalker_; }
  bool physicsCharacterOnGround() const { return physics_.character()->onGround; }
  // A digest of every piece of state two phones executing the same input
  // frames must agree on: all scene transforms, the ball and character
  // bodies, the scores and the match clock. Hashed as raw f64 bits — the
  // simulation is deterministic (fixed 1/120 accumulator, f64 throughout),
  // so lockstep states are bit-identical and can be compared whole. Equal
  // hashes mean one match; a mismatch is the desync alarm the network layer
  // raises before falling back to a snapshot.
  u64 stateHash() const;
  // گلِ طلایی: full time arrived with the scores level and the profile's
  // street rule on — the clock is dead, the game is not, and the next goal
  // wins it (the HUD clock reads GOLDEN while it lasts).
  bool goldenGoalActive() const { return goldenGoalActive_; }

  // --- Squads (stage 21) ---
  // A profile with «team N» greater than 1 fills the pitch on entering PLAY:
  // N - 1 team-mates on the player's side (team 1) and N opponents (team 2).
  // They are solid physics characters, so the player and the ball collide with
  // them. Without «slot» lines they stand in one flat row (what every profile
  // ever did); with them, each player takes the place the profile names. The
  // engine only places bodies — it never invents the pitch itself.
  u32 teamSize() const { return world_.profile.teamSize; }
  // Where this player was told to play, or null when the profile has no shape
  // (or the id is the human, who is not given a slot: the human is the last
  // slot of their side and walks wherever the stick says).
  const SquadSlot* squadSlotFor(u32 id) const;
  // The side's own order: 0 is the first slot the profile wrote, and the human
  // is always the last. kPrimaryCharacter gets teamSize - 1.
  u32 squadIndexFor(u32 id) const;
  u32 squadCount() const { return static_cast<u32>(physics_.characterCount()); }
  std::vector<u32> squadIds() const { return physics_.characterIds(); }
  Vec3 squadPosition(u32 id) const;  // origin when the id is unknown
  u32 squadTeam(u32 id) const;       // 0 when the id is unknown
  // How fast this character is moving along the ground, and which way it
  // faces. The renderer needs both to animate a figure (stage 33): pace
  // drives the stride, heading turns the body.
  f64 squadSpeed(u32 id) const;
  f64 squadFacing(u32 id) const;
  bool squadAirborne(u32 id) const;
  // A clock that only advances while the world is being played, so the
  // walk cycle freezes with the game instead of running in the menus.
  f64 figureClock() const { return figureClock_; }

  // --- The alley lobby (Street Iran, phase 0) ---
  // An online room is not a list of names. The kids who have arrived sit on
  // the curbs of THIS world — one seated figure per taken seat, team 1 on the
  // left curb and team 2 on the right, humans and bots alike — and whoever is
  // ready stands up. The match starts in the same alley. The world draws the
  // room and takes the player's taps; the transport (Engine/Net LobbyHost /
  // LobbyClient) is the caller's, which hands each new roster in with
  // showLobby and carries the wishes out with drainLobbyWishes.
  void showLobby(const net::Roster& roster, const std::string& myClientId, bool host);
  bool inLobby() const { return screen_ == Screen::Lobby; }
  const net::Roster& lobbyRoster() const { return lobbyRoster_; }
  bool lobbyHost() const { return lobbyHost_; }
  void leaveLobby();  // back to the builder; the curbs empty
  // The host said go: everyone gets up and the match kicks off in this
  // same street (the profile's squads, the usual kick-off). Lobby only.
  bool startLobbyMatch();
  // Where seat `index` of the roster sits: on the curb just outside the
  // touchline, the row centred on the halfway line.
  Vec3 lobbySeatPosition(usize index) const;
  bool squadSeated(u32 id) const;            // sitting on a curb (not ready yet)
  const net::Seat* squadSeat(u32 id) const;  // who this figure is; nullptr outside the lobby
  enum class LobbyWish { Ready, Unready, SwitchTeam, AddBots, Start, Leave };
  std::vector<LobbyWish> drainLobbyWishes();

  // --- Networked match (Street Iran, phase 0) ---
  // The lobby's last act hands the match to a lockstep ledger (Engine/Net
  // NetSession): every phone executes the same TickFrame at the same tick,
  // so one ball, one clock and one score exist across the room. The seat ->
  // character map is positional and identical everywhere: seat 0 is the
  // primary character (team 1's first slot), team 1's other seats follow in
  // creation order, then team 2's. A seat the ledger marks `bot` stays with
  // the AI — including a human's seat the network handed over mid-match.
  //
  // `netSeat_` is only about the VIEW: which character is "mine" for the
  // camera, the Player figure and the HUD. It never enters the simulation,
  // so two phones with different seats stay bit-identical (stateHash).
  void setNetSeat(i32 seat) {
    netSeat_ = seat;
    // Neural floating-point inference has not been validated for cross-device
    // lockstep; never silently run different models on different peers.
    if (seat >= 0) aiMode_ = AiMode::Code;
    if (seat < 0) {  // back to the local game: no frame, no driven seats
      netPlay_ = false;
      netFrameFresh_ = false;
      netDriven_.clear();
    }
  }
  i32 netSeat() const { return netSeat_; }
  bool netMode() const { return netSeat_ >= 0; }
  // The character this phone looks through: kPrimaryCharacter outside the
  // net match (exactly as before).
  u32 localCharacter() const;
  // Seat -> character, or 0 when the world has no such player.
  u32 netCharacterOf(usize seat) const;
  // Play exactly this tick: the same frame on every phone. Call it before
  // update() and call update() only for ticks that arrived — that pairing IS
  // the lockstep. Outside net mode this is ignored.
  void applyNetTick(const net::TickFrame& frame);

  // --- Match (stage 22; duels since 0.29) ---
  // A profile is a match when it fields squads AND runs a clock. A lone
  // player with a clock is a street duel: the human plus one opponent,
  // the same two goals, the same whistle. Golf stays untouched: one
  // player and NO clock is still just a kickabout, never a match.
  // The two goals become team property: the one on -Z is team 2's, the one
  // on +Z is team 1's, and a ball crossing a goal line scores for the OTHER side.
  bool matchMode() const { return world_.profile.teamSize >= 1U && world_.profile.matchSeconds > 0.0; }
  u32 teamScore(u32 team) const;                  // 0 for any team but 1 and 2
  f64 matchClock() const { return matchClock_; }  // seconds left (counts down)
  bool matchOver() const { return matchOver_; }
  // Half time switches ends: the teams swap goals, the camera and the stick
  // turn 180° with them, and the second half plays the other way round.
  bool sidesSwapped() const { return sidesSwapped_; }
  u32 matchWinner() const;             // 1, 2, or 0 for a draw / unfinished
  std::string matchClockText() const;  // "5:00", "0:07"
  std::string matchScoreText() const;  // "MA 2 - 1 ANHA"
  // Hand a goal to a side directly. The goal lines call this themselves; it
  // is public so a referee (or a test) can award one.
  void creditGoal(u32 team);
  Vec3 ballPosition() const;
  Vec3 ballVelocity() const;
  u32 score() const { return world_.score; }

  // Shot mode (profile «mode shot», e.g. golf): the arrows aim, holding
  // «شوت» charges, releasing shoots the resting ball. One shot = one stroke;
  // a hole resets the stroke count. The aim direction is on the ground plane.
  bool shotMode() const { return world_.profile.mode == PlayMode::Shot; }
  bool holeScoring() const { return world_.profile.scoring == Scoring::Hole; }
  void setShootHeld(bool held);  // hold to charge, release to shoot
  bool charging() const { return charging_; }
  bool ballAtRest() const;                // a shot can be taken
  f64 aimYaw() const { return aimYaw_; }  // radians, 0 = toward -Z
  Vec3 aimDirection() const;
  f64 power() const { return power_; }  // 0..1 while charging (wraps)
  u32 strokes() const { return strokes_; }
  f64 shotSpeed(f64 power) const;  // kickBase + power * kickSpeedScale
  usize holeCount() const;

  // A course («scoring hole»): the cups are played in name order, Hole_1
  // first. Only the current cup captures the ball; holing it moves the game
  // to the next cup (same ball position: the next tee is where you are, like
  // mini-golf) and records the strokes on the scorecard. After the last cup
  // the round ends with the scorecard screen («پایان دور»). The rating of a
  // cup is the profile's `par`; the total is compared with par * cups.
  usize currentHole() const { return currentHole_; }                // 0-based index into the sorted cups
  std::string currentHoleName() const;                              // "Hole_3" ("" if the course has no cup)
  const std::vector<u32>& scorecard() const { return scorecard_; }  // strokes per holed cup
  u32 totalStrokes() const;
  u32 par() const { return world_.profile.par; }
  i32 scoreToPar() const;  // totalStrokes - par * holed cups (negative = under par)
  bool roundOver() const { return screen_ == Screen::RoundEnd; }
  std::string scorecardText() const;  // «۳ ۲ ۴ | جمع ۹ | پار ۹ | برابر پار»

  // The personal record on this course: the lowest total of a round in which
  // every cup was holed. 0 = no completed round yet. It is written into the
  // world file, so it survives quitting; `bestRoundIsNew()` is true while the
  // round-over screen is showing a round that just beat (or set) the record.
  u32 bestRound() const { return world_.bestRound; }
  bool bestRoundIsNew() const { return bestIsNew_; }

  // --- Wind (profile `wind <speed> <direction>`) ---
  // A constant horizontal breeze on the airborne ball, straight from the
  // world's profile. Calm (speed 0) unless the profile asks for it.
  f64 windSpeed() const { return world_.profile.windSpeed; }
  f64 windDirection() const { return world_.profile.windDirection; }
  bool windActive() const { return world_.profile.windSpeed > 0.0; }
  // Where the wind blows, as a unit vector on the ground plane ({0,0,0} when
  // calm) — the same convention as aimDirection().
  Vec3 windVector() const;
  // "WIND 3 <-" / "WIND 3 ->" / "WIND 3 ^" / "WIND 3 v": the compass arrow is
  // relative to the CAMERA behind the ball (i.e. relative to the aim), so the
  // player reads "the wind pushes my shot left". Empty when calm.
  std::string windHudText() const;

  // --- Weather and the clock (stage 24) ---
  bool raining() const;
  bool night() const;
  f64 pitchWetness() const;        // 0 dry .. 1 slick; the greater of rain and wet
  f64 sunHeight() const;           // -1 deep night .. 1 noon
  f64 daylight() const;            // 0 dark .. 1 full sun (floored by floodlights)
  std::string skyHudText() const;  // "19:30 NIGHT RAIN WET", empty when plain

  // Debug/test hooks.
  void setAimYaw(f64 yaw) {
    if (netPlay_) return;  // aim is local flavour the ledger does not carry yet
    aimYaw_ = yaw;
  }
  // Overrides the profile's computer skill for this world. Setting 0 puts
  // the squads back to statues, which is how tests isolate everything that
  // is not the AI.
  // Places a squad member. Tests use it to build the exact situation they
  // are checking (an offside line, a challenge) instead of waiting for the
  // computer players to wander into one.
  void setSquadPosition(u32 id, const Vec3& position);
  // Persistent team/formation-slot overrides; omitted players use authored role power
  // or 1.0. The resulting factor multiplies the profile skill.
  // Randomization uses integer arithmetic, never std::uniform_real_distribution.
  // Saves the seed in the profile; explicitly authored roles are not randomized.
  bool setCharacterAiPower(u32 id, f64 power);
  f64 characterAiPower(u32 id) const;
  void randomizeCharacterAiPower(u32 seed);
  void clearCharacterAiPower() {
    aiPower_.clear();
    world_.characterAiPowers.clear();
  }
  // Physical challenge: refuses teammates, distant players and animated worlds.
  f64 challengeCharacter(u32 attacker, u32 victim);
  void setAiSkill(f64 skill) { world_.profile.aiSkill = skill < 0.0 ? 0.0 : (skill > 1.0 ? 1.0 : skill); }

  // --- Ball control (stage 23) ---
  // Curl for the NEXT shot/pass, -1..1 (negative = left, positive = right).
  // It is a held stick, so it survives until the shot is taken and resets.
  void setCurl(f64 curl);
  f64 curl() const { return curl_; }
  // Dribbling is a DELIBERATE skill, held down like a sprint button: with
  // it held, a ball at the feet is carried instead of blasted. Released
  // (the default) every kick behaves exactly as it always has.
  void setDribbleHeld(bool held) { dribbleHeld_ = held; }
  bool dribbleHeld() const { return dribbleHeld_; }
  // True while the ball is actually being carried at the feet right now.
  bool dribbling() const { return dribbling_; }
  // Ball spin right now, radians/second (0 when there is no ball).
  Vec3 ballSpin() const;
  // --- Skill moves (stage 26) ---
  // Which trick the player is performing right now.
  enum class Trick { None, Nutmeg, Roulette, Juggle };

  // Starts a trick. It only works when the profile allows tricks, the ball
  // is at the player's feet, and no other trick is already running — you
  // cannot cancel out of a trick to dodge the risk. False when refused.
  bool startTrick(Trick trick);
  Trick currentTrick() const { return trick_; }
  bool trickActive() const { return trick_ != Trick::None; }
  // How far through the current trick, 0..1 (0 when none is running).
  f64 trickProgress() const;
  // Style points banked so far this round. Only COMPLETED tricks score.
  u32 styleScore() const { return styleScore_; }
  // The last trick that completed, for the HUD flash.
  Trick lastTrick() const { return lastTrick_; }
  // Panna — «لایی»: the street score that counts nutmegs, one per team. A
  // landed nutmeg trick and a ball that slips through a stance both count.
  u32 pannaCount(u32 team) const { return team == 2U ? pannas2_ : (team == 1U ? pannas1_ : 0U); }
  // The HUD announcement line — a landed trick, a panna, half time — or ""
  // when nothing is being announced.
  std::string hudAnnounceText() const;

  // --- Gamebreaker (stage 38) ---
  // Landed tricks and pannas pour their style points into the meter;
  // gamebreakerCharge() is that fill, 0..1, and 1.0 means READY.
  f64 gamebreakerCharge() const { return gamebreakerCharge_; }
  bool gamebreakerReady() const { return gamebreakerCharge_ >= 1.0 && !gamebreakerActive_; }
  bool gamebreakerActive() const { return gamebreakerActive_; }
  // How many seconds of the powered-up window are left (0 when it is off).
  f64 gamebreakerSeconds() const { return gamebreakerActive_ ? gamebreakerTimer_ : 0.0; }
  // Spends the full meter. For kGamebreakerSeconds the player's kick is a
  // Gamebreaker shot (kGamebreakerShotBoost power — «شوتِ ویژه») and a goal
  // scored by the player's side counts DOUBLE («امتیازِ دوبرابر»). False
  // when the meter is not full or the match is not live.
  bool activateGamebreaker();
  // HUD line: the meter's bar, or the live countdown — "" when it has
  // nothing to say (tricks off, or not a match).
  std::string gamebreakerHudText() const;

  // --- Street tournament (stage 37) ---
  // A 4-crew knockout ladder: the player's crew plays their own fixtures for
  // real — the semi-final, then the final or the third-place match — while
  // the fixtures they cannot play come back as LABELLED simulated results
  // (the same tournament every run). Start it from the end-of-match screen,
  // play, and «بازی بعدی» walks the ladder.
  bool startTournament();
  bool tournamentActive() const { return tournamentActive_; }
  bool tournamentComplete() const { return tournamentComplete_; }
  // 0 = the semi-final, 1 = the final (or the third-place match).
  u32 tournamentMatch() const { return tournamentMatch_; }
  // Whose fixture this is: "SEMI" / "FINAL" / "3RD".
  const char* tournamentRoundName() const;
  // Crew names: 0 = MA (the player), 1 = ANHA, 2 = BACHEHA, 3 = KOOCH.
  static const char* tournamentCrewName(u32 crew);
  // The bracket for the HUD: booked results, (SIM) fixtures, the next tie,
  // and the champion once the ladder is done.
  std::vector<std::string> tournamentHudLines() const;
  // The end-of-match button: the next fixture of the ladder. False when the
  // ladder is done.
  bool tournamentNextMatch();
  // Leave the ladder where it stands (back to ordinary kickabouts).
  void endTournament();
  // Name for the HUD/tests: "NUTMEG" / "ROULETTE" / "JUGGLE" / "".
  static const char* trickName(Trick trick);
  // HUD line: "NUTMEG!" while a trick runs. Empty otherwise — the banked
  // style and panna live on the scoreboard line now.
  std::string trickHudText() const;
  // True when this world's profile has skill moves switched on.
  bool tricksEnabled() const { return world_.profile.tricks; }
  // Why the last trick tap was refused. A button that silently does nothing
  // reads as broken, so every refusal has a name the HUD can show.
  enum class TrickRefusal { None, NoBall, NoOpponent, Busy, NotPlayable, NetPlay };
  TrickRefusal lastTrickRefusal() const { return trickRefusal_; }
  // Short Persian reason for the last refusal, fresh for a couple of
  // seconds; empty once the moment has passed. For the browser's title.
  std::string trickRefusalText() const;
  // The same reason as the in-frame HUD sees it (ASCII bitmap font).
  std::string trickRefusalHudLine() const;

  // --- Computer players (stage 27) ---
  // Neural inference is opt-in and requires a validated model. It is disabled
  // in network play until peers can verify the same weights and arithmetic.
  enum class AiMode { Code, Neural };
  bool setAiMode(AiMode mode);
  AiMode aiMode() const { return aiMode_; }
  bool setNeuralPolicy(const NeuralPolicy& policy);
  bool hasNeuralPolicy() const { return neuralPolicyLoaded_; }
  bool hasNeuralPositionPolicy() const { return neuralPolicyLoaded_ && neuralPolicy_.hasPositionWeights(); }
  // 0 = both teams, 1/2 = that team only (useful for controlled evaluation).
  bool setNeuralTeam(u32 team);
  u32 neuralTeam() const { return neuralTeam_; }
  // Experimental short-horizon moving-defender pass filter; off by default,
  // applies only to the neural side in local play, and is not persisted.
  void setNeuralPredictivePass(bool enabled) { neuralPredictivePass_ = enabled; }
  bool neuralPredictivePass() const { return neuralPredictivePass_; }

  // How sharp this world's computer players are, 0 (statues) .. 1.
  f64 aiSkill() const { return world_.profile.aiSkill; }
  bool aiActive() const { return world_.profile.aiSkill > kAiIdleSkill && squadCount() > 1U; }
  // What a computer player is doing right now. This is the answer to
  // "why is that one running there?" and the thing tests assert on.
  enum class AiRole { Idle, Keeper, Attack, Defend, Support };

  // The role the engine has given this player this frame.
  AiRole aiRole(u32 id) const;
  static const char* aiRoleName(AiRole role);
  // True when this side controls the ball, including a human within kick reach.
  bool aiHasPossession(u32 team) const;

  // --- AI decisions (stage 37) ---
  // What a computer player does with the ball. One action per carrier, chosen
  // by score; the scores are exposed so the editor can SHOW the decision
  // instead of the game merely behaving differently (phase 6 asks for a debug
  // view of role, target and decision score).
  enum class AiAction { None, Shoot, Pass, Carry };
  static const char* aiActionName(AiAction action);  // "none" / "shoot" / "pass" / "carry"

  struct AiDecision {
    AiAction action = AiAction::None;  // None = this player is not on the ball
    u32 targetId = 0U;                 // Pass: the team-mate; Shoot: the goal entity
    Vec3 target{0.0, 0.0, 0.0};        // where the ball is being sent
    f64 score = 0.0;                   // the winning score
    f64 runnerUp = 0.0;                // the next-best score (how close it was)
    f64 shootScore = 0.0;              // the three scores, always, for the debug view
    f64 passScore = 0.0;
    f64 carryScore = 0.0;
    NeuralPolicy::Inputs observation{};
    NeuralPolicy::Legal legal{};
    NeuralPolicy::Probabilities probabilities{};
    bool usedNeural = false;
  };
  // The decision for `id` from the CURRENT state. A pure function of the world:
  // calling it twice returns the same numbers, and nothing about it depends on
  // the frame rate or on any hidden state.
  AiDecision aiDecision(u32 id) const;
  // How hard a led pass to `mateId` would be to intercept, 0..1 (1 = clear).
  // Uses the same predicted endpoint as the decision and the executed pass.
  f64 aiPassLaneQuality(u32 mateId) const;
  // Where a team-mate will be in `seconds` if they keep running: the aim point
  // for a pass. Their live velocity (from the physics, which the AI itself
  // drives) is the only honest way to know, and it makes a pass to a running
  // player arrive in front of them instead of behind. Clamped to the pitch.
  Vec3 aiPassLeadTarget(u32 mateId, f64 seconds) const;

  // The middle of the net this team is shooting at. Falls back to the far
  // end of the pitch when the world has no goal built yet.
  Vec3 aiGoalMouth(u32 team, u32 shooterId = 0U) const;
  // Half the width of the mouth that goal actually is (from the goal groups in
  // the scene, or the medium default when the pitch has no nets). The keeper
  // shuffles inside THIS, not inside some generic goal constant: standing
  // outside your own posts is how a net ends up empty.
  f64 aiGoalMouthHalf(u32 team) const;

  // The character each side has sent for the ball right now (0 = nobody).
  // Only one per team: the rest hold their shape instead of swarming.
  u32 aiChaser(u32 team) const;
  // The keeper of a side: the player nearest its own goal line. 0 when the
  // side is too small to spare one.
  u32 aiKeeper(u32 team) const;
  // A bounded lateral adjustment to a code-generated support waypoint.
  // Inputs describe the three candidate lanes, not the engine source code.
  struct AiPositionDecision {
    NeuralPolicy::Inputs observation{};
    NeuralPolicy::Legal legal{};  // left, hold, right
    NeuralPolicy::Probabilities probabilities{};
    f64 offsetX = 0.0;
    bool usedNeural = false;
  };
  AiPositionDecision aiSupportPositionDecision(u32 id, const Vec3& baseline) const;
  // The optional out parameter reports the same support decision used by the
  // returned waypoint; it is reset for non-support players and code/v1 mode.
  Vec3 aiTargetFor(u32 id, AiPositionDecision* position = nullptr) const;

  // Pass a nearby ball to the closest team-mate in front of the aim, at
  // the speed that arrives at their feet. False if unavailable, out of reach,
  // paused/stopped, or during a trick or a network match.
  bool pass();
  // The team-mate a pass would find right now, 0 when there is nobody.
  u32 passTarget() const;
  void setPlayerPosition(const Vec3& position) {
    playerPos_ = position;
    physics_.resetCharacter(position);    // teleports keep the physics body in sync
    moveVelocity_ = Vec3{0.0, 0.0, 0.0};  // a teleport is not momentum
  }
  void jumpPressed() { jumpQueued_ = true; }  // consumed in the next PLAY update
  // The net wiring's one-shot grab: a queued jump moves into the ledger's
  // buttons (it comes back in the frame like every other intent), leaving
  // none behind to leak into the primary character's drive.
  bool consumeJumpTap() {
    const bool queued = jumpQueued_;
    jumpQueued_ = false;
    return queued;
  }
  void setBallPosition(const Vec3& position);
  void setBallVelocity(const Vec3& velocity);
  Vec3 crateVelocity(const std::string& name) const;
  void setCrateVelocity(const std::string& name, const Vec3& velocity);

  std::string statsLine() const;

  // --- What the camera should watch (phase 3) ---
  // The entity carrying a CameraTargetComponent with the highest weight, or
  // kNullEntity when no entity asks for the camera. While the person is
  // working on an object (selection screens) the editor ignores this: their
  // choice of object wins.
  EntityHandle cameraTargetEntity() const;
  bool aliveCameraTarget(EntityHandle handle) const;

  // --- Dialogue (phase 3) ---
  // A line is data on an entity (DialogueComponent), woken by the same trigger
  // names animations and sounds use, shown by hudLines() and saved in the
  // .kimia file. Several speakers can be on screen at once; a second line from
  // the same speaker replaces their first.
  struct ActiveDialogue {
    std::string speaker;  // the entity that said it ("" = narrator)
    DialogueComponent component;
    f64 remaining = 0.0;  // seconds left on screen
  };
  void showDialogue(const std::string& speaker, DialogueComponent line);
  // Counts a live line down; call it once with the host frame time.
  void updateDialogue(f64 seconds);
  void clearDialogue();
  // "speaker: line" per live line, in the order they started. Empty when
  // nobody is talking, which is the normal case.
  std::vector<std::string> dialogueLines() const;
  // Starts every line on `entityName` whose trigger matches. Returns how many
  // started; a name that does not exist or a line with no trigger starts none.
  usize fireDialogue(const std::string& entityName, const std::string& trigger);
  // Starts every line in the world listening to `trigger`. fireTrigger() calls
  // this, so a key or a game event that plays a clip and a sound also speaks.
  usize fireDialogueTrigger(const std::string& trigger);

  // --- On-frame HUD (drawn by the app with the bitmap font) ---
  // Short ASCII lines for the top-left of the frame while playing: what the
  // player needs at a glance without reading the stats line. Empty outside
  // PLAY. Hole scoring: "HOLE 2/3  PAR 3", "STROKE 1  TOTAL 4", "IN! 2 STROKES"
  // or "ROUND OVER  9 (PAR 9)  EVEN"; gate scoring: "SCORE 3", "GOAL!".
  std::vector<std::string> hudLines() const;
  // The charge meter (0..1) while charging in shot mode, else < 0 (hidden).
  f64 hudPower() const { return charging_ ? power_ : -1.0; }

  // --- Game events (the sound hooks) ---
  // Every update() that shoots / kicks / scores / ends the round pushes one
  // event; the app drains them once per frame and plays the sounds it has.
  // Events survive until drained so a slow frame never loses one.
  // How a character is moving, derived from their REAL velocity each frame
  // (phase 5). Input never enters this: a player pinned against a wall at full
  // input is Idle, an AI sprinting with no input at all is Sprint. Animation
  // picks its clip and its speed from here, and the blend factor ramps 0..1
  // over kGaitBlendTime after every change so a stop is a transition, not a
  // cut.
  // Phase 47 locomotion completion: Start (launch acceleration), Turn
  // (pivot at low speed), Backward (travel against facing) join the
  // phase-5 bands. Clip chains fall back to walk/run when no dedicated
  // clip is authored (see gaitClipFor).
  enum class Gait { Idle, Walk, Run, Sprint, Stopping, Start, Turn, Backward };

  // Phase 46: animation quality profile. Low disables the foot lock, foot
  // IK and inertialization (the phase-44 baseline behaviour) for weak
  // hardware; Medium adds lock + foot IK; High also inertializes gait
  // transitions. Default Medium preserves the measured phase-45 XZ
  // behaviour while adding height adaptation on slopes/stairs.
  enum class AnimQuality { Low, Medium, High };
  void setAnimQuality(AnimQuality quality) { animQuality_ = quality; }
  AnimQuality animQuality() const { return animQuality_; }
  void setMotionWarpEnabled(bool enabled) { motionWarpEnabled_ = enabled; }
  bool motionWarpEnabled() const { return motionWarpEnabled_; }
  // Phase 46 motion warp: steer the character's posed root to a world-space
  // XZ target over `windowSeconds` (smoothstep ramp on the *remaining*
  // delta, re-evaluated per frame so body motion during the window is
  // absorbed), hold, then fade out over `holdFadeSeconds`. Pose-space only:
  // the physics body is never moved. Returns false when warp is disabled,
  // the character is unknown, or the window is not positive.
  bool warpCharacter(u32 id, const Vec3& worldTarget, f64 windowSeconds, f64 holdFadeSeconds);
  // Phase 47: warp toward a moving target (constant-velocity prediction)
  // and optionally toward a desired facing yaw. hasYaw=false ignores the
  // yaw argument. Returns false when motion warp is disabled or invalid.
  bool warpCharacterEx(u32 id, const Vec3& worldTarget, const Vec3& targetVelocity,
                       f64 desiredYaw, bool hasYaw, f64 windowSeconds, f64 holdFadeSeconds);

  // Phase 46 motion matching (gradual infrastructure): search the cached
  // per-character pose database for the frame whose features and future
  // trajectory best match the current pose + desired facing-frame
  // velocity. Suggestion only — call applyMotionMatch to blend-seek the
  // animator to it. Search budgets bound the cost on weak hardware.
  struct MotionMatchSuggestion {
    bool found = false;
    std::string clip;
    f64 time = 0.0;
    f64 cost = 0.0;
    usize evaluated = 0;
  };
  MotionMatchSuggestion motionMatchSuggest(u32 id, const Vec3& desiredVelocityLocal,
                                           f64 poseDeltaSeconds = 1.0 / 60.0,
                                           usize maxEvaluations = 0, f64 budgetMs = 0.0);
  bool applyMotionMatch(u32 id, const MotionMatchSuggestion& suggestion, f64 blendSeconds = 0.12);

  // Downward ground probe for animation (foot IK): nearest static surface
  // under `from` within maxDistance. Characters are always ignored (a foot
  // must not ground on another player); boxes and the ground plane hit.
  struct GroundHit {
    bool hit = false;
    Vec3 point{};
    Vec3 normal{};
    f64 distance = 0.0;
  };
  GroundHit groundBelow(const Vec3& from, f64 maxDistance) const;
  // Phase 47: author a tilted footing plane (physics raycast ground;
  // characters still step on the y-axis model — slopes shape foot IK and
  // pelvis adjustment, not body locomotion). Returns a nonzero plane id.
  u32 addGroundSlope(const Vec3& normal, f64 offset);

  // Phase 46 animation debug state: everything the editor overlay (and
  // tests) need to visualise foot IK targets, lock plants, warp and
  // stride without reaching into CharacterAnimation internals.
  struct AnimDebugState {
    bool valid = false;
    Gait gait = Gait::Idle;
    std::string clip;
    Vec3 bodyPosition{};
    f64 facingYaw = 0.0;
    Vec3 footAnchorWorld[2]{};  // authored (pre-IK) sole anchors, last update
    bool footAnchorValid[2] = {false, false};
    Vec3 ikTargetWorld[2]{};
    bool ikEngaged[2] = {false, false};
    f64 ikWeight[2] = {0.0, 0.0};
    Vec3 lockPlantWorld[2]{};
    bool lockPlantValid[2] = {false, false};
    f64 lockGain[2] = {0.0, 0.0};
    Vec3 warpTargetWorld{};
    bool warpActive = false;
    Vec3 warpOffsetWorld{};
    f64 warpYawOffset = 0.0;  // phase 47 yaw warp component (rad)
    f64 strideScale = 1.0;
    f64 strideLength[2] = {0.0, 0.0};  // phase 47 measured plant-to-plant (m)
    f64 rootSpeed = 0.0;       // stage 48: extracted clip root speed (m/s)
    f64 playbackSpeed = 0.0;   // stage 48: animator rate currently applied
    f64 rootDropY = 0.0;
    // Phase 47 additions: surface normals at the anchors, knee positions,
    // achieved flexion, penetration, pole directions, pelvis tilt/step.
    Vec3 groundNormalWorld[2]{{0.0, 1.0, 0.0}, {0.0, 1.0, 0.0}};
    Vec3 kneeWorld[2]{};
    Vec3 poleDirWorld[2]{};
    f64 flexionDeg[2] = {0.0, 0.0};
    f64 penetration[2] = {0.0, 0.0};
    // Phase 48 arm IK mirror: caller targets/weights, engagement, and the
    // achieved hand tips with elbow flexion.
    Vec3 armTargetWorld[2]{};
    bool armTargetSet[2] = {false, false};
    f64 armWeight[2] = {0.0, 0.0};
    bool armEngaged[2] = {false, false};
    Vec3 armAnchorWorld[2]{};
    bool armAnchorValid[2] = {false, false};
    f64 armFlexionDeg[2] = {0.0, 0.0};
    bool supportValid[2] = {false, false};
    f64 pelvisTiltRoll = 0.0;
    f64 pelvisTiltPitch = 0.0;
    f64 stepHeight = 0.0;
    f64 stepAge = 1e9;
    std::vector<Vec3> rootTrail;  // recent body positions, oldest first
  };
  bool animDebugState(u32 id, AnimDebugState& out) const;
  void setAnimDebugDraw(bool enabled) { animDebugDraw_ = enabled; }
  bool animDebugDraw() const { return animDebugDraw_; }
  static const char* gaitStateName(Gait gait);
  Gait gaitState(u32 id) const;
  f64 gaitBlend(u32 id) const;  // 0 right after a change, 1 once settled

  // --- Gait clips: characters animated by how they really move (phase 5) ---
  //
  // A match character is a physics body, not a scene entity, so its locomotion
  // is authored on the role entity the frame already reads for custom rigs:
  // "Player" for the human, "Keeper" for a keeper when the world names one,
  // and "Squad" for everyone else. Give that entity a skinned model file and
  // Animation components whose TRIGGER is a gait state name — idle, walk, run,
  // sprint, stopping — and each character plays the clip for the gait it is
  // ACTUALLY in, at a playback rate that follows the speed it ACTUALLY
  // reached, blended over the same kGaitBlendTime the gait ramp uses. A state
  // with no clip of its own borrows the next one down (sprint → run → walk →
  // idle, stopping → walk → idle), because a missing file must not freeze a
  // running player mid-stride in a T-pose. No role entity, no components, no
  // skeleton: nothing is animated, exactly as before this existed.
  const EntityData* characterRoleEntity(u32 id) const;
  bool characterAnimated(u32 id) const;
  const std::string& characterClip(u32 id) const;  // "" while nothing is bound
  f64 characterClipSpeed(u32 id) const;            // 1.0 = the authored rate
  // Queues a one-shot action clip ("shoot", "pass", "tackle", "save",
  // "victory", "defeat") for a character: it plays once over the gait on
  // the next update and hands back to locomotion when it ends. A role that
  // has no anim line for the trigger simply ignores it.
  void queueCharacterAction(u32 id, const std::string& trigger);
  // The skinned pose for a frame, in the character's own bone order. False
  // whenever there is nothing to deform — the caller keeps its old figure.
  bool posedCharacterMesh(u32 id, MeshData& out);

  // Phase 48 arm IK: caller-driven world-space hand targets (a goalkeeper
  // reaching for a cross, a hand steadying on a ledge). side 0 is the
  // character's left arm (+X in bind), 1 the right. `weight` is the desired
  // engagement 0..1; the engine ramps the actual engagement smoothly
  // (~90 ms attack, ~160 ms release) and clamps the target to the arm's
  // reach, so an unreachable point yields the closest legal pose instead
  // of a stretched limb. Targets persist across gait rebinds until
  // cleared; a character without a hand chain simply never engages.
  // Engagement is quality-gated like foot IK (off at AnimQuality::Low).
  void setArmIkTarget(u32 characterId, usize side, Vec3 worldPos, f64 weight);
  void clearArmIkTarget(u32 characterId, usize side);

  enum class GameEvent { Shot, Kick, Pass, Save, Holed, Goal, RoundOver, Whistle, Tackle, Trick };
  std::vector<GameEvent> drainEvents();
  // Optional bounded diagnostic stream of actual AI passes, not proposals.
  // Disabled by default and excluded from simulation/network state. The event
  // says who kicked and who was intended, not that the pass succeeded.
  struct AiPassTrace {
    u32 passer = 0U, receiver = 0U, team = 0U;
    Vec3 ball{0.0, 0.0, 0.0};
    Vec3 target{0.0, 0.0, 0.0};
    bool neural = false;
  };
  void setAiPassTraceEnabled(bool enabled) {
    aiPassTraceEnabled_ = enabled;
    aiPassTraces_.clear();
    aiPassTraceDropped_ = 0U;
  }
  std::vector<AiPassTrace> drainAiPassTraces();
  u32 aiPassTraceDropped() const { return aiPassTraceDropped_; }

  // Optional ordered diagnostic stream of explicit player/ball interactions.
  // These are recorded velocity writes or the human body overlap resolution,
  // not estimates of possession. World geometry/crate contacts are not player
  // touches and are not included. Disabled by default and not serialized.
  enum class BallTouchKind { AiPass, AiPassPush, AiShot, AiCarry, AiClearance, AiTackle, AiSave,
                             HumanPass, HumanShot, HumanWalkKick, HumanDribble, HumanBody, HumanTrick,
                             NetworkKick, NetworkDribble };
  struct BallTouchTrace {
    BallTouchKind kind = BallTouchKind::AiCarry;
    u32 actor = 0U, team = 0U, intendedReceiver = 0U;
    Vec3 ball{0.0, 0.0, 0.0};
  };
  void setBallTouchTraceEnabled(bool enabled) {
    ballTouchTraceEnabled_ = enabled;
    ballTouchTraces_.clear();
    ballTouchTraceDropped_ = 0U;
  }
  std::vector<BallTouchTrace> drainBallTouchTraces();
  u32 ballTouchTraceDropped() const { return ballTouchTraceDropped_; }
  // The trigger name a built-in event fires ("goal", "kick", ...), so a
  // component attached in the editor can respond to it with no code.
  static const char* eventTriggerName(GameEvent event);

  // --- Publishing: handing the game to somebody else ---
  //
  // A published game opens straight into play. There is no builder, no
  // catalog and no menus: the person you gave it to is a PLAYER, not an
  // editor, and every editor affordance on screen is a way to break the
  // thing you made.
  void setPlayOnly(bool playOnly) { playOnly_ = playOnly; }
  bool playOnly() const { return playOnly_; }
  // Opens a world and drops straight into PLAY. Used by a published
  // game's start-up, and by the editor's own preview.
  bool startPublished(const std::string& path, std::string& error);
  // Writes the game into `folder`: the world file plus a one-line script
  // that starts it. Returns the folder written, or empty with `error` set.
  std::string publish(const std::string& folder, std::string& error);

  // --- Input: one action, many ways to do it ---
  const InputMap& input() const { return world_.input; }
  bool setControl(const Control& control);
  bool removeControl(const std::string& name);
  void setShowStick(bool show) { world_.input.showStick = show; }
  // Raw control in, action name out. The app calls this for every key,
  // pad button and touch, so a rule never has to know what hardware the
  // player owns.
  std::string actionFromControl(Source source, const std::string& code) const;
  // Fires an action by name: plays its clip and its sound, and raises it
  // as an event the rules can listen for.
  bool fireControl(const std::string& name);
  // Plays a clip straight from a scanned model file, with no component
  // needed. This is what a button bound to an FBX clip uses. `target` can
  // name a particular character; empty selects every matching model or the
  // first compatible character.
  void playClip(const std::string& file, const std::string& clip, const std::string& target = std::string());

  // --- Textures on objects ---
  // Puts an image on an object. The path comes from the file list, so a
  // person picks a texture rather than typing one.
  bool setEntityTexture(const std::string& entityName, const std::string& imagePath);
  bool clearEntityTexture(const std::string& entityName);

  // --- Particles ---
  // Recipes the user wrote, and the particles currently in flight.
  const EmitterBook& emitters() const { return world_.emitters; }
  bool setEmitter(const Emitter& emitter);
  bool removeEmitter(const std::string& name);
  // Fires a burst by name. Returns false when there is no such recipe.
  bool playEffect(const std::string& name, const Vec3& at);
  const ParticleSystem& particles() const { return particles_; }
  // The render clock (seconds, ever advancing while the app runs):
  // wind sway, animated water and film grain all read it via the builder.
  f64 fxTime() const { return fxTime_; }
  // Camera shake envelope 0..1 for the controller: the Gamebreaker's
  // full shake, or the decaying kick a goal lands with.
  f64 cameraShakeAmount() const { return gamebreakerActive_ ? 1.0 : shakeAmt_; }

  // --- The game's own interface ---
  // A HUD the user laid out, rather than the fixed corner text the engine
  // writes for its own football match.
  const HudLayout& hud() const { return world_.hud; }
  HudLayout& hud() { return world_.hud; }
  bool setPanel(const Panel& panel);
  bool removePanel(const std::string& name);
  // A tap on the picture: if it landed on a button, raise that button's
  // event and report it. Empty when no button was hit, so the caller can
  // fall through to selecting an object.
  std::string pressHudAt(i32 imageWidth, i32 imageHeight, f64 pixelX, f64 pixelY);

  // --- Blueprints and stages ---
  // A blueprint is a saved object with everything already set up; a stage
  // is a whole scene. Together they are what turns "a room" into "a game".
  const Library& library() const { return library_; }
  // Saves an object as a blueprint (or updates one of the same name).
  bool keepBlueprint(const std::string& entityName, const std::string& blueprintName);
  bool forgetBlueprint(const std::string& blueprintName);
  // Stamps a blueprint into the current scene, returning the new name.
  std::string stampBlueprint(const std::string& blueprintName, const Vec3& at);
  std::vector<std::string> blueprintNames() const;

  // Stages. The one being edited is always `currentStage()`; switching
  // stashes the scene you were on and brings the other one back.
  const std::string& currentStage() const { return currentStage_; }
  std::vector<std::string> stageNames() const;
  bool addStage(const std::string& name);
  bool goToStage(const std::string& name);
  bool removeStage(const std::string& name);

  // --- The live viewport: working on the scene itself ---
  // The app owns the camera, so it hands the engine the view each frame.
  // Everything the editor does with a tap is decided here, where it can
  // be tested without a renderer.
  void setViewport(const pick::Viewport& viewport) { viewport_ = viewport; }
  const pick::Viewport& viewport() const { return viewport_; }
  // What is under a screen pixel; empty when nothing is.
  std::string pickEntityAt(f64 pixelX, f64 pixelY) const;
  // Drags the selected object across the ground from one pixel to
  // another, snapping to `grid` (0 = free). False when the drag went
  // somewhere meaningless, such as up into the sky.
  bool dragEntity(const std::string& name, f64 fromX, f64 fromY, f64 toX, f64 toY, f64 grid);
  // The object the editor is working on.
  void selectEntity(const std::string& name) { selected_ = name; }
  const std::string& selectedName() const { return selected_; }

  // --- Visual logic: the rules that make it a game ---
  // Everything the Workbench needs to show and edit a rule set, and what
  // the play loop needs to run it.
  const LogicBook& logic() const { return world_.logic; }
  LogicBook& logic() { return world_.logic; }
  // Adds a rule and returns its index; the editor addresses rules by
  // position because that is also the order they run in.
  usize addRule(const Rule& rule);
  bool replaceRule(usize index, const Rule& rule);
  bool removeRule(usize index);
  bool enableRule(usize index, bool enabled);
  // Moves a rule up or down the list, which is how the user controls
  // which rule wins when two disagree.
  bool moveRule(usize index, bool up);
  void setVariable(const std::string& name, f64 value);
  void setVariableText(const std::string& name, const std::string& text);
  bool removeVariable(const std::string& name);
  // Runs one frame of rules and carries out what they decided. Called by
  // update() while playing; exposed so a test can drive it directly.
  // The keys this frame, for rules that listen for one. The app calls
  // this before update(); without it a "when key pressed" rule can never
  // fire, which is exactly the bug the first build had.
  void setLogicKeys(const std::vector<std::string>& pressed, const std::vector<std::string>& held);
  void runLogic(f64 seconds);
  bool logicFinished() const { return logicRuntime_.finished(); }
  bool logicWon() const { return logicRuntime_.won(); }
  // The message the rules last asked to show, for the HUD.
  const std::string& logicMessage() const { return logicMessage_; }

  // --- Components, tags and triggers (stage 31) ---
  //
  // Everything the editor UI needs to inspect and change a world without
  // knowing anything about the engine's internals.

  // Entity names in scene order, for the hierarchy panel.
  std::vector<std::string> entityNames() const;
  // Every entity carrying a tag: how one thing refers to a GROUP of others
  // ("goal", "cover", "enemy") rather than to a hard-coded name.
  std::vector<std::string> entitiesWithTag(const std::string& tag) const;
  // Every tag used anywhere in the world, sorted and de-duplicated.
  std::vector<std::string> allTags() const;

  // Read an entity by name (nullptr when there is no such thing).
  const EntityData* entity(const std::string& name) const;

  // --- Editing, all by entity name so the UI can stay stringly-typed ---
  // Every setter that takes a number refuses NaN and the infinities (false,
  // nothing changed): a position that is not a number poisons the physics
  // and is written to the file as "nan", which the loader then drops.
  bool setEntityTransform(const std::string& name, const Vec3& position, const Vec3& scale);
  // PBR material factors, both finite and in [0, 1].
  bool setEntityMaterial(const std::string& name, f64 roughness, f64 metallic);
  bool setEntityColor(const std::string& name, const Vec3& color);
  bool addEntityTag(const std::string& name, const std::string& tag);
  bool removeEntityTag(const std::string& name, const std::string& tag);
  // Attaches or replaces the physics component, then rebuilds the world so
  // the change takes effect immediately — the point of an editor is that
  // you see the result, not that you restart.
  bool setEntityBody(const std::string& name, const BodyComponent& body);
  bool clearEntityBody(const std::string& name);
  bool addEntityAnimation(const std::string& name, const AnimationComponent& clip);
  bool addEntitySound(const std::string& name, const SoundComponent& sound);
  // Dialogue (phase 3): attaches one line to an entity. The same trigger names
  // animations and sounds use, so a key or a game event plays all three.
  // Empty text changes nothing (a line with no words is not a line).
  bool addEntityDialogue(const std::string& name, const DialogueComponent& line);
  // Every line on the entity, newest last; a name that does not exist gives
  // an empty list rather than a guess.
  std::vector<DialogueComponent> entityDialogue(const std::string& name) const;
  bool clearEntityDialogue(const std::string& name);
  // Camera target (phase 3): makes this entity the thing the camera watches.
  // How this entity walks (phase 3). Present on the entity the player drives,
  // the motor is what the runtime reads: top speed instead of the world's
  // player speed, a ramp instead of a step, its own jump. Absent, everything
  // behaves exactly as before.
  bool setEntityMotor(const std::string& name, const CharacterMotorComponent& motor);
  bool clearEntityMotor(const std::string& name);
  // The motor of an entity, or nullptr when it has none (or does not exist).
  const CharacterMotorComponent* characterMotor(const std::string& name) const;
  bool setEntityCameraTarget(const std::string& name, const CameraTargetComponent& target);
  bool clearEntityCameraTarget(const std::string& name);
  // --- A character's own bones (stage 35) ---
  // Adds or REPLACES a bone by name, so dragging one in the editor is a
  // repeat call rather than a delete and an add.
  bool setEntityBone(const std::string& name, const RigBone& bone);
  bool removeEntityBone(const std::string& name, const std::string& bone);
  bool clearEntityRig(const std::string& name);
  // Fills an entity with the engine's default figure, as a starting point
  // to edit rather than a thing to accept. Height in metres.
  bool fitDefaultRig(const std::string& name, f64 height);

  bool clearEntityAnimations(const std::string& name);
  bool clearEntitySounds(const std::string& name);
  // Creates an entity from a mesh file, sized to fit `size`. This is the
  // "import a model" the editor offers. Returns the name it was given,
  // or an empty string with `error` set.
  std::string importModel(const std::string& file, f64 size, std::string& error);
  // Applies a reviewed character proposal atomically: validates the skinned
  // model and every retargeted clip, fits its height to 1.65 m, then replaces
  // the target's model/animation set. One guarded undo is available.
  bool autoConfigureCharacterModel(const std::string& target, const std::string& modelFile,
                                   const std::vector<AnimationComponent>& animations, std::string& error);
  bool undoAutoModelSetup();
  bool deleteEntity(const std::string& name);

  // --- Unity-style object control: the Hierarchy's Create/Duplicate/Rename
  // and the Inspector's rotation field. The rotate tool turns the MODEL the
  // player sees; physics stays axis-aligned, so a turned wall still blocks
  // as the box it was (a documented limit, not a silent one).
  bool rotateEntity(const std::string& name, f64 dyaw, f64 dpitch);
  bool scaleEntity(const std::string& name, f64 factor);
  bool setEntityRotation(const std::string& name, const Quat& rotation);
  Vec3 entityEulerDegrees(const std::string& name) const;
  bool setEntityEulerDegrees(const std::string& name, const Vec3& degrees);
  // Copies an entity in place (Unity's Duplicate) and selects the copy.
  // Writes the new name into `outNewName`; false when nothing was copied.
  bool duplicateEntity(const std::string& name, std::string& outNewName);
  // Renames an entity. The engine binds behaviour to the names "Player",
  // "Ball" and "Ground", so those can neither be renamed nor taken.
  bool renameEntity(const std::string& oldName, const std::string& newName);
  // Creates a game object at `at` (x/z; the height sits it on the ground):
  // "cube", "sphere", "plane" (plain props) or "block", "wall", "goal",
  // "crate", "hole", "player", "ball". Returns the name, or "" when the
  // kind is unknown or no world is open.
  std::string createObject(const std::string& kind, const Vec3& at);

  // --- Play controls: the toolbar's Play/Pause/Step ---
  // Pause freezes the SIMULATION (playing screens only); the menus and the
  // editor keep working, exactly like Unity's pause.
  void setPaused(bool paused) { paused_ = paused; }
  bool paused() const { return paused_; }
  void stepOnce(f64 seconds);  // advance one frame while paused
  bool enterPlayMode();        // Unity's Play button: straight into PLAY

  // --- Triggers: what connects a component to a button ---
  // Fires every animation and sound whose trigger matches `trigger`, on
  // every entity that has one. The app calls this when a key is pressed
  // and when the game raises a built-in event ("kick", "goal", "walk").
  // Returns how many components fired.
  u32 fireTrigger(const std::string& trigger);
  // The sounds queued by fireTrigger, drained by the app once a frame.
  std::vector<std::string> drainTriggeredSounds();
  // Animation clips currently playing. Object-local playback keeps the
  // legacy "<entity>:<clip>" spelling; a control that explicitly names a
  // source FBX reports "<source-file>:<clip>" for diagnostics.
  std::vector<std::string> playingAnimations() const;
  // Human-readable diagnostic for the most recent missing/incompatible clip.
  // A pending diagnostic never fabricates a pose; a successful play clears it.
  const std::string& lastAnimationError() const { return animationError_; }

  // --- Real animation: the model's OWN skeleton, not a timer ---
  // Which clips the entity's model file holds ("Bend", ...). Empty when
  // the entity has no skeleton — the Inspector's clip list reads this.
  std::vector<std::string> animationClips(const std::string& entityName);
  bool hasSkeleton(const std::string& entityName);
  // Poses the entity's mesh at its playing clip's current moment. When a
  // different clip starts, the previous and new local poses are cross-faded
  // for kAnimationBlendSeconds. False when there is nothing to pose (no
  // skeleton, no clip playing, or the clip is not in the file) — then draw
  // the bind mesh instead.
  bool posedMesh(const std::string& entityName, MeshData& out);
  // A stick figure of the entity's live skeleton pose: one stretched box
  // per bone plus a cube on every joint. For an animation-only file (a
  // bare rig with no mesh) this IS the model — the app draws it wherever
  // the bind mesh is missing. Shows the rest pose when no clip plays.
  // False when the entity has no skeleton.
  bool posedStickMesh(const std::string& entityName, MeshData& out);
  // The model's material table, parsed once and kept (like skinnedFor):
  // one sub-mesh per material group plus the MTL/FBX colors. Null when
  // the file holds no materials — then the mesh draws in one color.
  const assets::MeshAsset* assetFor(const std::string& meshFile);
  // Live named body anchors. Coordinates are in world space after the
  // entity transform; `center.x` and `center.z` are stable targets for
  // effects, hit markers, ball contact and camera framing.
  std::vector<BoneMarker> characterBoneMarkers(const std::string& entityName);
  std::optional<Vec3> characterBoneCenter(const std::string& entityName, const std::string& boneName);
  // One tint per sub-mesh of the entity's model: the entity's own color
  // times the material's color, so painting a model still tints it even
  // though the file brings the real colors. Empty when there is nothing
  // to tint (unknown entity, no file, no materials) — then draw the mesh
  // in the entity color, as before.
  std::vector<Vec3> modelTints(const std::string& entityName);
  // Stops every clip playing on an entity. True when something stopped.
  bool stopEntityClips(const std::string& entityName);

  // --- Arena mode (stage 30) ---
  // The third-person shooter the battleground profile asks for. Off
  // everywhere else, so every football world behaves exactly as before.
  bool arenaMode() const { return world_.profile.arena; }
  bool eliminationMode() const { return arenaMode() && world_.profile.elimination; }
  bool lootMode() const { return eliminationMode() && world_.profile.loot; }
  bool armorMode() const { return lootMode() && world_.profile.armor; }
  bool lootDropsMode() const { return lootMode() && world_.profile.lootDrops; }
  const std::map<u32, ArenaLootDrop>& lootDrops() const { return arenaLootDrops_; }
  u32 armor(u32 id) const;
  LootInventory lootInventory(u32 id) const;
  u32 lootRemaining(EntityHandle handle) const;
  bool lootPickup(EntityHandle handle) const;
  bool useMedkit();
  u32 arenaAlive(u32 team) const;
  u32 arenaWinner() const;
  bool safeZoneActive() const;
  f64 safeZoneElapsed() const { return safeZoneElapsed_; }
  f64 safeZoneRadius() const;
  bool outsideSafeZone(u32 id) const;

  // Hit points left for a fighter (the human is kPrimaryCharacter).
  u32 health(u32 id) const;
  bool downed(u32 id) const { return arenaMode() && health(id) == 0U; }
  // Rounds left in the magazine, and whether a reload is running.
  u32 ammo(u32 id) const;
  bool reloading(u32 id) const;
  // Kills scored by each side.
  u32 arenaScore(u32 team) const;

  // Fires along the aim. Returns true when a round actually left the
  // barrel — false while reloading, empty, downed or between shots.
  bool fire();
  // Starts a reload. False when the magazine is already full or one is
  // already running.
  bool reload();
  // Held trigger, like the dribble button: the app sets it every frame.
  void setFireHeld(bool held) { fireHeld_ = held; }
  bool fireHeld() const { return fireHeld_; }
  // A transient presentation cue, distinct from the persistent last-shot query.
  enum class HitFeedback { None, Hit, ArmorHit, Elimination };
  HitFeedback hitFeedback() const { return hitFeedbackTime_ > 0.0 ? hitFeedback_ : HitFeedback::None; }
  std::string hitFeedbackText() const;
  bool shotTracerVisible() const { return shotTracerTime_ > 0.0 && playing(); }
  // Where the last shot landed and whether it hit somebody — the app draws
  // a tracer along it.
  Vec3 lastShotFrom() const { return lastShotFrom_; }
  Vec3 lastShotTo() const { return lastShotTo_; }
  bool lastShotHit() const { return lastShotHit_; }
  // HUD line like "HP 76  AMMO 12/30" (or "RELOADING"), empty outside arena.
  std::string arenaHudText() const;

  // --- The laws of the game (stage 29) ---
  // Why play is currently stopped, if it is.
  enum class Stoppage { None, ThrowIn, GoalKick, Offside, Foul };

  bool rulesEnabled() const { return world_.profile.rules; }
  // The live profile of the open world, so an editor panel can retune it (the
  // surface material, for one). The caller is expected to call
  // rebuildPhysicsForProfile() when it changes something the physics reads.
  GameProfile& profileRef() { return world_.profile; }
  // Re-apply the profile to the physics world (material, wind, wetness). Safe
  // to call whenever: it only rebuilds the physics bodies, not the scene.
  void rebuildPhysicsForProfile();
  // Read-only view of the material the physics is playing on, so a panel (and
  // a test) can check that what the profile says is what the pitch does.
  const SurfaceMaterial& physicsSurfaceMaterial() const { return physics_.surfaceMaterial(); }
  // Continuous collision for fast spheres (phase 4), on by default — see
  // kCcdTriggerFraction in Physics.h for why a shot needs a sweep. Exposed so a
  // world (or a test) can compare the two, and so a cheap discrete simulation
  // stays available.
  void setPhysicsCcdEnabled(bool enabled) { physics_.setCcdEnabled(enabled); }
  bool physicsCcdEnabled() const { return physics_.ccdEnabled(); }
  // Is there a goal at this end of the pitch? The scene says so, and the AI
  // has to know: a side that shoots "at the net" on a pitch that has no net is
  // shooting at the boards, and a ball pinned against the boards by a repeated
  // push never moves again. Computed when the physics is rebuilt, so this is a
  // lookup in the AI loop, not a scene scan.
  bool goalAtEnd(bool plusEnd) const { return plusEnd ? goalAtPlusEnd_ : goalAtMinusEnd_; }
  Stoppage stoppage() const { return stoppage_; }
  bool playStopped() const { return stoppage_ != Stoppage::None; }
  // Seconds left before the restart is taken (0 when play is live).
  f64 restartCountdown() const { return restartTimer_ > 0.0 ? restartTimer_ : 0.0; }
  // Which side restarts the game (0 when play is live).
  u32 restartTeam() const { return restartTeam_; }
  // Where the restart is taken from.
  Vec3 restartSpot() const { return restartSpot_; }
  // Name for the HUD/tests: "THROW IN" / "OFFSIDE" / "FOUL" / "".
  static const char* stoppageName(Stoppage stoppage);
  // HUD line like "OFFSIDE  ANHA BALL", empty when play is live.
  std::string rulesHudText() const;
  // Would a pass to `id` be offside right now? Only meaningful with the
  // rules on; a team-mate level with the last defender is ONSIDE.
  bool offsideFor(u32 id) const;

  // How much running the player has left, 1 = fresh .. 0 = spent. Always 1
  // when the profile has no stamina, so nothing changes for other games.
  f64 stamina() const { return stamina_; }
  // The pace the player actually runs at right now, after tiredness.
  f64 currentPlayerSpeed() const;

  // --- Camera director (stage 28) ---
  // The camera style this world's profile asks for.
  CameraStyle cameraStyle() const { return world_.profile.camera; }
  // Where the camera should be looking. Chase and orbit watch the ball; a
  // broadcast camera frames the play between ball and player, biased
  // toward the ball.
  Vec3 cameraTarget() const;
  // How far back the camera should sit. Fixed for orbit/chase; a broadcast
  // camera pulls back as the play spreads out, so nothing leaves the frame.
  f64 cameraDistance(f64 restingDistance) const;
  // The yaw the camera should ease toward, and whether it should bother.
  // A chase camera follows the aim; a broadcast camera stays on its side
  // of the pitch like a real touchline camera rather than spinning about.
  bool cameraFollowsAim() const;
  // The home yaw of the play camera: looking from behind the player's own
  // goal (+Z end) toward the goal they attack (−Z), so the goal the game is
  // about is always in the frame. Set while playing in any style except
  // chase (which has the aim); nullopt when the camera is free.
  std::optional<f64> cameraHomeYaw() const;
  // Camera collision: the closest eye to `target` along the ray toward
  // `wanted` that is not behind world geometry (walls, boards, posts — the
  // things a camera must never sit behind). Characters and the ball never
  // block the camera.
  Vec3 clampCameraEye(const Vec3& target, const Vec3& wanted) const;

  // --- Camera hint (shot mode) ---
  // Where a chase camera should stand: behind the ball, opposite the aim,
  // `distance` back and `height` up, looking at the ball. Only meaningful in
  // shot mode while playing; the app blends the orbit camera toward it.
  bool chaseCameraActive() const { return shotMode() && playing() && !roundOver(); }

 private:
  // The screens, one row per stretch of the builder's flow.
  // clang-format off
  enum class Screen {
    Main, Builder, Catalog, AskPlayer, AskBall, AskBlock, AskWallLen, AskWallAxis, AskGoal, Place,
    Manage, Move, ConfirmDelete, AskColor, AskEnvironment, Play, Goal, AskModelFile, AskModelSize,
    Inspector, AskProfile, RoundEnd, Lobby,
    // The published game's cinematic menu: the scene plays behind a slow
    // orbit while the browser shows the options.
    Title, ModeSelect, Controls, Paused,
  };
  // clang-format on
  static const char* screenName(Screen screen);  // the stats line's "PLAY" / "PLACE" / ...
  std::string lobbyTitle() const;                // the alley lobby's caption
  bool lobbyMineReady() const;                   // my own seat, standing?

  // Closest player in control range, used to recognize a human carrier.
  // Ties use the stable character id.
  u32 aiBallOwner() const;
  Vec3 aiPassTarget(u32 mateId) const;
  Vec3 ballRest() const;
  Vec3 playerRest() const;
  f64 kickSpeed() const;  // profile.kickBase + playerSpeed * profile.kickSpeedScale
  void shoot(f64 power);  // shot mode: launch the resting ball along the aim
  bool captureHole(const Vec3& position, f64 speed);  // hole scoring: ball in the current cup?
  std::vector<std::string> sortedHoleNames() const;   // Hole_1, Hole_2, ... (by number)
  void startRound();                                  // cup 0, empty scorecard
  void rebuildPhysics();

  bool goalAtPlusEnd_ = false;
  bool goalAtMinusEnd_ = false;
  void resetBallToCenter();
  void enterPlay();
  // Applies the title menu's chosen mode (menuMode_) to the profile for this
  // match: restores the loaded profile first, then the mode's team size and
  // clock. Tournament matches always play the loaded profile untouched.
  void applyMenuModeRules();
  void placePenaltySpot();           // پنالتی mode: ball on the spot, shooter behind it
  void spawnSquads();                // formation for the current profile's «team N»
  void kickOff();                    // ball to the center spot, squads back to formation
  Vec3 takeCurlSpin();               // the curl stick as spin, and reset the stick
  void updateTrick(f64 seconds);     // advance and finish the running trick
  void updatePanna(f64 seconds);     // the ball slips through a stance
  void announce(const std::string& text);  // HUD line for kHudAnnounceSeconds
  void updateAi(f64 seconds);        // drive every computer player one step
  void driveNetSeats(f64 seconds);   // the ledger's humans, one shared tick
  void updateArena(f64 seconds);     // weapons, reloads, respawns
  void updateSafeZone(f64 seconds);
  void updateLoot();
  void dropEliminatedInventory(u32 id);
  void ageArenaEffects(f64 seconds);
  LootLimits lootLimits() const;
  void updateTriggers(f64 seconds);  // advance and retire playing clips
  // The skeleton + clips of a model file, parsed once and kept: parsing
  // an FBX per frame would stall the phone. Null when the file holds none.
  const assets::SkinnedAsset* skinnedFor(const std::string& meshFile);
  // Case-insensitive ".kanim" test for clip source files (stage 43): a
  // .kanim binding is bound by bone name to the target skeleton instead of
  // being looked up inside a SkinnedAsset's clip list.
  static bool isKanimPath(const std::string& file);
  // Loads (through the manager cache) and binds one .kanim to `skeleton`,
  // caching the bound AnimationClip under `cacheKey` so the Animator's
  // pointer stays stable. Null + `error` when the file cannot load or no
  // track matches the skeleton.
  const AnimationClip* boundKanimFor(const std::string& file, const Skeleton& skeleton,
                                     const std::string& cacheKey, std::string& error);
  const assets::SkinnedAsset* skinnedForEntity(const EntityData& target);
  void startClip(const std::string& entityName, const std::string& clipName, bool loop, f64 speed);
  void startClipFrom(const std::string& entityName, const std::string& sourceFile,
                     const std::string& clipName, bool loop, f64 speed, const std::string& action);
  void arenaReset();                         // full health and ammo for everyone
  bool arenaShoot(u32 id, const Vec3& aim);  // one fighter pulls the trigger
  Vec3 aiSeparation(u32 id) const;           // push away from crowding team-mates
  void updateStamina(f64 seconds, bool running);
  void updateRules(f64 seconds);
  void awardRestart(Stoppage reason, u32 team, const Vec3& spot);
  f64 trickDuration(Trick trick) const;
  u32 trickPoints(Trick trick) const;
  bool opponentInFront(f64 range) const;  // is there someone to nutmeg?
  void applyEnvironmentToScene();
  void beginPlace();      // ghost to the origin, enter Place
  void confirmPlace();    // create/update the pending object at the ghost
  void refreshManaged();  // snapshot of all objects (everything but Ground)
  void deleteManaged();
  void applyManagedColor(const Vec3& color);
  EntityHandle playerEntity() const { return world_.scene.find("Player"); }
  // The motor of the entity the player drives, or nullptr. The one place the
  // runtime asks that question, so "which motor is in charge" has one answer.
  const CharacterMotorComponent* playerMotor() const;
  EntityHandle ballEntity() const { return world_.scene.find("Ball"); }

  WorldData world_;
  SceneHistory sceneHistory_;
  bool hasWorld_ = false;
  Screen screen_ = Screen::Main;
  std::string worldPath_ = "my_world.kimia";
  std::string lastError_;
  bool quitRequested_ = false;

  AiMode aiMode_ = AiMode::Code;
  NeuralPolicy neuralPolicy_;
  bool neuralPolicyLoaded_ = false;
  u32 neuralTeam_ = 0U;
  bool neuralPredictivePass_ = false;
  bool aiPassTraceEnabled_ = false;
  std::vector<AiPassTrace> aiPassTraces_;
  u32 aiPassTraceDropped_ = 0U;
  bool ballTouchTraceEnabled_ = false;
  std::vector<BallTouchTrace> ballTouchTraces_;
  u32 ballTouchTraceDropped_ = 0U;
  void recordBallTouch(BallTouchKind kind, u32 actor, u32 intendedReceiver = 0U);
  PhysicsWorld physics_;
  u32 ballId_ = 0U;
  std::map<std::string, u32> crateIds_;  // crate entity name -> dynamic box id
  std::vector<u32> crateBodyIds_;        // dynamic box ids in scene order
  // Stage 54: the IkIgnore volumes groundBelow() filters out of footing,
  // baked by rebuildPhysics() alongside the colliders (centre, half
  // extents including the containment epsilon), in handle order. Foot IK
  // probes this list instead of walking every entity with a name search
  // (measured 1.85 ms per probe at 5000 entities before). Stage 55 tags
  // each volume with its entity handle (kept sorted) so localized sync
  // can update exactly one entry; the filter and the raycast still
  // refresh at the same points, so they never disagree about where a
  // volume sits.
  struct IkIgnoreVolume {
    EntityHandle handle = kNullEntity;
    Vec3 center;
    Vec3 half;
  };
  std::vector<IkIgnoreVolume> ikIgnoreBoxes_;
  // Stage 55: the bodies one entity owns in the physics world, so a
  // localized edit (move/rotate/spawn/delete) can remove and rebuild
  // just that entity's bodies instead of clearing the whole world
  // (measured 18.5 ms for a full rebuild at 5000 entities; a localized
  // sync is microseconds). Populated by rebuildPhysics() and by
  // syncEntityPhysics(); `name` is kept because crateIds_ keys on it
  // and because goal-ness must be judged on the OLD name too.
  struct EntityPhysicsBodies {
    std::string name;
    std::vector<u32> staticBoxes;  // addBox ids (a goal owns three)
    u32 dynamicBox = 0U;           // crate id, 0 = none
    u32 sphere = 0U;               // sphere-body id, 0 = none
  };
  std::map<EntityHandle, EntityPhysicsBodies> entityBodies_;
  // Builds one entity's physics bodies (the walk rebuildPhysics does per
  // entity) and records them. Returns false — no bodies recorded — for
  // the loot-pickup skip, exactly like the rebuild walk.
  EntityPhysicsBodies buildEntityPhysics(const EntityData& entity);
  // Removes one entity's recorded bodies and its IkIgnore entry.
  void removeEntityPhysics(EntityHandle handle);
  // Stage 55 incremental sync for ONE entity after a localized mutation:
  // drops its old bodies, builds the new ones, refreshes its IkIgnore
  // entry. Returns false when the change must go through a full
  // rebuildPhysics() instead — the ball entity (its rest placement is
  // rebuild business), goal-kind entities under either name (the goal
  // flags are derived at rebuild), or a name containing "Goal" (the
  // conservative net for legacy goal parts). A destroyed entity (get()
  // returns null) syncs as a plain removal — except a deleted Ball,
  // whose rest placement the rebuild derives from its presence.
  bool syncEntityPhysics(EntityHandle handle);
  Vec3 playerPos_{0.0, 0.5, 4.0};
  AgentWalker agentWalker_;  // the remote pilot's session state (inactive by default)
  Vec3 moveInput_{0.0, 0.0, 0.0};
  // What the motor has actually reached (m/s). Only a motor reads this: with
  // no motor the controller sets velocity directly, as it always has.
  Vec3 moveVelocity_{0.0, 0.0, 0.0};
  // Which way the driven character faces, in radians, when a motor turns it
  // over time instead of snapping.
  f64 playerFacing_ = 0.0;
  bool fine_ = false;
  bool jumpQueued_ = false;
  f64 goalTimer_ = 0.0;
  f64 matchClock_ = 0.0;
  bool matchOver_ = false;
  bool goldenGoalActive_ = false;  // sudden death: the next goal wins
  bool sidesSwapped_ = false;      // the half-time end-for-end switch
  bool halfSwitched_ = false;      // the switch has fired once this match

  // Shot mode state.
  f64 aimYaw_ = 0.0;
  f64 curl_ = 0.0;
  bool dribbling_ = false;
  bool dribbleHeld_ = false;
  Stoppage stoppage_ = Stoppage::None;
  f64 restartTimer_ = 0.0;
  u32 restartTeam_ = 0U;
  Vec3 restartSpot_{0.0, 0.0, 0.0};
  f64 stamina_ = 1.0;
  f64 figureClock_ = 0.0;  // drives the walk cycle (stage 33)
  // The alley lobby: the roster being shown, which physics body sits in
  // which seat, and the taps not yet carried to the transport.
  net::Roster lobbyRoster_;
  std::string lobbyClientId_;
  bool lobbyHost_ = false;
  std::map<u32, usize> seatOf_;
  std::vector<LobbyWish> lobbyWishes_;
  // The networked match: which seat is mine (view only), the ledger's last
  // word on every seat, and the seats a human drove into this tick. The
  // frame is consumed once, at the top of the PLAY update.
  i32 netSeat_ = -1;
  net::TickFrame netFrame_;
  bool netFrameFresh_ = false;
  bool netPlay_ = false;
  bool netSprint_ = false;                     // the tick's held sprint intent (shared, not local)
  std::map<u32, net::PlayerInput> netDriven_;  // character id -> input, this tick
  bool humanPassedBall_ = false;               // set by pass(), read once by the offside check

  // Trigger state (stage 31): the Animator owns the actual time, retarget
  // map and cross-fade. This small wrapper keeps the editor's diagnostic
  // spelling (`source.fbx:Clip` or `Entity:Clip`) and supports a pending
  // request when a button is configured before a compatible character exists.
  struct PlayingClip {
    std::string entity;        // target entity; empty for a pending request
    std::string displayAsset;  // source FBX shown by playingAnimations()
    std::string clip;
    bool valid = false;
    bool loop = false;
    f64 speed = 1.0;
    f64 pendingTime = 0.0;
    f64 duration = kTriggerClipSeconds;
    Animator animator;
  };
  std::vector<PlayingClip> playingClips_;
  std::string animationError_;
  // Rigs the author drew in the editor, keyed by "@entity-rig:<name>". Files
  // are NOT cached here: those go through assets_ (one cache for the whole
  // editor, including its failures).
  std::map<std::string, std::optional<assets::SkinnedAsset>> authorRigCache_;
  // .kanim clips bound to a concrete skeleton (stage 43), keyed by
  // "<entity>\x1f<file>": the bind depends on the target's bone indices, so
  // one file can legitimately produce different bound clips per character.
  // std::map nodes never move, which is what the Animator's clip pointers
  // rely on.
  std::map<std::string, AnimationClip> kanimBoundCache_;
  AssetManager assets_;
  std::vector<std::string> triggeredSounds_;

  // Visual logic state.
  Library library_;
  ParticleSystem particles_;
  u32 effectSeed_ = 1U;
  // Match surface FX (updateMatchFx): dust, net spring, crowd, shake.
  f64 fxTime_ = 0.0;          // ever-advancing render/game clock
  f64 prevBallVy_ = 0.0;      // last frame's ball vertical velocity
  f64 dustTimer_ = 0.0;       // sprint-puff cadence
  f64 netDisp_ = 0.0;         // goal-net spring displacement (m)
  f64 netVel_ = 0.0;          // ... and its velocity
  f64 netSide_ = -1.0;        // which goal bulges: sign of its z
  f64 crowdT_ = 0.0;          // seconds of crowd celebration left
  f64 shakeAmt_ = 0.0;        // camera shake envelope 0..1
  std::map<std::string, Vec3> fxBasePos_;  // resting transforms, captured once
  bool playOnly_ = false;
  i32 menuMode_ = 0;  // Title's chosen game mode (menuModeName)
  i32 menuRegion_ = 1;  // Title's district (menuRegionName); 1 = the loaded alley
  // The profile as loaded, so a menu mode's overrides (applyMenuModeRules)
  // never stack or leak into the next match, the editor or another world.
  bool menuProfileSaved_ = false;
  std::string menuProfileWorld_;
  u32 savedTeamSize_ = 0U;
  f64 savedMatchSeconds_ = 0.0;
  Screen menuBack_ = Screen::Title;  // where the Controls screen returns to
  std::vector<std::string> hudEvents_;
  std::string currentStage_ = "Main";

  pick::Viewport viewport_;
  std::string selected_;
  std::vector<ActiveDialogue> dialogue_;

  LogicRuntime logicRuntime_;
  bool paused_ = false;
  std::string logicMessage_;
  std::vector<std::string> logicKeysPressed_;  // fed in by the app each frame
  std::vector<std::string> logicKeysHeld_;

  // Arena state, kept per character id.
  std::map<u32, u32> arenaHealth_;
  std::map<u32, u32> arenaAmmo_;
  std::map<u32, f64> arenaReload_;    // seconds left, 0 = not reloading
  std::map<u32, f64> arenaCooldown_;  // seconds until the next shot is allowed
  std::map<u32, f64> arenaRespawn_;   // seconds until a downed fighter returns
  f64 safeZoneElapsed_ = 0.0;
  std::map<u32, f64> safeZoneDamageRemainder_;
  std::map<u32, LootInventory> lootInventories_;
  std::map<EntityHandle, LootStack> lootPickups_;
  std::map<u32, u32> armorDurability_;
  std::map<EntityHandle, u32> armorPickups_;
  std::map<u32, ArenaLootDrop> arenaLootDrops_;
  u32 arenaKills1_ = 0U;
  u32 arenaKills2_ = 0U;
  bool fireHeld_ = false;
  Vec3 lastShotFrom_{0.0, 0.0, 0.0};
  Vec3 lastShotTo_{0.0, 0.0, 0.0};
  bool lastShotHit_ = false;
  f64 shotTracerTime_ = 0.0;
  f64 hitFeedbackTime_ = 0.0;
  HitFeedback hitFeedback_ = HitFeedback::None;
  // Per-character jam detection: where it was, how long it has failed to
  // get anywhere, and how long it should keep sidestepping.
  u32 characterAiKey(u32 id) const;
  std::map<u32, f64> aiPower_;          // runtime factors in [0,1], multiplied by profile skill
  std::map<u32, f64> aiTouchCooldown_;  // per player: seconds until the next touch event
  // Gait bookkeeping (phase 5): last state, the blend ramp, and last frame's
  // horizontal speed (Stopping is a deceleration, which needs a previous).
  std::map<u32, Gait> gait_;
  std::map<u32, f64> gaitBlend_;
  std::map<u32, f64> gaitPrevSpeed_;
  std::map<u32, Vec3> gaitPrevPos_;  // achieved speed = displacement, not asked speed
  std::map<u32, f64> gaitPrevYaw_;   // phase 47: facing history (turn rate)
  std::map<u32, f64> gaitStateAge_;  // phase 47: seconds in current gait
  void updateGait(f64 seconds);
  void updateMatchFx(f64 hostSeconds);  // dust, net spring, crowd, shake

  // One locomotion animation per character, driven by the gait above. The
  // Animator does the retargeting and the cross-fade; this holds which state
  // it is currently playing so a frame that only changes SPEED never restarts
  // the clip.
  struct CharacterAnimation {
    Animator animator;
    std::string clip;  // clip name currently playing ("" = nothing bound)
    std::string file;  // where that clip came from, for diagnostics
    f64 speed = 1.0;   // playback rate actually applied
    f64 rootSpeed = 0.0;  // extracted clip root speed (m/s); 0 = in-place/legacy
    Gait state = Gait::Idle;
    bool valid = false;
    std::string action;  // one-shot trigger playing over the gait ("" = none)
    // Phase 45 foot lock (kanim locomotion only): during a foot's authored
    // contact window its sole anchor is planted in world XZ and the root is
    // translated by the (gain-smoothed) error, so the planted foot does not
    // slide while the body moves over it. Offset is in skeleton space.
    bool lockEnabled = false;
    i32 lockRootBone = -1;
    i32 lockFootBone[2] = {-1, -1};
    i32 lockAnchorVert[2] = {-1, -1};
    std::vector<std::pair<f64, f64>> lockWindows[2];  // clip-time contact spans
    f64 lockClipDuration = 0.0;
    Vec3 lockPlanted[2]{};  // world XZ captured at strike (y unused)
    bool lockPlantedValid[2] = {false, false};
    // Stage 48: true-touchdown gate. lockTouchY is the bind-sampled anchor
    // floor + 12 mm (model space); a plant is captured only when the anchor
    // is at/below it AND its root-relative forward speed has died (the
    // roll-in). Capturing at window entry (40 mm band) anchors the foot up
    // to ~0.6 m before its planted spot on run/sprint clips — the drift
    // saturated the offset clamp and read as ~1 m/s slide (probe-measured).
    f64 lockTouchY[2] = {1e300, 1e300};
    Vec3 lockPrevAnchorWorld[2]{};
    bool lockPrevAnchorValid[2] = {false, false};
    // Stage 48 deferred plant candidate: last frame the anchor sat at
    // floor height with roll-in complete (touchdown gate conditions,
    // regardless of blend/contact). When a gait flicker keeps the blend
    // unsettled through every touchdown moment (steps descent measured:
    // 13 gait changes in 600 frames, live captures ~2), the live capture
    // never fires and stride measurement starves. At window end the
    // candidate feeds stride bookkeeping only — never lock force.
    Vec3 lockCandWorld[2]{};
    bool lockCandValid[2] = {false, false};
    f64 lockCandBestY[2] = {1e300, 1e300};  // deepest anchor height since swing (candidate quality)
    bool lockPrevContact[2] = {false, false};
    f64 lockGain[2] = {0.0, 0.0};
    Vec3 lockOffsetModel{};  // root translation applied in posedCharacterMesh
    Vec3 lockRelease{};      // stale offset faded out after a rebind
    f64 lockReleaseAge = 1.0;
    Vec3 lockLastBodyPos{};
    f64 lockLastYaw = 0.0;
    bool lockLastValid = false;
    // Phase 46 foot IK: per-foot chain (root = parent of the foot bone) and
    // the world-space sole target solved in posedCharacterMesh. The target
    // is refreshed by updateFootLock (ground raycast + contact state);
    // ikWeight smooths engagement so strikes never pop.
    // Phase 47: sole normal in bind-world space per foot (foot orientation
    // alignment target reference), smoothed world pole direction, and the
    // ground support measured by the IK probe last frame.
    Vec3 soleNormalBind[2]{};
    Vec3 poleDirWorld[2]{};
    Vec3 groundNormalWorld[2]{{0.0, 1.0, 0.0}, {0.0, 1.0, 0.0}};
    f64 supportGroundY[2] = {0.0, 0.0};
    bool supportValid[2] = {false, false};
    Vec3 dbgKneeWorld[2]{};
    f64 dbgFlexionDeg[2] = {0.0, 0.0};
    f64 dbgPenetration[2] = {0.0, 0.0};
    i32 ikChainRoot[2] = {-1, -1};
    Vec3 ikEndRest[2]{};  // anchor bind position (skeleton space)
    Vec3 ikTargetWorld[2]{};
    f64 ikWeight[2] = {0.0, 0.0};
    bool ikValid[2] = {false, false};
    // Phase 48 arm IK: caller-set world hand targets solved on the arm
    // chains (root = the hand bone's parent, i.e. the upper-arm/shoulder
    // joint; mid = the hand bone itself at the elbow) in
    // posedCharacterMesh. Discovery mirrors the foot setup ("hand" token,
    // discovered in setupFootLock). Targets and desired weights are
    // caller-owned and survive gait rebinds; armWeight ramps engagement
    // in updateCharacterAnimation, armPoleWorld is the smoothed elbow pole
    // (backward from facing). armReach is the bind chain length used for
    // the reach clamp; armValid says a solve is armed this frame.
    i32 armChainRoot[2] = {-1, -1};
    i32 armMidBone[2] = {-1, -1};
    i32 armAnchorVert[2] = {-1, -1};
    Vec3 armEndRest[2]{};    // hand-tip anchor bind position (skeleton space)
    f64 armReach[2] = {0.0, 0.0};
    Vec3 armTargetWorld[2]{};
    f64 armTargetWeight[2] = {0.0, 0.0};  // desired engagement 0..1
    bool armTargetSet[2] = {false, false};
    f64 armWeight[2] = {0.0, 0.0};        // ramped engagement 0..1
    bool armValid[2] = {false, false};
    Vec3 armPoleWorld[2]{};
    Vec3 dbgArmAnchorWorld[2]{};
    bool dbgArmAnchorValid[2] = {false, false};
    f64 dbgArmFlexionDeg[2] = {0.0, 0.0};
    // Phase 46 pelvis drop: when a planting foot penetrates beyond the
    // leg's reach (tread edges), the root lowers so IK can honour the
    // surface. Smoothed here, applied with the lock offset.
    f64 strideScale = 1.0;  // phase 46 stride warp: residual rate mismatch
    Vec3 dbgAnchorWorld[2]{};
    bool dbgAnchorValid[2] = {false, false};
    std::vector<Transform3D> motionCurrPose;  // phase 46 pose history for
    std::vector<Transform3D> motionPrevPose;  // motion-matching queries
    f64 rootDropY = 0.0;
    f64 rootDropTarget = 0.0;
    // Phase 47 pelvis adjustment: smoothed roll/pitch toward the support
    // height line of the two feet (clamped +-0.10 rad), plus animation-side
    // step detection (support height jumps between frames).
    f64 pelvisTiltRoll = 0.0;
    f64 pelvisTiltPitch = 0.0;
    f64 stepHeight = 0.0;  // signed support delta of the last detected step
    f64 stepAge = 1e9;     // seconds since the last step detection
    f64 strideLength[2] = {0.0, 0.0};  // phase 47 plant-to-plant (m)
    Vec3 dbgStridePrevPlant[2]{};
    bool dbgStridePrevValid[2] = {false, false};
    Vec3 rootTrailBuf[48]{};
    usize rootTrailHead = 0;
    usize rootTrailCount = 0;
    f64 prevSupportGroundY[2] = {0.0, 0.0};
    bool prevSupportValid[2] = {false, false};
    // Phase 46 motion warp (actions): root offset in skeleton XZ, ramped
    // over the warp window and applied next to the lock offset.
    Vec3 warpOffsetModel{};
    Vec3 warpTargetWorld{};
    f64 warpAge = 1.0;      // seconds since the warp started
    f64 warpWindow = 0.0;   // ramp duration to full offset (0 = off)
    f64 warpHoldFade = 0.0; // seconds to fade out after the window
    // Phase 47 motion warp completion: moving-target prediction (constant
    // velocity) and a yaw component steering the root toward a desired
    // facing, both ramped by the same smoothstep factor (no start/end jump).
    Vec3 warpTargetVelWorld{};
    bool warpMoving = false;
    f64 warpYawDelta = 0.0;    // signed shortest-angle delta (clamped +-0.6)
    f64 warpYawApplied = 0.0;  // warpYawDelta * current ramp factor
  };
  std::map<u32, CharacterAnimation> characterAnims_;
  AnimQuality animQuality_ = AnimQuality::Medium;
  std::map<std::string, MotionDatabase> motionDbCache_;  // phase 46, per role entity
  bool motionWarpEnabled_ = true;
  bool animDebugDraw_ = false;
  std::map<u32, std::string> pendingActions_;
  void updateCharacterAnimation(f64 seconds);
  // The anim component authored for an action trigger, or null.
  const AnimationComponent* actionClipFor(const EntityData& role, const std::string& trigger) const;
  // Binds and starts one anim component on a character. Shared by the gait
  // path (loop) and the action path (one-shot).
  bool bindAnimComponent(CharacterAnimation& anim, const EntityData& role, const AnimationComponent& binding,
                         bool loop, f64 blend, bool locomotion = false);
  // The clip an author bound to this gait state, or the next one down the
  // chain when the state itself has no binding. Null when nothing applies.
  const AnimationComponent* gaitClipFor(const EntityData& role, Gait state) const;
  f64 gaitClipSpeed(Gait state, f64 achieved, f64 rootSpeed) const;
  // Phase 45: arm the foot lock for a freshly bound kanim locomotion clip
  // (foot bones + sole anchors + contact windows from the clip itself), and
  // advance it once per frame. allowContact=false (actions) only decays.
  void setupFootLock(CharacterAnimation& anim, const EntityData& role, const AnimationClip& boundClip);
  void updateFootLock(CharacterAnimation& anim, u32 id, const assets::SkinnedAsset& target, f64 seconds,
                      bool allowContact);
  std::map<u32, Vec3> aiLastPos_;
  std::map<u32, f64> aiStuckFor_;
  std::map<u32, f64> aiUnstickFor_;
  Trick trick_ = Trick::None;
  Trick lastTrick_ = Trick::None;
  f64 trickTimer_ = 0.0;   // counts down while a trick runs
  f64 trickLength_ = 0.0;  // how long the running trick lasts
  u32 styleScore_ = 0U;
  u32 pannas1_ = 0U;  // «لایی» count, team 1
  u32 pannas2_ = 0U;  // «لایی» count, team 2
  u32 lastToucher_ = 0U;      // who touched the ball last (character id)
  u32 lastToucherTeam_ = 0U;  // their team (0 = nobody has yet)
  f64 lastTouchAge_ = 1e9;    // seconds since that touch
  f64 pannaTrickSuppress_ = 0.0;             // the nutmeg trick already counted
  // --- Gamebreaker (stage 38) ---
  f64 gamebreakerCharge_ = 0.0;   // meter fill, 0..1 (style points / kGamebreakerStyle)
  bool gamebreakerActive_ = false;  // the powered-up window is burning
  f64 gamebreakerTimer_ = 0.0;    // seconds left in the window
  std::map<u32, f64> pannaCooldown_;         // per defender, seconds remaining
  std::map<u32, Vec3> pannaEntry_;           // where the ball entered their stance
  std::map<u32, f64> pannaEntrySpeed_;       // how fast it did
  bool tournamentActive_ = false;
  bool tournamentComplete_ = false;
  bool tournamentThirdPlace_ = false;  // match 1 is the third-place fixture
  bool tournamentScored_ = false;      // the running match is in the book
  u32 tournamentMatch_ = 0U;
  u32 tournamentSemiGoals_[2] = {0U, 0U};      // MA - ANHA, the real semi
  u32 tournamentSimSemiGoals_[2] = {0U, 0U};   // BACHEHA - KOOCH, (SIM)
  u32 tournamentMatch1Goals_[2] = {0U, 0U};    // the player's second fixture
  u32 tournamentSimFinalGoals_[2] = {0U, 0U};  // the final without the player
  u32 tournamentChampion_ = kTournamentCrews;  // crews = nobody yet
  f64 tournamentSavedAi_ = 0.0;
  void recordTournamentMatch();   // the full-time result goes in the book
  u32 tournamentOpponent() const; // the crew in the other dressing room
  std::string announceText_;                 // the HUD announcement line
  f64 announceTimer_ = 0.0;                  // how long it still shows
  TrickRefusal trickRefusal_ = TrickRefusal::None;
  f64 trickRefusalTimer_ = 0.0;  // seconds the refusal message still shows
  f64 power_ = 0.0;
  bool charging_ = false;
  bool shootHeld_ = false;
  u32 strokes_ = 0U;
  usize currentHole_ = 0U;
  std::vector<u32> scorecard_;
  bool bestIsNew_ = false;  // the round on screen just set the record
  std::vector<GameEvent> events_;
  usize logicEventCursor_ = 0U;  // Presentation may drain later; logic consumes each event once.

  // Pending object (place flow).
  ObjectKind pendingKind_ = ObjectKind::Block;
  f64 pendingSize_ = kWorldBlockMedium;
  bool pendingAxisZ_ = true;
  Vec3 ghost_{0.0, 0.0, 0.0};

  // Game profiles («دنیای جدید» -> «کدام بازی؟»).
  // `profiles_` is in build order (golf, street, grass, battleground, the
  // empty project, then any *.kimiaprofile file) — tests and world loading
  // rely on that. `menuProfileIndex_` is the order the MENU shows them in:
  // the empty project first, so a new scene starts empty, then the games.
  std::string profileDir_ = "profiles";
  std::vector<GameProfile> profiles_;
  std::vector<usize> menuProfileIndex_;  // indices into profiles_ in menu order
  usize profilePage_ = 0U;               // 5 games per screen

  struct ModelSetupUndoState {
    std::string target;
    std::string previousFile;
    std::string configuredFile;
    Vec3 previousScale{1.0, 1.0, 1.0};
    Vec3 configuredScale{1.0, 1.0, 1.0};
    std::vector<AnimationComponent> previousAnimations;
    std::vector<AnimationComponent> configuredAnimations;
  };
  std::optional<ModelSetupUndoState> modelSetupUndo_;

  // Model file placement (catalog -> file list -> size -> place).
  std::string importDir_ = "assets";
  std::vector<std::string> importFiles_;  // OBJ/FBX names, sorted
  usize importPage_ = 0U;                 // 5 files per screen
  std::string pendingFile_;

  // Management (hierarchy list + inspector).
  std::vector<EntityHandle> managed_;
  usize managedIndex_ = 0U;
  usize managePage_ = 0U;     // 5 names per screen
  usize inspectorPage_ = 0U;  // 3 pages of inspector actions
};

}  // namespace kimia
