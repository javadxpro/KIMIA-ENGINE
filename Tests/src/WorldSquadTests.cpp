// Squad shape: the authored formation, the keeper who keeps his shirt, the
// offside law a profile can turn off, and the event table that must never go
// silent again. All of it is football feel, none of it is graphics.
#include <world_test_helpers.h>
#include <kimia/GameProfile.h>
#include <kimia/GameplayEvents.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

using namespace kimia::test::world;  // the shared World-suite helpers

using kimia::u32;

namespace {

using kimia::f64;
using kimia::GameProfile;
using kimia::ProfileIO;
using kimia::SquadRole;
using kimia::Vec3;
using kimia::WorldEditor;
using kimia::kPrimaryCharacter;
using kimia::test::near;
using kimia::test::near3;

// A profile with rules on, in PLAY, on the street court — the alley with a
// referee, which is the only way to ask about the offside law at all.
WorldEditor streetInPlay(GameProfile profile) {
  WorldEditor editor;
  profile.rules = true;
  editor.createWorld(profile);
  editor.choose(0);  // catalog
  editor.choose(1);  // ball
  editor.setGhostPosition(Vec3{0.0, 0.0, 0.0});
  editor.choose(0);  // place
  exitPlace(editor);
  editor.choose(3);  // PLAY
  return editor;
}

// Copies out of the returned list: `builtinProfiles()` hands back a vector by
// value, so a pointer or reference into it dies with it.
// Two worlds built from two profiles, then one player at a time moved onto the
// other's spot — bodies, ball and all. After this the ONLY difference between
// them is the thing a test is asking about, which is the whole trick behind the
// `shape hold` tests below.
void mirrorSquad(const WorldEditor& from, WorldEditor& to) {
  for (const u32 id : from.squadIds()) {
    if (id == kPrimaryCharacter) continue;
    to.setSquadPosition(id, from.squadPosition(id));
  }
  to.setPlayerPosition(from.playerPosition());
  to.setBallPosition(from.ballPosition());
  to.setBallVelocity(Vec3{0.0, 0.0, 0.0});
  // Both worlds came from a profile with the same `ai` line, so the skill that
  // decides how hard they chase is already equal. Nothing here may write to the
  // world being copied from.
}

GameProfile builtinProfile(const char* name) {
  for (const GameProfile& profile : kimia::builtinProfiles()) {
    if (profile.name == name) return profile;
  }
  return GameProfile{};
}

GameProfile streetProfile() { return builtinProfile("street"); }

}  // namespace

// --- The profile format: `slot` and `offside` ---

KIMIA_TEST(world_slot_lines_are_strict_about_roles_and_clamp_the_pitch_fraction) {
  GameProfile profile;
  std::string error;
  const std::string text = "name shaped\n"
                           "team 4\n"
                           "slot GK 0.0 -0.9\n"
                           "slot DF -4.0 0.5\n"    // x clamps to the wall, not to 4 pitches
                           "slot ZZ 0.2 0.3\n"     // a role the engine does not know
                           "slot MF 0.2\n"         // a half-written line
                           "slot FW 0.4 0.75\n";
  KIMIA_REQUIRE(ProfileIO::load(text, profile, error));
  // Two bad lines dropped whole; three players left with a place to stand.
  KIMIA_REQUIRE(profile.squad.size() == 3U);
  KIMIA_REQUIRE(profile.squad[0].role == SquadRole::Keeper);
  KIMIA_REQUIRE(near(profile.squad[0].depth, -0.9));
  KIMIA_REQUIRE(profile.squad[1].role == SquadRole::Defender);
  KIMIA_REQUIRE(near(profile.squad[1].x, -1.0));  // clamped, never wrapped
  KIMIA_REQUIRE(profile.squad[2].role == SquadRole::Forward);
  KIMIA_REQUIRE(near(profile.squad[2].depth, 0.75));
}

KIMIA_TEST(world_offside_is_on_until_the_profile_turns_it_off) {
  GameProfile plain;
  std::string error;
  KIMIA_REQUIRE(ProfileIO::load("name flat\nteam 5\n", plain, error));
  KIMIA_REQUIRE(plain.offside);  // an old profile keeps the law it always had
  KIMIA_REQUIRE(plain.squad.empty());

  GameProfile alley;
  KIMIA_REQUIRE(ProfileIO::load("name alley\nteam 5\noffside off\n", alley, error));
  KIMIA_REQUIRE(!alley.offside);
  // A half-written law is not a law: it is dropped, like every other key.
  GameProfile broken;
  KIMIA_REQUIRE(ProfileIO::load("name broken\nteam 5\noffside maybe\n", broken, error));
  KIMIA_REQUIRE(broken.offside);
}

KIMIA_TEST(world_squad_shape_round_trips_through_save) {
  const GameProfile grass = builtinProfile("grass");
  KIMIA_REQUIRE(grass.squad.size() == 11U);  // ۱۱ در برابر ۱۱, and a place for each
  const std::string saved = ProfileIO::save(grass);
  GameProfile loaded;
  std::string error;
  KIMIA_REQUIRE(ProfileIO::load(saved, loaded, error));
  KIMIA_REQUIRE(loaded.squad.size() == grass.squad.size());
  for (kimia::usize i = 0; i < loaded.squad.size(); ++i) {
    KIMIA_REQUIRE(loaded.squad[i].role == grass.squad[i].role);
    KIMIA_REQUIRE(near(loaded.squad[i].x, grass.squad[i].x, 1e-6));
    KIMIA_REQUIRE(near(loaded.squad[i].depth, grass.squad[i].depth, 1e-6));
  }
  KIMIA_REQUIRE(loaded.offside == grass.offside);
  KIMIA_REQUIRE(ProfileIO::save(loaded) == saved);
  // The alley says the other thing, in the file: no linesman, and no shape.
  const std::string street = ProfileIO::save(streetProfile());
  KIMIA_REQUIRE(street.find("offside off\n") != std::string::npos);
  KIMIA_REQUIRE(street.find("slot ") == std::string::npos);
  // And the pitch that does author a shape writes all eleven places, one line
  // each, so a formation is a file anyone can read and edit — not a table in
  // the engine.
  kimia::usize gk = 0U;
  for (kimia::usize pos = saved.find("slot GK "); pos != std::string::npos; pos = saved.find("slot GK ", pos + 1U)) ++gk;
  KIMIA_REQUIRE(gk == 1U);
}

// --- What the shape does to a world ---

// The shipped alley plus five `slot` lines: same court, same everything else,
// so the ONLY difference between this profile and `streetProfile()` is the
// authored shape. That is what these tests measure — a shaped world against
// the row it replaced, in one test, on one pitch.
GameProfile shapedAlley() {
  GameProfile profile = streetProfile();
  profile.squad = {
      {SquadRole::Keeper, 0.0, -0.90},
      {SquadRole::Defender, -0.60, -0.25},
      {SquadRole::Defender, 0.60, -0.25},
      {SquadRole::Middle, 0.0, 0.15},
      {SquadRole::Forward, 0.0, 0.65},
  };
  return profile;
}

// How far each of a side's players stands from their OWN goal line, plus where
// they are. Team 2's own line is at -Z.
void linesOf(const WorldEditor& editor, std::vector<f64>& depth, std::vector<Vec3>& spots) {
  const f64 ownGoalZ = -editor.world().halfLength();
  for (const u32 id : editor.squadIds()) {
    if (editor.squadTeam(id) != 2U) continue;
    const Vec3 at = editor.squadPosition(id);
    depth.push_back(std::abs(at.z - ownGoalZ));
    spots.push_back(at);
  }
}

KIMIA_TEST(world_an_authored_shape_replaces_the_flat_row) {
  // The alley ships without one, and that is a decision: 3.8 m between the
  // boards is a corridor, not a pitch.
  GameProfile bare = streetProfile();
  KIMIA_REQUIRE(bare.squad.empty());
  WorldEditor row = streetInPlay(bare);
  std::vector<f64> rowDepth;
  std::vector<Vec3> rowSpots;
  linesOf(row, rowDepth, rowSpots);
  KIMIA_REQUIRE(rowDepth.size() == 5U);
  std::sort(rowDepth.begin(), rowDepth.end());
  // One line, five bodies: every player the same distance from their goal.
  KIMIA_REQUIRE(rowDepth.back() - rowDepth.front() < 1e-6);

  WorldEditor shaped = streetInPlay(shapedAlley());
  std::vector<f64> depth;
  std::vector<Vec3> spots;
  linesOf(shaped, depth, spots);
  KIMIA_REQUIRE(depth.size() == 5U);
  std::sort(depth.begin(), depth.end());
  kimia::usize bands = 1U;
  for (kimia::usize i = 1U; i < depth.size(); ++i) {
    if (depth[i] - depth[i - 1U] > 0.5) ++bands;  // a distinct line of the pitch
  }
  KIMIA_REQUIRE(bands >= 4U);  // keeper, back two, linker, striker
  for (kimia::usize a = 0U; a < spots.size(); ++a) {
    for (kimia::usize b = a + 1U; b < spots.size(); ++b) {
      const f64 apart =
          std::sqrt(std::pow(spots[a].x - spots[b].x, 2.0) + std::pow(spots[a].z - spots[b].z, 2.0));
      KIMIA_REQUIRE(apart > 0.5);  // nobody spawns on top of a team-mate
    }
  }
  // The keeper is ON his line and the top of the shape is over the halfway
  // line, in the other side's half. That is what "a shape" means here, and it
  // came out of five lines of text, not out of the engine.
  KIMIA_REQUIRE(depth[0] < 1.5);
  KIMIA_REQUIRE(depth.back() > shaped.world().halfLength());
  // A pitch wide enough for wings does author one, mirrored for both sides.
  KIMIA_REQUIRE(builtinProfile("grass").squad.size() == 11U);
}

KIMIA_TEST(world_the_authored_keeper_keeps_his_shirt) {
  // The old rule was "whoever is deepest right now", which handed the shirt to
  // a different player every few seconds and left the net to whoever happened
  // to be standing near it. An authored keeper wears it even with a team-mate
  // behind him — and the shirt is what the keeper logic reads, so this is the
  // difference between a keeper and a spectator.
  WorldEditor shaped = streetInPlay(shapedAlley());
  const u32 keeper = shaped.aiKeeper(2U);
  KIMIA_REQUIRE(keeper != 0U);
  const kimia::SquadSlot* slot = shaped.squadSlotFor(keeper);
  KIMIA_REQUIRE(slot != nullptr);
  KIMIA_REQUIRE(slot->role == SquadRole::Keeper);

  // Send an outfield player deeper than the keeper: he stays the keeper.
  u32 roamer = 0U;
  for (const u32 id : shaped.squadIds()) {
    if (id == kPrimaryCharacter || id == keeper || shaped.squadTeam(id) != 2U) continue;
    roamer = id;
    break;
  }
  KIMIA_REQUIRE(roamer != 0U);
  shaped.setSquadPosition(roamer, Vec3{0.0, 0.5, -7.95});  // on the line, deeper than the GK
  KIMIA_REQUIRE(shaped.aiKeeper(2U) == keeper);

  // The same positions with no `slot` lines fall back to the old rule, and the
  // shirt moves. Five lines of profile, one different team.
  WorldEditor row = streetInPlay(streetProfile());
  row.setSquadPosition(roamer, Vec3{0.0, 0.5, -7.95});
  KIMIA_REQUIRE(row.aiKeeper(2U) == roamer);
  KIMIA_REQUIRE(row.squadSlotFor(roamer) == nullptr);
}

KIMIA_TEST(world_you_are_the_slot_the_profile_did_not_give_anyone) {
  // Five a side means five authored places and four team-mates: the human is
  // the fifth, wearing the place nobody was given. Indexing a side by counting
  // the team-mates with a smaller id is what makes that true on both sides.
  WorldEditor editor = streetInPlay(shapedAlley());
  const GameProfile shape = shapedAlley();
  const kimia::usize slots = shape.squad.size();
  KIMIA_REQUIRE(slots == 5U);
  KIMIA_REQUIRE(editor.squadSlotFor(kPrimaryCharacter) == nullptr);  // you are not authored
  kimia::usize ours = 0U;
  kimia::usize theirs = 0U;
  for (const u32 id : editor.squadIds()) {
    if (id == kPrimaryCharacter) continue;
    const kimia::SquadSlot* home = editor.squadSlotFor(id);
    KIMIA_REQUIRE(home != nullptr);
    KIMIA_REQUIRE(home->role == shape.squad[editor.squadIndexFor(id) % slots].role);
    (editor.squadTeam(id) == 1U ? ours : theirs) += 1U;
  }
  KIMIA_REQUIRE(ours == 4U);    // four team-mates, and you
  KIMIA_REQUIRE(theirs == 5U);  // the other side is whole
  // The keeper of each side is the authored one, and the place left over is the
  // striker's — yours.
  KIMIA_REQUIRE(editor.squadSlotFor(editor.aiKeeper(1U))->role == SquadRole::Keeper);
  KIMIA_REQUIRE(editor.squadSlotFor(editor.aiKeeper(2U))->role == SquadRole::Keeper);
  KIMIA_REQUIRE(shape.squad[4].role == SquadRole::Forward);
}

KIMIA_TEST(world_the_alley_has_no_linesman_and_grass_still_does) {
  // Offside is a law a pitch asks for. The alley never did, so the same rule
  // engine must whistle a grass fixture and say nothing on the street.
  GameProfile alley = streetProfile();
  KIMIA_REQUIRE(!alley.offside);
  WorldEditor noLaw = streetInPlay(alley);

  GameProfile withLaw = streetProfile();
  withLaw.offside = true;
  WorldEditor law = streetInPlay(withLaw);

  auto mateBeyondEveryone = [](WorldEditor& world) {
    u32 mate = 0U;
    for (const u32 id : world.squadIds()) {
      if (id != kPrimaryCharacter && world.squadTeam(id) == 1U) {
        mate = id;
        break;
      }
    }
    KIMIA_REQUIRE(mate != 0U);
    world.setSquadPosition(mate, Vec3{0.0, 0.5, -5.0});  // deep in the opposition half
    return mate;
  };

  const u32 a = mateBeyondEveryone(noLaw);
  const u32 b = mateBeyondEveryone(law);
  KIMIA_REQUIRE(noLaw.rulesEnabled());
  KIMIA_REQUIRE(!noLaw.offsideFor(a));  // the flag stays down
  KIMIA_REQUIRE(law.offsideFor(b));     // same position, same law engine: given
}

// --- The event table: nothing the engine raises may be silent ---

KIMIA_TEST(world_every_game_event_has_a_trigger_and_a_sound) {
  // The header claims the table is exhaustive and a test walks every value.
  // It had already drifted once — a pass and a keeper's save were fired and
  // played nothing — so the walk is the whole point of this test.
  const WorldEditor::GameEvent every[] = {
      WorldEditor::GameEvent::Shot,   WorldEditor::GameEvent::Kick,    WorldEditor::GameEvent::Pass,
      WorldEditor::GameEvent::Save,   WorldEditor::GameEvent::Holed,   WorldEditor::GameEvent::Goal,
      WorldEditor::GameEvent::RoundOver, WorldEditor::GameEvent::Whistle, WorldEditor::GameEvent::Tackle,
      WorldEditor::GameEvent::Trick};
  const std::vector<std::pair<std::string, std::vector<kimia::u8>>> bank = kimia::gameplaySoundBank();
  for (const WorldEditor::GameEvent event : every) {
    const std::string trigger = kimia::triggerFor(event);
    const std::string cue = kimia::soundCueFor(event);
    KIMIA_REQUIRE(!trigger.empty());
    KIMIA_REQUIRE(!cue.empty());
    KIMIA_REQUIRE(std::string(WorldEditor::eventTriggerName(event)) == trigger);
    bool registered = false;
    for (const auto& entry : bank) {
      if (entry.first == cue && !entry.second.empty()) registered = true;
    }
    KIMIA_REQUIRE(registered);  // a cue the app has no bytes for is still silence
  }
  // And the table itself is in enum order, with one row per event.
  KIMIA_REQUIRE(kimia::gameplayEvents().size() == sizeof(every) / sizeof(every[0]));
}

// --- `shape hold`: how much of the authored depth survives into play ---

KIMIA_TEST(world_shape_hold_is_a_number_between_zero_and_one) {
  GameProfile asked;
  std::string error;
  KIMIA_REQUIRE(ProfileIO::load("name a\nteam 5\nshape hold 0.65\n", asked, error));
  KIMIA_REQUIRE(near(asked.shapeHold, 0.65));

  GameProfile plain;
  KIMIA_REQUIRE(ProfileIO::load("name b\nteam 5\n", plain, error));
  // The default is 0: a profile that says nothing gets the line the engine
  // always held, not a formation nobody asked for.
  KIMIA_REQUIRE(near(plain.shapeHold, kimia::kProfileShapeHoldDefault));
  KIMIA_REQUIRE(near(plain.shapeHold, 0.0));

  GameProfile clamped;
  KIMIA_REQUIRE(ProfileIO::load("name c\nshape hold 3\n", clamped, error));
  KIMIA_REQUIRE(near(clamped.shapeHold, 1.0));  // clamped like `field`, not refused

  GameProfile garbage;
  KIMIA_REQUIRE(ProfileIO::load("name d\nshape tilt 0.5\nshape hold\n", garbage, error));
  KIMIA_REQUIRE(near(garbage.shapeHold, kimia::kProfileShapeHoldDefault));  // both lines dropped

  // And the number is only written when it says something, so every profile
  // already on disk saves exactly the bytes it used to.
  GameProfile shaped;
  KIMIA_REQUIRE(ProfileIO::load("name e\nteam 5\nslot GK 0.0 -0.9\n", shaped, error));
  KIMIA_REQUIRE(ProfileIO::save(shaped).find("shape hold") == std::string::npos);
  shaped.shapeHold = 0.2;
  const std::string saved = ProfileIO::save(shaped);
  KIMIA_REQUIRE(saved.find("shape hold 0.200000\n") != std::string::npos);
  GameProfile back;
  KIMIA_REQUIRE(ProfileIO::load(saved, back, error));
  KIMIA_REQUIRE(near(back.shapeHold, 0.2, 1e-6));
  KIMIA_REQUIRE(ProfileIO::save(back) == saved);
}

KIMIA_TEST(world_shape_hold_zero_is_the_line_the_engine_already_knew) {
  WorldEditor shaped = streetInPlay(shapedAlley());  // authored shape, default hold
  WorldEditor row = streetInPlay(streetProfile());    // same court, no shape at all
  KIMIA_REQUIRE(!shaped.world().profile.squad.empty());
  KIMIA_REQUIRE(near(shaped.world().profile.shapeHold, 0.0));
  KIMIA_REQUIRE(shaped.squadIds().size() == row.squadIds().size());
  mirrorSquad(shaped, row);

  // Same bodies, same ball. With a hold of 0 the authored places must change
  // NOTHING about where the support maths sends anybody — not a metre, not a
  // rounding error. That is the only meaning "additive" can have here.
  kimia::usize checked = 0U;
  for (const u32 id : shaped.squadIds()) {
    if (id == kPrimaryCharacter) continue;
    KIMIA_REQUIRE(near3(shaped.aiTargetFor(id), row.aiTargetFor(id), 1e-9));
    ++checked;
  }
  KIMIA_REQUIRE(checked >= 8U);  // every shirt on both sides, keeper and chaser too
}

KIMIA_TEST(world_shape_hold_is_exactly_the_mix_it_claims_to_be) {
  WorldEditor zero = streetInPlay(shapedAlley());
  GameProfile halfOfIt = shapedAlley();
  halfOfIt.shapeHold = 0.5;
  WorldEditor mixed = streetInPlay(halfOfIt);
  mirrorSquad(zero, mixed);

  // A kickoff place IS the authored line, so it can be read off the world rather
  // than recomputed here — which is also the point: `shape hold` mixes the depth
  // a side started on into the depth it is told to hold.
  kimia::usize moved = 0U;
  for (const u32 id : zero.squadIds()) {
    if (id == kPrimaryCharacter) continue;
    const f64 homeZ = zero.squadPosition(id).z;
    const f64 before = zero.aiTargetFor(id).z;
    const f64 after = mixed.aiTargetFor(id).z;
    if (near(before, after, 1e-9)) continue;  // keeper and chaser: not this rule's business
    KIMIA_REQUIRE(near(after, 0.5 * homeZ + 0.5 * before, 1e-9));  // exactly the midpoint
    KIMIA_REQUIRE(std::abs(after - homeZ) < std::abs(before - homeZ));  // and nearer its own place
    // The lane is NOT part of the deal: width stays the even spread it always
    // was, because on a 3.8 m corridor two authored lanes land on one another.
    KIMIA_REQUIRE(near(mixed.aiTargetFor(id).x, zero.aiTargetFor(id).x, 1e-9));
    ++moved;
  }
  KIMIA_REQUIRE(moved >= 3U);  // and it really is the supporting players it moves
}
