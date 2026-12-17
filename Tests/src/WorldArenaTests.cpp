// World suite: arena mode — the third-person shooter on the battleground
// profile. Health, ammunition, rounds and the computer fighters.
#include <kimia/SafeZone.h>
#include <kimia/WorldIO.h>
#include <world_test_helpers.h>

#include <string>
#include <vector>

using namespace kimia::test::world;  // the shared World-suite helpers

namespace {

using kimia::Vec3;
using kimia::WorldEditor;
using kimia::f64;
using kimia::i32;
using kimia::u32;

}  // namespace

// --- Stage 30: arena mode (the third-person shooter) ---

namespace {
void arenaInPlay(WorldEditor& editor) {
  createWorldFor(editor, "battleground");
  editor.choose(3);  // straight to PLAY: a shooter needs no ball
}
}  // namespace

KIMIA_TEST(world_arena_is_a_battleground_thing_only) {
  // The same engine, but the ball is replaced by a rifle. Every football
  // profile must be completely untouched by it.
  WorldEditor arena;
  arenaInPlay(arena);
  KIMIA_REQUIRE(arena.arenaMode());
  KIMIA_REQUIRE(arena.profile().arena);

  for (const char* name : {"street", "grass", "golf"}) {
    WorldEditor football;
    createWorldFor(football, name);
    KIMIA_REQUIRE(!football.arenaMode());
    // No weapon state leaks into a football world.
    KIMIA_REQUIRE(football.health(kimia::kPrimaryCharacter) == 0U);
    KIMIA_REQUIRE(football.ammo(kimia::kPrimaryCharacter) == 0U);
    KIMIA_REQUIRE(football.arenaHudText().empty());
    KIMIA_REQUIRE(!football.fire());  // no rifle in a football match
    KIMIA_REQUIRE(!football.reload());
    // And no cover blocks are dropped onto a pitch.
    KIMIA_REQUIRE(football.objectCount() == 0U);
  }
}

KIMIA_TEST(world_arena_starts_everyone_whole_and_loaded) {
  WorldEditor editor;
  arenaInPlay(editor);
  KIMIA_REQUIRE(editor.squadCount() > 1U);
  for (const u32 id : editor.squadIds()) {
    KIMIA_REQUIRE(editor.health(id) == editor.profile().health);
    KIMIA_REQUIRE(editor.ammo(id) == editor.profile().magazine);
    KIMIA_REQUIRE(!editor.reloading(id));
    KIMIA_REQUIRE(!editor.downed(id));
  }
  KIMIA_REQUIRE(editor.arenaScore(1U) == 0U);
  KIMIA_REQUIRE(editor.arenaScore(2U) == 0U);
  KIMIA_REQUIRE(editor.arenaHudText() == "HP 100  AMMO 30/30");
}

KIMIA_TEST(world_arena_firing_spends_a_round_and_respects_the_fire_rate) {
  WorldEditor editor;
  arenaInPlay(editor);
  const u32 magazine = editor.profile().magazine;

  KIMIA_REQUIRE(editor.fire());
  KIMIA_REQUIRE(editor.ammo(kimia::kPrimaryCharacter) == magazine - 1U);
  // A second shot in the same instant is not allowed: the weapon has a
  // rate of fire, or a held trigger would empty the magazine in one frame.
  KIMIA_REQUIRE(!editor.fire());
  KIMIA_REQUIRE(editor.ammo(kimia::kPrimaryCharacter) == magazine - 1U);

  // Wait out the interval and it fires again.
  editor.update(1.0 / editor.profile().fireRate + 0.01);
  KIMIA_REQUIRE(editor.fire());
  KIMIA_REQUIRE(editor.ammo(kimia::kPrimaryCharacter) == magazine - 2U);

  // The shot is a real ray with a start and an end.
  KIMIA_REQUIRE((editor.lastShotTo() - editor.lastShotFrom()).length() > 0.5);
}

KIMIA_TEST(world_arena_reload_refills_after_its_time) {
  WorldEditor editor;
  arenaInPlay(editor);
  const u32 magazine = editor.profile().magazine;
  // A full magazine cannot be reloaded.
  KIMIA_REQUIRE(!editor.reload());

  KIMIA_REQUIRE(editor.fire());
  KIMIA_REQUIRE(editor.reload());
  KIMIA_REQUIRE(editor.reloading(kimia::kPrimaryCharacter));
  KIMIA_REQUIRE(editor.arenaHudText() == "HP 100  RELOADING");
  // No shooting mid-reload, and no starting a second one.
  KIMIA_REQUIRE(!editor.fire());
  KIMIA_REQUIRE(!editor.reload());

  // Half way through it is still running.
  editor.update(editor.profile().reloadTime * 0.5);
  KIMIA_REQUIRE(editor.reloading(kimia::kPrimaryCharacter));
  KIMIA_REQUIRE(editor.ammo(kimia::kPrimaryCharacter) == magazine - 1U);
  // Finished: a full magazine.
  editor.update(editor.profile().reloadTime * 0.6);
  KIMIA_REQUIRE(!editor.reloading(kimia::kPrimaryCharacter));
  KIMIA_REQUIRE(editor.ammo(kimia::kPrimaryCharacter) == magazine);
}

KIMIA_TEST(world_arena_a_shot_damages_the_enemy_but_never_a_team_mate) {
  WorldEditor editor;
  arenaInPlay(editor);
  // Find one of each and line them up point blank in front of the human.
  u32 enemy = 0U;
  u32 mate = 0U;
  for (const u32 id : editor.squadIds()) {
    if (id == kimia::kPrimaryCharacter) continue;
    if (editor.squadTeam(id) == 2U && enemy == 0U) enemy = id;
    if (editor.squadTeam(id) == 1U && mate == 0U) mate = id;
  }
  KIMIA_REQUIRE(enemy != 0U);
  KIMIA_REQUIRE(mate != 0U);

  // Everyone else well out of the line of fire.
  for (const u32 id : editor.squadIds()) {
    if (id != kimia::kPrimaryCharacter) editor.setSquadPosition(id, Vec3{40.0, 0.5, 40.0});
  }
  // Duel off to one side: the middle of the arena has a cover block in it,
  // and a bullet that stops on concrete proves nothing about damage.
  const f64 lane = editor.world().halfWidth() * 0.2;
  editor.setPlayerPosition(Vec3{lane, 0.5, 3.0});
  editor.setAimYaw(0.0);  // toward -Z

  // A team-mate in the way takes nothing: friendly fire would decide the
  // match by accident.
  editor.setSquadPosition(mate, Vec3{lane, 0.5, 0.0});
  KIMIA_REQUIRE(editor.fire());
  KIMIA_REQUIRE(editor.health(mate) == editor.profile().health);
  KIMIA_REQUIRE(!editor.lastShotHit());
  editor.setSquadPosition(mate, Vec3{40.0, 0.5, 40.0});

  // An enemy in the same spot loses exactly one hit's worth.
  editor.setSquadPosition(enemy, Vec3{lane, 0.5, 0.0});
  editor.update(1.0 / editor.profile().fireRate + 0.01);
  KIMIA_REQUIRE(editor.fire());
  KIMIA_REQUIRE(editor.lastShotHit());
  KIMIA_REQUIRE(editor.health(enemy) == editor.profile().health - editor.profile().damage);
}

KIMIA_TEST(world_arena_enough_hits_downs_a_fighter_and_scores_a_kill) {
  WorldEditor editor;
  arenaInPlay(editor);
  u32 enemy = 0U;
  for (const u32 id : editor.squadIds()) {
    if (editor.squadTeam(id) == 2U) {
      enemy = id;
      break;
    }
  }
  KIMIA_REQUIRE(enemy != 0U);
  for (const u32 id : editor.squadIds()) {
    if (id != kimia::kPrimaryCharacter) editor.setSquadPosition(id, Vec3{40.0, 0.5, 40.0});
  }
  const f64 lane = editor.world().halfWidth() * 0.2;  // clear of the centre block
  editor.setPlayerPosition(Vec3{lane, 0.5, 3.0});
  editor.setAimYaw(0.0);
  editor.setSquadPosition(enemy, Vec3{lane, 0.5, 0.0});

  // Exactly the number of hits the numbers say it should take.
  const u32 needed = (editor.profile().health + editor.profile().damage - 1U) / editor.profile().damage;
  KIMIA_REQUIRE(needed > 1U);  // a one-shot kill would be no fun
  for (u32 shot = 0U; shot < needed; ++shot) {
    editor.setSquadPosition(enemy, Vec3{lane, 0.5, 0.0});  // hold it in place
    KIMIA_REQUIRE(editor.fire());
    editor.update(1.0 / editor.profile().fireRate + 0.01);
  }
  KIMIA_REQUIRE(editor.health(enemy) == 0U);
  KIMIA_REQUIRE(editor.downed(enemy));
  KIMIA_REQUIRE(editor.arenaScore(1U) == 1U);  // our kill
  KIMIA_REQUIRE(editor.arenaScore(2U) == 0U);
}

KIMIA_TEST(world_arena_a_downed_fighter_comes_back_whole) {
  WorldEditor editor;
  arenaInPlay(editor);
  u32 enemy = 0U;
  for (const u32 id : editor.squadIds()) {
    if (editor.squadTeam(id) == 2U) {
      enemy = id;
      break;
    }
  }
  for (const u32 id : editor.squadIds()) {
    if (id != kimia::kPrimaryCharacter) editor.setSquadPosition(id, Vec3{40.0, 0.5, 40.0});
  }
  const f64 lane = editor.world().halfWidth() * 0.2;
  editor.setPlayerPosition(Vec3{lane, 0.5, 3.0});
  editor.setAimYaw(0.0);
  const u32 needed = (editor.profile().health + editor.profile().damage - 1U) / editor.profile().damage;
  for (u32 shot = 0U; shot < needed; ++shot) {
    editor.setSquadPosition(enemy, Vec3{lane, 0.5, 0.0});
    editor.fire();
    editor.update(1.0 / editor.profile().fireRate + 0.01);
  }
  KIMIA_REQUIRE(editor.downed(enemy));

  // Still down a moment later, back on their feet after the respawn.
  editor.update(kimia::kArenaRespawnTime * 0.4);
  KIMIA_REQUIRE(editor.downed(enemy));
  editor.update(kimia::kArenaRespawnTime);
  KIMIA_REQUIRE(!editor.downed(enemy));
  KIMIA_REQUIRE(editor.health(enemy) == editor.profile().health);
  KIMIA_REQUIRE(editor.ammo(enemy) == editor.profile().magazine);
  // And back at their own end rather than where they fell.
  KIMIA_REQUIRE(editor.squadPosition(enemy).z < 0.0);
}

KIMIA_TEST(world_arena_cover_stops_a_bullet) {
  // An arena without cover is a shooting gallery: the first build managed
  // 183 kills a minute in an empty box.
  WorldEditor editor;
  arenaInPlay(editor);
  KIMIA_REQUIRE(editor.objectCount() > 0U);  // the arena really has cover in it

  // Fire at the middle of the arena from outside it: the shot must stop
  // on a block well short of its full range.
  editor.setPlayerPosition(Vec3{0.0, 0.5, 8.0});
  editor.setAimYaw(0.0);
  KIMIA_REQUIRE(editor.fire());
  const f64 travelled = (editor.lastShotTo() - editor.lastShotFrom()).length();
  KIMIA_REQUIRE(travelled < editor.profile().range);
}

KIMIA_TEST(world_arena_fights_itself_without_stalling) {
  // Left alone, the two squads must have a real firefight: shots fired,
  // hits landed, and nobody frozen.
  WorldEditor editor;
  arenaInPlay(editor);
  i32 shots = 0;
  for (i32 f = 0; f < 1800; ++f) {  // thirty seconds
    editor.update(1.0 / 60.0);
    for (const WorldEditor::GameEvent event : editor.drainEvents()) {
      if (event == WorldEditor::GameEvent::Shot) ++shots;
    }
  }
  KIMIA_REQUIRE(shots > 100);  // they are actually shooting
  // And somebody is winning something: a firefight that scores nothing in
  // thirty seconds is a stalemate, not a game.
  KIMIA_REQUIRE(editor.arenaScore(1U) + editor.arenaScore(2U) > 0U);
}

KIMIA_TEST(world_arena_hud_and_pads_replace_the_football_ones) {
  WorldEditor editor;
  arenaInPlay(editor);
  // The trigger and the magazine, not a dribble button.
  bool hasFire = false;
  bool hasReload = false;
  for (const auto& pad : editor.tapPad()) {
    if (pad.second == "f") hasFire = true;
    if (pad.second == "r") hasReload = true;
  }
  KIMIA_REQUIRE(hasFire);
  KIMIA_REQUIRE(hasReload);
  // Held fire is on the movement pad too.
  bool heldFire = false;
  for (const auto& pad : editor.holdPad()) {
    if (pad.second == "f") heldFire = true;
  }
  KIMIA_REQUIRE(heldFire);

  // The HUD shows health and ammo alongside the kill count.
  const std::vector<std::string> lines = editor.hudLines();
  bool hasHealth = false;
  bool hasKills = false;
  for (const std::string& line : lines) {
    if (line.find("HP 100") != std::string::npos) hasHealth = true;
    if (line.find("MA 0 - 0 ANHA") != std::string::npos) hasKills = true;
  }
  KIMIA_REQUIRE(hasHealth);
  KIMIA_REQUIRE(hasKills);
}

KIMIA_TEST(world_elimination_profile_roundtrip) {
  kimia::GameProfile profile;
  profile.arena = true;
  profile.elimination = true;
  kimia::GameProfile loaded;
  std::string error;
  KIMIA_REQUIRE(kimia::ProfileIO::load(kimia::ProfileIO::save(profile), loaded, error));
  KIMIA_REQUIRE(loaded.arena && loaded.elimination);
  KIMIA_REQUIRE(!kimia::ProfileIO::parseLine("elimination perhaps", loaded));
}

KIMIA_TEST(world_elimination_no_respawn_and_ends_on_last_team) {
  WorldEditor editor;
  createWorldFor(editor, "battleground");
  kimia::GameProfile profile=editor.profile();
  profile.elimination=true;profile.teamSize=2U;profile.aiSkill=0;profile.matchSeconds=180;
  editor.createWorld(profile);editor.choose(3);
  KIMIA_REQUIRE(editor.arenaAlive(1U)==2U && editor.arenaAlive(2U)==2U);
  std::vector<u32> enemies;
  for (u32 id:editor.squadIds()) {
    if (editor.squadTeam(id)==2U) enemies.push_back(id);
    if (id!=kimia::kPrimaryCharacter) editor.setSquadPosition(id,Vec3{40,0.5,40});
  }
  KIMIA_REQUIRE(enemies.size()==2U);
  const f64 lane=editor.world().halfWidth()*0.2;
  editor.setPlayerPosition(Vec3{lane,0.5,3});editor.setAimYaw(0);
  const u32 shots=(profile.health+profile.damage-1U)/profile.damage;
  for (u32 enemy:enemies) {
    for (u32 i=0;i<shots;++i) {
      editor.setSquadPosition(enemy,Vec3{lane,0.5,0});
      KIMIA_REQUIRE(editor.fire());editor.update(1.0/profile.fireRate+0.01);
    }
    editor.setSquadPosition(enemy,Vec3{40,0.5,40});
    if (enemy==enemies.front()) {
      KIMIA_REQUIRE(!editor.roundOver() && editor.arenaAlive(2U)==1U);
      editor.update(kimia::kArenaRespawnTime+0.1);
      KIMIA_REQUIRE(editor.downed(enemy));
    }
  }
  KIMIA_REQUIRE(editor.roundOver() && editor.arenaWinner()==1U);
  KIMIA_REQUIRE(editor.arenaAlive(2U)==0U && !editor.fire());
  editor.choose(0);
  KIMIA_REQUIRE(!editor.roundOver() && editor.arenaAlive(1U)==2U && editor.arenaAlive(2U)==2U);
}

KIMIA_TEST(world_eliminated_fighter_does_not_block_shots_or_score_twice) {
  WorldEditor editor;createWorldFor(editor,"battleground");kimia::GameProfile profile=editor.profile();
  profile.elimination=true;profile.teamSize=2U;profile.aiSkill=0;
  editor.createWorld(profile);editor.choose(3);
  std::vector<u32> enemies;
  for (u32 id:editor.squadIds()) {
    if(editor.squadTeam(id)==2U) enemies.push_back(id);
    if(id!=kimia::kPrimaryCharacter) editor.setSquadPosition(id,Vec3{40,0.5,40});
  }
  KIMIA_REQUIRE(enemies.size()==2U);
  const f64 lane=editor.world().halfWidth()*0.2;editor.setPlayerPosition(Vec3{lane,0.5,6});editor.setAimYaw(0);
  const u32 shots=(profile.health+profile.damage-1U)/profile.damage;
  for(u32 i=0;i<shots;++i){editor.setSquadPosition(enemies[0],Vec3{lane,0.5,3});KIMIA_REQUIRE(editor.fire());editor.update(1.0/profile.fireRate+0.01);}
  KIMIA_REQUIRE(editor.downed(enemies[0]) && editor.arenaScore(1U)==1U);
  editor.setSquadPosition(enemies[0],Vec3{lane,0.5,3});editor.setSquadPosition(enemies[1],Vec3{lane,0.5,0});
  KIMIA_REQUIRE(editor.fire());
  KIMIA_REQUIRE(editor.health(enemies[1])==profile.health-profile.damage);
  KIMIA_REQUIRE(editor.arenaScore(1U)==1U);
}

KIMIA_TEST(world_battleground_sample_published_mode_and_diagnostics) {
  WorldEditor editor;std::string error;
  KIMIA_REQUIRE(editor.startPublished("Worlds/battleground_prototype.kimia",error));
  KIMIA_REQUIRE(editor.eliminationMode() && editor.arenaAlive(1U)==2U && editor.arenaAlive(2U)==2U);
  KIMIA_REQUIRE(editor.statsLine().find("alive 2-2")!=std::string::npos);
  KIMIA_REQUIRE(editor.statsLine().find("AMMO 30/30")!=std::string::npos);
  editor.backToMenu();KIMIA_REQUIRE(editor.playing());
}

KIMIA_TEST(battleground_safe_zone_schedule_and_exposure_are_deterministic) {
  kimia::SafeZoneSpec spec;spec.enabled=true;spec.startRadius=20;spec.endRadius=10;
  spec.waitSeconds=5;spec.shrinkSeconds=10;spec.damagePerSecond=4;
  KIMIA_REQUIRE(kimia::validSafeZone(spec));
  KIMIA_REQUIRE(kimia::test::near(kimia::safeZoneRadius(spec,0),20));
  KIMIA_REQUIRE(kimia::test::near(kimia::safeZoneRadius(spec,10),15));
  KIMIA_REQUIRE(kimia::test::near(kimia::safeZoneRadius(spec,20),10));
  KIMIA_REQUIRE(kimia::test::near(kimia::safeZoneOutsideSeconds(spec,16,0,20),11));
  KIMIA_REQUIRE(kimia::test::near(kimia::safeZoneOutsideSeconds(spec,20,0,5),0));
  KIMIA_REQUIRE(kimia::test::near(kimia::safeZoneOutsideSeconds(spec,21,0,20),20));
  spec.shrinkSeconds=0;KIMIA_REQUIRE(!kimia::validSafeZone(spec));
}

KIMIA_TEST(battleground_safe_zone_profile_roundtrips_and_rejects_invalid_atomically) {
  kimia::GameProfile profile;profile.arena=true;profile.elimination=true;
  profile.safeZone={true,20,6,30,90,6};std::string error;
  kimia::GameProfile loaded;
  KIMIA_REQUIRE(kimia::ProfileIO::load(kimia::ProfileIO::save(profile),loaded,error));
  KIMIA_REQUIRE(loaded.safeZone.enabled && loaded.safeZone.startRadius==20 && loaded.safeZone.damagePerSecond==6);
  KIMIA_REQUIRE(!kimia::ProfileIO::parseLine("zone 20 nan 0 1 1",loaded));
  KIMIA_REQUIRE(!kimia::ProfileIO::parseLine("zone 4 5 0 1 1",loaded));
  KIMIA_REQUIRE(!kimia::ProfileIO::parseLine("zone 20 5 0 0 1",loaded));
  KIMIA_REQUIRE(loaded.safeZone.startRadius==20 && loaded.safeZone.endRadius==6);
}

KIMIA_TEST(battleground_safe_zone_damages_outside_and_resets_on_restart) {
  WorldEditor editor;createWorldFor(editor,"battleground");auto profile=editor.profile();
  profile.elimination=true;profile.teamSize=1;profile.aiSkill=0;profile.matchSeconds=60;
  profile.safeZone={true,15,5,2,10,5};editor.createWorld(profile);editor.choose(3);
  u32 enemy=0;for(auto id:editor.squadIds())if(editor.squadTeam(id)==2U)enemy=id;
  KIMIA_REQUIRE(enemy!=0U);editor.setPlayerPosition(Vec3{0,0.5,0});editor.setSquadPosition(enemy,Vec3{10,0.5,0});
  editor.update(2);KIMIA_REQUIRE(kimia::test::near(editor.safeZoneRadius(),15));
  editor.update(5);KIMIA_REQUIRE(kimia::test::near(editor.safeZoneRadius(),10));
  KIMIA_REQUIRE(editor.health(enemy)==profile.health);
  editor.update(1);KIMIA_REQUIRE(editor.health(enemy)==profile.health-5);
  editor.setPaused(true);editor.update(10);KIMIA_REQUIRE(kimia::test::near(editor.safeZoneElapsed(),8));editor.setPaused(false);
  editor.update(19);KIMIA_REQUIRE(editor.roundOver() && editor.arenaWinner()==1U && editor.health(enemy)==0U);
  editor.choose(0);KIMIA_REQUIRE(kimia::test::near(editor.safeZoneElapsed(),0));
  KIMIA_REQUIRE(editor.health(enemy)==profile.health);
}

KIMIA_TEST(battleground_safe_zone_world_io_rejects_bad_data_without_replacing_current_world) {
  WorldEditor editor;createWorldFor(editor,"battleground");auto profile=editor.profile();
  profile.elimination=true;profile.safeZone={true,20,6,30,90,6};editor.createWorld(profile);
  std::string text,error;KIMIA_REQUIRE(kimia::WorldIO::save(editor.world(),text));
  kimia::WorldData copy;KIMIA_REQUIRE(kimia::WorldIO::load(text,copy,error));
  KIMIA_REQUIRE(copy.profile.safeZone.enabled && copy.profile.safeZone.endRadius==6);
  const auto originalCount=editor.entityNames().size();
  KIMIA_REQUIRE(!editor.loadWorldText(text+"\n# profile zone 20 nan 30 90 6\n",error));
  KIMIA_REQUIRE(editor.entityNames().size()==originalCount && editor.profile().safeZone.endRadius==6);
  copy.profile.safeZone.shrinkSeconds=0;
  KIMIA_REQUIRE(!kimia::WorldIO::save(copy,text) && kimia::ProfileIO::save(copy.profile).empty());
}

KIMIA_TEST(battleground_zone_applies_remaining_time_before_match_timeout) {
  WorldEditor editor;createWorldFor(editor,"battleground");auto profile=editor.profile();
  profile.elimination=true;profile.teamSize=1;profile.aiSkill=0;profile.matchSeconds=1;
  profile.safeZone={true,5,5,0,1,100};editor.createWorld(profile);editor.choose(3);
  u32 enemy=0;for(auto id:editor.squadIds())if(editor.squadTeam(id)==2U)enemy=id;
  editor.setPlayerPosition(Vec3{10,0.5,0});editor.setSquadPosition(enemy,Vec3{0,0.5,0});
  editor.update(1);KIMIA_REQUIRE(editor.roundOver() && editor.downed(kimia::kPrimaryCharacter));
  KIMIA_REQUIRE(editor.arenaWinner()==2U);
}

KIMIA_TEST(battleground_zone_damage_fraction_survives_frame_splitting_and_reentry) {
  WorldEditor editor;createWorldFor(editor,"battleground");auto profile=editor.profile();
  profile.elimination=true;profile.teamSize=1;profile.aiSkill=0;profile.matchSeconds=100;
  profile.safeZone={true,5,5,0,1,1};editor.createWorld(profile);editor.choose(3);
  u32 enemy=0;for(auto id:editor.squadIds())if(editor.squadTeam(id)==2U)enemy=id;
  editor.setPlayerPosition(Vec3{0,0.5,0});editor.setSquadPosition(enemy,Vec3{10,0.5,0});
  editor.update(0.4);KIMIA_REQUIRE(editor.health(enemy)==profile.health);
  editor.setSquadPosition(enemy,Vec3{0,0.5,0});editor.update(0.5);
  KIMIA_REQUIRE(editor.health(enemy)==profile.health);
  editor.setSquadPosition(enemy,Vec3{10,0.5,0});editor.update(0.6);
  KIMIA_REQUIRE(editor.health(enemy)==profile.health-1U);
}

KIMIA_TEST(battleground_zone_simultaneous_eliminations_draw) {
  WorldEditor editor;createWorldFor(editor,"battleground");auto profile=editor.profile();
  profile.elimination=true;profile.teamSize=1;profile.aiSkill=0;profile.matchSeconds=30;
  profile.safeZone={true,5,5,0,1,100};editor.createWorld(profile);editor.choose(3);
  u32 enemy=0;for(auto id:editor.squadIds())if(editor.squadTeam(id)==2U)enemy=id;
  editor.setPlayerPosition(Vec3{10,0.5,0});editor.setSquadPosition(enemy,Vec3{-10,0.5,0});
  editor.update(1);KIMIA_REQUIRE(editor.roundOver() && editor.arenaWinner()==0U);
}

KIMIA_TEST(battleground_zone_bots_aim_to_reenter_and_golden_goal_does_not_freeze_round) {
  WorldEditor editor;createWorldFor(editor,"battleground");auto profile=editor.profile();
  profile.elimination=true;profile.teamSize=1;profile.aiSkill=0.5;profile.matchSeconds=1;profile.goldenGoal=true;
  profile.safeZone={true,5,5,0,1,0};editor.createWorld(profile);editor.choose(3);
  u32 enemy=0;for(auto id:editor.squadIds())if(editor.squadTeam(id)==2U)enemy=id;
  editor.setSquadPosition(enemy,Vec3{10,0.5,0});const Vec3 target=editor.aiTargetFor(enemy);
  KIMIA_REQUIRE(kimia::test::near(target.x,0) && kimia::test::near(target.z,0));
  editor.update(1);KIMIA_REQUIRE(editor.roundOver());
}

KIMIA_TEST(battleground_loot_profile_roundtrips_opt_in) {
  kimia::GameProfile profile;profile.arena=true;profile.elimination=true;profile.loot=true;
  kimia::GameProfile loaded;std::string error;
  KIMIA_REQUIRE(kimia::ProfileIO::load(kimia::ProfileIO::save(profile),loaded,error) && loaded.loot);
  KIMIA_REQUIRE(!kimia::ProfileIO::parseLine("loot maybe",loaded) && loaded.loot);
  KIMIA_REQUIRE(!kimia::ProfileIO::parseLine("loot on extra",loaded));
}

KIMIA_TEST(battleground_loot_pickups_are_runtime_only_and_restore_on_new_round) {
  WorldEditor editor;createWorldFor(editor,"battleground");auto profile=editor.profile();
  profile.loot=true;profile.elimination=true;profile.teamSize=1;profile.aiSkill=0;profile.matchSeconds=100;
  editor.createWorld(profile);const std::string item=editor.createObject("cube",Vec3{0,0,0});
  KIMIA_REQUIRE(editor.addEntityTag(item,"pickup_ammo"));
  const auto handle=editor.world().scene.find(item);editor.choose(3);
  KIMIA_REQUIRE(editor.lootRemaining(handle)==profile.magazine);
  editor.setPlayerPosition(Vec3{0,0.5,0});editor.update(0.02);
  KIMIA_REQUIRE(editor.lootRemaining(handle)==0U);
  KIMIA_REQUIRE(editor.lootInventory(kimia::kPrimaryCharacter).reserve==profile.magazine*2U);
  KIMIA_REQUIRE(editor.world().scene.get(handle)!=nullptr); // not destroyed from authoring data
  std::string snapshot;KIMIA_REQUIRE(kimia::WorldIO::save(editor.world(),snapshot));
  kimia::WorldData reloaded;std::string error;KIMIA_REQUIRE(kimia::WorldIO::load(snapshot,reloaded,error));
  KIMIA_REQUIRE(reloaded.scene.get(reloaded.scene.find(item))->hasTag("pickup_ammo"));
  editor.backToMenu();editor.choose(3);
  KIMIA_REQUIRE(editor.lootRemaining(handle)==profile.magazine);
  KIMIA_REQUIRE(editor.lootInventory(kimia::kPrimaryCharacter).reserve==profile.magazine);
}

KIMIA_TEST(battleground_loot_limited_reload_never_creates_ammunition) {
  WorldEditor editor;createWorldFor(editor,"battleground");auto profile=editor.profile();
  profile.loot=true;profile.elimination=true;profile.teamSize=1;profile.aiSkill=0;profile.matchSeconds=100;
  profile.magazine=3U;profile.reloadTime=0.2;editor.createWorld(profile);editor.choose(3);
  for(int magazine=0;magazine<2;++magazine) {
    for(u32 i=0;i<profile.magazine;++i){KIMIA_REQUIRE(editor.fire());editor.update(1.0/profile.fireRate+0.01);}
    if(magazine==0){KIMIA_REQUIRE(editor.reloading(kimia::kPrimaryCharacter));editor.update(0.3);
      KIMIA_REQUIRE(editor.ammo(kimia::kPrimaryCharacter)==3U && editor.lootInventory(kimia::kPrimaryCharacter).reserve==0U);}
  }
  KIMIA_REQUIRE(editor.ammo(kimia::kPrimaryCharacter)==0U);
  KIMIA_REQUIRE(!editor.reloading(kimia::kPrimaryCharacter) && !editor.reload() && !editor.fire());
}

KIMIA_TEST(battleground_loot_medkit_pickup_and_healing) {
  WorldEditor editor;createWorldFor(editor,"battleground");auto profile=editor.profile();
  profile.loot=true;profile.elimination=true;profile.teamSize=1;profile.aiSkill=0;profile.matchSeconds=100;
  profile.safeZone={true,5,5,0,1,20};editor.createWorld(profile);
  const std::string item=editor.createObject("cube",Vec3{0,0,0});KIMIA_REQUIRE(editor.addEntityTag(item,"pickup_medkit"));
  const auto handle=editor.world().scene.find(item);editor.choose(3);
  u32 enemy=0;for(u32 id:editor.squadIds())if(editor.squadTeam(id)==2U)enemy=id;
  editor.setSquadPosition(enemy,Vec3{0,0.5,-2});editor.setPlayerPosition(Vec3{10,0.5,0});editor.update(1);
  KIMIA_REQUIRE(editor.health(kimia::kPrimaryCharacter)==profile.health-20U);
  editor.setPlayerPosition(Vec3{0,0.5,0});editor.update(0.02);
  KIMIA_REQUIRE(editor.lootRemaining(handle)==0U && editor.lootInventory(kimia::kPrimaryCharacter).medkits==1U);
  KIMIA_REQUIRE(editor.useMedkit() && editor.health(kimia::kPrimaryCharacter)==profile.health);
  KIMIA_REQUIRE(!editor.useMedkit());
}

KIMIA_TEST(battleground_loot_pause_and_ambiguous_pickups) {
  WorldEditor editor;createWorldFor(editor,"battleground");auto profile=editor.profile();
  profile.loot=true;profile.elimination=true;profile.teamSize=1;profile.aiSkill=0;profile.matchSeconds=100;
  editor.createWorld(profile);
  const auto item=editor.createObject("cube",Vec3{0,0,0});
  KIMIA_REQUIRE(editor.addEntityTag(item,"pickup_ammo") && editor.addEntityTag(item,"pickup_medkit"));
  const auto handle=editor.world().scene.find(item);editor.choose(3);editor.setPlayerPosition(Vec3{0,0.5,0});
  editor.setPaused(true);editor.update(0.1);
  KIMIA_REQUIRE(!editor.useMedkit() && !editor.lootPickup(handle));
  editor.setPaused(false);editor.update(0.1);
  KIMIA_REQUIRE(editor.lootInventory(kimia::kPrimaryCharacter).reserve==profile.magazine);
}

KIMIA_TEST(battleground_loot_disabled_preserves_legacy_behavior) {
  WorldEditor editor;createWorldFor(editor,"battleground");auto profile=editor.profile();
  profile.loot=true;profile.elimination=false;profile.teamSize=1;profile.aiSkill=0;editor.createWorld(profile);
  const auto item=editor.createObject("cube",Vec3{0,0,0});KIMIA_REQUIRE(editor.addEntityTag(item,"pickup_ammo"));
  const auto handle=editor.world().scene.find(item);editor.choose(3);editor.setPlayerPosition(Vec3{0,0.5,0});editor.update(0.1);
  KIMIA_REQUIRE(!editor.lootMode() && !editor.lootPickup(handle) && !editor.useMedkit());
  KIMIA_REQUIRE(editor.fire() && editor.reload());editor.update(profile.reloadTime+0.1);
  KIMIA_REQUIRE(editor.ammo(kimia::kPrimaryCharacter)==profile.magazine);
}

KIMIA_TEST(battleground_loot_malformed_serialized_setting_fails) {
  kimia::GameProfile profile;std::string error;
  KIMIA_REQUIRE(!kimia::ProfileIO::load("name test\nloot on junk\n",profile,error));
  kimia::WorldData world;error.clear();
  KIMIA_REQUIRE(!kimia::WorldIO::load("# KIMIA scene v1\n# profile loot bogus\n",world,error));
}

KIMIA_TEST(battleground_loot_partial_stack_remains_until_space_is_available) {
  WorldEditor editor;createWorldFor(editor,"battleground");auto profile=editor.profile();
  profile.loot=true;profile.elimination=true;profile.teamSize=1;profile.aiSkill=0;profile.matchSeconds=100;
  profile.magazine=3;profile.reloadTime=0.1;editor.createWorld(profile);
  const auto first=editor.createObject("cube",Vec3{0,0,0});
  const auto second=editor.createObject("cube",Vec3{0,0,0});
  const auto third=editor.createObject("cube",Vec3{0,0,0});
  for (const auto& item:{first,second,third}) KIMIA_REQUIRE(editor.addEntityTag(item,"pickup_ammo"));
  const auto thirdHandle=editor.world().scene.find(third);editor.choose(3);
  editor.setPlayerPosition(Vec3{0,0.5,0});editor.update(0.01);
  KIMIA_REQUIRE(editor.lootInventory(kimia::kPrimaryCharacter).reserve==9U && editor.lootRemaining(thirdHandle)==3U);
  KIMIA_REQUIRE(editor.fire() && editor.reload());editor.update(0.2);
  KIMIA_REQUIRE(editor.lootInventory(kimia::kPrimaryCharacter).reserve==8U);
  editor.update(0.01);
  KIMIA_REQUIRE(editor.lootInventory(kimia::kPrimaryCharacter).reserve==9U && editor.lootRemaining(thirdHandle)==2U);
}

KIMIA_TEST(battleground_loot_pickup_body_does_not_block_shots) {
  WorldEditor editor;createWorldFor(editor,"battleground");auto profile=editor.profile();
  profile.loot=true;profile.elimination=true;profile.teamSize=1;profile.aiSkill=0;editor.createWorld(profile);
  const auto item=editor.createObject("block",Vec3{4,0,3});
  KIMIA_REQUIRE(editor.addEntityTag(item,"pickup_ammo"));editor.choose(3);
  u32 enemy=0;for(u32 id:editor.squadIds())if(editor.squadTeam(id)==2U)enemy=id;
  editor.setPlayerPosition(Vec3{4,0.5,6});editor.setSquadPosition(enemy,Vec3{4,0.5,0});editor.setAimYaw(0);
  KIMIA_REQUIRE(editor.fire());KIMIA_REQUIRE(editor.health(enemy)==profile.health-profile.damage);
}

KIMIA_TEST(battleground_loot_pause_cannot_fire_or_collect) {
  WorldEditor editor;createWorldFor(editor,"battleground");auto profile=editor.profile();
  profile.loot=true;profile.elimination=true;profile.teamSize=1;profile.aiSkill=0;editor.createWorld(profile);
  const auto item=editor.createObject("cube",Vec3{0,0,0});KIMIA_REQUIRE(editor.addEntityTag(item,"pickup_medkit"));
  const auto handle=editor.world().scene.find(item);editor.choose(3);editor.setPlayerPosition(Vec3{0,0.5,0});
  editor.setPaused(true);editor.update(0.1);
  KIMIA_REQUIRE(!editor.fire() && editor.lootRemaining(handle)==1U);
  editor.setPaused(false);editor.update(0.1);KIMIA_REQUIRE(editor.lootRemaining(handle)==0U);
}

KIMIA_TEST(battleground_loot_sample_loads_with_four_pickups) {
  WorldEditor editor;std::string error;
  KIMIA_REQUIRE(editor.startPublished("Worlds/battleground_loot_prototype.kimia",error));
  KIMIA_REQUIRE(editor.lootMode() && editor.safeZoneActive());
  const auto ammo=editor.world().scene.find("Ammo_South");
  const auto kit=editor.world().scene.find("Medkit_South");
  KIMIA_REQUIRE(editor.lootRemaining(ammo)==editor.profile().magazine && editor.lootRemaining(kit)==1U);
  KIMIA_REQUIRE(editor.statsLine().find("RESERVE 30  MEDKIT 0")!=std::string::npos);
}

KIMIA_TEST(battleground_loot_bot_seeks_and_uses_a_medkit_when_injured) {
  WorldEditor editor;createWorldFor(editor,"battleground");auto profile=editor.profile();
  profile.loot=true;profile.elimination=true;profile.teamSize=1;profile.aiSkill=0;profile.matchSeconds=100;
  profile.safeZone={true,5,5,0,1,20};editor.createWorld(profile);
  const auto item=editor.createObject("cube",Vec3{3,0,0});KIMIA_REQUIRE(editor.addEntityTag(item,"pickup_medkit"));
  editor.choose(3);u32 enemy=0;for(u32 id:editor.squadIds())if(editor.squadTeam(id)==2U)enemy=id;
  editor.setPlayerPosition(Vec3{-3,0.5,0});editor.setSquadPosition(enemy,Vec3{10,0.5,0});editor.update(3);
  KIMIA_REQUIRE(editor.health(enemy)==40U);editor.setSquadPosition(enemy,Vec3{0,0.5,0});
  const Vec3 target=editor.aiTargetFor(enemy);KIMIA_REQUIRE(kimia::test::near(target.x,3) && kimia::test::near(target.z,0));
  editor.setSquadPosition(enemy,Vec3{3,0.5,0});editor.update(0.01);
  KIMIA_REQUIRE(editor.lootInventory(enemy).medkits==1U && editor.health(enemy)==40U);
  editor.setAiSkill(0.5);editor.update(0.01);
  KIMIA_REQUIRE(editor.health(enemy)==80U && editor.lootInventory(enemy).medkits==0U);
}

KIMIA_TEST(battleground_loot_bot_prefers_safe_nearest_pickup_deterministically) {
  WorldEditor editor;createWorldFor(editor,"battleground");auto profile=editor.profile();
  profile.loot=true;profile.elimination=true;profile.teamSize=1;profile.aiSkill=0;profile.matchSeconds=100;
  profile.safeZone={true,5,5,0,1,20};editor.createWorld(profile);
  const auto outside=editor.createObject("cube",Vec3{5.2,0,0});
  const auto left=editor.createObject("cube",Vec3{-2,0,0});
  const auto right=editor.createObject("cube",Vec3{2,0,0});
  for (const auto& item:{outside,left,right}) KIMIA_REQUIRE(editor.addEntityTag(item,"pickup_medkit"));
  editor.choose(3);u32 enemy=0;for(u32 id:editor.squadIds())if(editor.squadTeam(id)==2U)enemy=id;
  editor.setPlayerPosition(Vec3{0,0.5,-3});editor.setSquadPosition(enemy,Vec3{10,0.5,0});editor.update(3);
  editor.setSquadPosition(enemy,Vec3{0,0.5,0});const Vec3 target=editor.aiTargetFor(enemy);
  KIMIA_REQUIRE(kimia::test::near(target.x,-2) && kimia::test::near(target.z,0));
  editor.setSquadPosition(enemy,Vec3{4,0.5,0});
  KIMIA_REQUIRE(kimia::test::near(editor.aiTargetFor(enemy).x,2));
}

KIMIA_TEST(battleground_loot_tabs_in_malformed_setting_are_not_silently_ignored) {
  kimia::GameProfile profile;std::string error;
  KIMIA_REQUIRE(!kimia::ProfileIO::load("name test\nloot\tnope\n",profile,error));
  kimia::WorldData world;KIMIA_REQUIRE(!kimia::WorldIO::load("# KIMIA scene v1\n# profile loot\tnope\n",world,error));
}

KIMIA_TEST(battleground_loot_competing_characters_do_not_duplicate_items) {
  WorldEditor editor;createWorldFor(editor,"battleground");auto profile=editor.profile();
  profile.loot=true;profile.elimination=true;profile.teamSize=1;profile.aiSkill=0;editor.createWorld(profile);
  const auto item=editor.createObject("cube",Vec3{4,0,0});KIMIA_REQUIRE(editor.addEntityTag(item,"pickup_medkit"));
  const auto handle=editor.world().scene.find(item);editor.choose(3);
  u32 enemy=0;for(u32 id:editor.squadIds())if(editor.squadTeam(id)==2U)enemy=id;
  editor.setPlayerPosition(Vec3{4,0.5,0});editor.setSquadPosition(enemy,Vec3{4,0.5,0});editor.update(0.01);
  const u32 total=editor.lootInventory(kimia::kPrimaryCharacter).medkits+editor.lootInventory(enemy).medkits;
  KIMIA_REQUIRE(total==1U && editor.lootRemaining(handle)==0U);
  KIMIA_REQUIRE(editor.lootInventory(kimia::kPrimaryCharacter).medkits==1U);
}

KIMIA_TEST(battleground_loot_downed_fighter_cannot_finish_reload_heal_or_collect) {
  WorldEditor editor;createWorldFor(editor,"battleground");auto profile=editor.profile();
  profile.loot=true;profile.elimination=true;profile.teamSize=2;profile.aiSkill=0;profile.matchSeconds=100;
  profile.reloadTime=5;profile.safeZone={true,5,5,0,1,100};editor.createWorld(profile);
  const auto first=editor.createObject("cube",Vec3{0,0,0});
  const auto second=editor.createObject("cube",Vec3{3,0,0});
  KIMIA_REQUIRE(editor.addEntityTag(first,"pickup_medkit") && editor.addEntityTag(second,"pickup_medkit"));
  const auto handle=editor.world().scene.find(second);editor.choose(3);
  for(u32 id:editor.squadIds()) if(id!=kimia::kPrimaryCharacter) editor.setSquadPosition(id,Vec3{-3,0.5,0});
  editor.setPlayerPosition(Vec3{0,0.5,0});editor.update(0.01);
  KIMIA_REQUIRE(editor.lootInventory(kimia::kPrimaryCharacter).medkits==1U);
  KIMIA_REQUIRE(editor.fire() && editor.reload());editor.setPlayerPosition(Vec3{10,0.5,0});editor.update(1.1);
  KIMIA_REQUIRE(editor.downed(kimia::kPrimaryCharacter) && !editor.roundOver());
  KIMIA_REQUIRE(!editor.reloading(kimia::kPrimaryCharacter) && !editor.useMedkit());
  KIMIA_REQUIRE(editor.lootInventory(kimia::kPrimaryCharacter).reserve==profile.magazine);
  editor.setPlayerPosition(Vec3{3,0.5,0});editor.update(0.1);
  KIMIA_REQUIRE(editor.lootRemaining(handle)==1U && editor.lootInventory(kimia::kPrimaryCharacter).medkits==1U);
}

KIMIA_TEST(battleground_armor_profile_is_opt_in_and_strictly_persisted) {
  kimia::GameProfile profile;profile.arena=true;profile.elimination=true;profile.loot=true;profile.armor=true;
  kimia::GameProfile loaded;std::string error;
  KIMIA_REQUIRE(kimia::ProfileIO::load(kimia::ProfileIO::save(profile),loaded,error) && loaded.armor);
  KIMIA_REQUIRE(!kimia::ProfileIO::parseLine("armor on extra",loaded) && loaded.armor);
  KIMIA_REQUIRE(!kimia::ProfileIO::load("name test\narmor\tbroken\n",loaded,error));
  kimia::WorldData world;KIMIA_REQUIRE(!kimia::WorldIO::load("# KIMIA scene v1\n# profile armor nope\n",world,error));
  loaded.armor=false;KIMIA_REQUIRE(kimia::ProfileIO::save(loaded).find("armor ")==std::string::npos);
}

KIMIA_TEST(battleground_armor_pickup_absorbs_bullets_and_resets) {
  WorldEditor editor;createWorldFor(editor,"battleground");auto profile=editor.profile();
  profile.armor=true;profile.loot=true;profile.elimination=true;profile.teamSize=1;profile.aiSkill=0;profile.matchSeconds=100;
  editor.createWorld(profile);const auto item=editor.createObject("cube",Vec3{4,0,0});
  KIMIA_REQUIRE(editor.addEntityTag(item,"pickup_armor"));const auto handle=editor.world().scene.find(item);
  editor.choose(3);u32 enemy=0;for(u32 id:editor.squadIds())if(editor.squadTeam(id)==2U)enemy=id;
  editor.setPlayerPosition(Vec3{4,0.5,6});editor.setSquadPosition(enemy,Vec3{4,0.5,0});editor.update(0.01);
  KIMIA_REQUIRE(editor.armorMode() && editor.armor(enemy)==50U && editor.lootRemaining(handle)==0U);
  KIMIA_REQUIRE(editor.fire());KIMIA_REQUIRE(editor.health(enemy)==profile.health-9U && editor.armor(enemy)==42U);
  KIMIA_REQUIRE(editor.arenaHudText().find("ARMOR 0")!=std::string::npos);
  editor.backToMenu();editor.choose(3);
  KIMIA_REQUIRE(editor.armor(enemy)==0U && editor.lootRemaining(handle)==50U);
}

KIMIA_TEST(battleground_armor_does_not_absorb_zone_damage) {
  WorldEditor editor;createWorldFor(editor,"battleground");auto profile=editor.profile();
  profile.armor=true;profile.loot=true;profile.elimination=true;profile.teamSize=1;profile.aiSkill=0;profile.matchSeconds=100;
  profile.safeZone={true,5,5,0,1,20};editor.createWorld(profile);
  const auto item=editor.createObject("cube",Vec3{10,0,0});KIMIA_REQUIRE(editor.addEntityTag(item,"pickup_armor"));
  editor.choose(3);u32 enemy=0;for(u32 id:editor.squadIds())if(editor.squadTeam(id)==2U)enemy=id;
  editor.setSquadPosition(enemy,Vec3{0,0.5,-2});editor.setPlayerPosition(Vec3{10,0.5,0});editor.update(0.01);
  KIMIA_REQUIRE(editor.armor(kimia::kPrimaryCharacter)==50U);editor.update(1);
  KIMIA_REQUIRE(editor.armor(kimia::kPrimaryCharacter)==50U && editor.health(kimia::kPrimaryCharacter)==80U);
}

KIMIA_TEST(battleground_armor_stacks_and_opt_out_are_isolated) {
  WorldEditor editor;createWorldFor(editor,"battleground");auto profile=editor.profile();
  profile.armor=true;profile.loot=true;profile.elimination=true;profile.teamSize=1;profile.aiSkill=0;editor.createWorld(profile);
  const auto a=editor.createObject("cube",Vec3{4,0,0});const auto b=editor.createObject("cube",Vec3{4,0,0});
  const auto c=editor.createObject("cube",Vec3{4,0,0});for(const auto& item:{a,b,c})KIMIA_REQUIRE(editor.addEntityTag(item,"pickup_armor"));
  const auto handle=editor.world().scene.find(c);editor.choose(3);editor.setPlayerPosition(Vec3{4,0.5,0});editor.update(0.01);
  KIMIA_REQUIRE(editor.armor(kimia::kPrimaryCharacter)==100U && editor.lootRemaining(handle)==50U);
  editor.backToMenu();profile.armor=false;editor.createWorld(profile);
  const auto ignored=editor.createObject("cube",Vec3{4,0,0});KIMIA_REQUIRE(editor.addEntityTag(ignored,"pickup_armor"));
  const auto ignoredHandle=editor.world().scene.find(ignored);editor.choose(3);editor.setPlayerPosition(Vec3{4,0.5,0});editor.update(0.01);
  KIMIA_REQUIRE(!editor.armorMode() && editor.armor(kimia::kPrimaryCharacter)==0U && !editor.lootPickup(ignoredHandle));
}

KIMIA_TEST(battleground_armor_partial_pickup_replenishes_after_damage) {
  WorldEditor editor;createWorldFor(editor,"battleground");auto profile=editor.profile();
  profile.armor=true;profile.loot=true;profile.elimination=true;profile.teamSize=1;profile.aiSkill=0;profile.matchSeconds=100;
  editor.createWorld(profile);std::string third;
  for(int i=0;i<3;++i){third=editor.createObject("cube",Vec3{4,0,0});KIMIA_REQUIRE(editor.addEntityTag(third,"pickup_armor"));}
  const auto handle=editor.world().scene.find(third);editor.choose(3);
  u32 enemy=0;for(u32 id:editor.squadIds())if(editor.squadTeam(id)==2U)enemy=id;
  editor.setPlayerPosition(Vec3{4,0.5,6});editor.setSquadPosition(enemy,Vec3{4,0.5,0});editor.update(0.01);
  KIMIA_REQUIRE(editor.armor(enemy)==100U && editor.lootRemaining(handle)==50U);
  KIMIA_REQUIRE(editor.fire() && editor.armor(enemy)==92U);editor.update(0.01);
  KIMIA_REQUIRE(editor.armor(enemy)==100U && editor.lootRemaining(handle)==42U);
}

KIMIA_TEST(battleground_armor_ambiguous_tags_and_paused_pickups_are_safe) {
  WorldEditor editor;createWorldFor(editor,"battleground");auto profile=editor.profile();
  profile.armor=true;profile.loot=true;profile.elimination=true;profile.teamSize=1;profile.aiSkill=0;editor.createWorld(profile);
  const auto ambiguous=editor.createObject("cube",Vec3{4,0,0});
  KIMIA_REQUIRE(editor.addEntityTag(ambiguous,"pickup_armor") && editor.addEntityTag(ambiguous,"pickup_ammo"));
  const auto item=editor.createObject("cube",Vec3{4,0,0});KIMIA_REQUIRE(editor.addEntityTag(item,"pickup_armor"));
  const auto handle=editor.world().scene.find(item);const auto bad=editor.world().scene.find(ambiguous);
  editor.choose(3);editor.setPlayerPosition(Vec3{4,0.5,0});editor.setPaused(true);editor.update(0.1);
  KIMIA_REQUIRE(editor.armor(kimia::kPrimaryCharacter)==0U && editor.lootRemaining(handle)==50U && !editor.lootPickup(bad));
  editor.setPaused(false);editor.update(0.1);KIMIA_REQUIRE(editor.armor(kimia::kPrimaryCharacter)==50U);
  KIMIA_REQUIRE(editor.lootInventory(kimia::kPrimaryCharacter).reserve==profile.magazine);
}

KIMIA_TEST(battleground_armor_sample_loads_and_persists) {
  WorldEditor editor;std::string error;KIMIA_REQUIRE(editor.startPublished("Worlds/battleground_armor_prototype.kimia",error));
  KIMIA_REQUIRE(editor.armorMode() && editor.lootRemaining(editor.world().scene.find("Armor_South"))==50U);
  std::string text;KIMIA_REQUIRE(kimia::WorldIO::save(editor.world(),text));kimia::WorldData loaded;
  KIMIA_REQUIRE(kimia::WorldIO::load(text,loaded,error) && loaded.profile.armor);
  KIMIA_REQUIRE(loaded.scene.get(loaded.scene.find("Armor_South"))->hasTag("pickup_armor"));
}

KIMIA_TEST(battleground_drop_profile_is_optional_and_strict) {
  kimia::GameProfile profile;profile.arena=true;profile.elimination=true;profile.loot=true;profile.lootDrops=true;
  kimia::GameProfile loaded;std::string error;
  KIMIA_REQUIRE(kimia::ProfileIO::load(kimia::ProfileIO::save(profile),loaded,error) && loaded.lootDrops);
  KIMIA_REQUIRE(!kimia::ProfileIO::parseLine("loot-drops off extra",loaded) && loaded.lootDrops);
  KIMIA_REQUIRE(!kimia::ProfileIO::load("name test\nloot-drops\twrong\n",loaded,error));
  kimia::WorldData world;KIMIA_REQUIRE(!kimia::WorldIO::load("# KIMIA scene v1\n# profile loot-drops nope\n",world,error));
}

KIMIA_TEST(battleground_drop_is_created_once_on_elimination_then_collected_and_reset) {
  WorldEditor editor;createWorldFor(editor,"battleground");auto profile=editor.profile();
  profile.lootDrops=true;profile.loot=true;profile.elimination=true;profile.teamSize=2;profile.aiSkill=0;
  profile.damage=100;profile.matchSeconds=100;editor.createWorld(profile);editor.choose(3);
  std::vector<u32> enemies;
  for(u32 id:editor.squadIds())if(id!=kimia::kPrimaryCharacter){editor.setSquadPosition(id,Vec3{16,0.5,16});if(editor.squadTeam(id)==2U)enemies.push_back(id);}
  KIMIA_REQUIRE(enemies.size()==2U);const auto victim=enemies[0];
  editor.setPlayerPosition(Vec3{4,0.5,6});editor.setSquadPosition(victim,Vec3{4,0.5,0});editor.setAimYaw(0);
  const auto sceneCount=editor.world().scene.count();KIMIA_REQUIRE(editor.fire() && editor.downed(victim));
  KIMIA_REQUIRE(editor.lootDrops().size()==1U && editor.lootDrops().at(victim).contents.reserve==profile.magazine);
  KIMIA_REQUIRE(editor.lootInventory(victim).reserve==0U && editor.world().scene.count()==sceneCount);
  editor.setPlayerPosition(Vec3{4,0.5,0});editor.update(0.01);
  KIMIA_REQUIRE(editor.lootInventory(kimia::kPrimaryCharacter).reserve==profile.magazine*2U);
  KIMIA_REQUIRE(editor.lootDrops().empty() && editor.world().scene.count()==sceneCount);
  editor.update(0.01);KIMIA_REQUIRE(editor.lootInventory(kimia::kPrimaryCharacter).reserve==profile.magazine*2U);
  editor.backToMenu();editor.choose(3);KIMIA_REQUIRE(editor.lootDrops().empty() && editor.lootInventory(victim).reserve==profile.magazine);
}

KIMIA_TEST(battleground_drop_on_zone_death_leaves_kits_and_reserve_once) {
  WorldEditor editor;createWorldFor(editor,"battleground");auto profile=editor.profile();
  profile.lootDrops=true;profile.loot=true;profile.elimination=true;profile.teamSize=2;profile.aiSkill=0;profile.matchSeconds=100;
  profile.safeZone={true,5,5,0,1,100};editor.createWorld(profile);
  const auto kit=editor.createObject("cube",Vec3{0,0,0});KIMIA_REQUIRE(editor.addEntityTag(kit,"pickup_medkit"));editor.choose(3);
  for(u32 id:editor.squadIds())if(id!=kimia::kPrimaryCharacter)editor.setSquadPosition(id,Vec3{-3,0.5,0});
  editor.setPlayerPosition(Vec3{0,0.5,0});editor.update(0.01);
  KIMIA_REQUIRE(editor.lootInventory(kimia::kPrimaryCharacter).medkits==1U);
  editor.setPlayerPosition(Vec3{10,0.5,0});editor.update(1.1);
  const auto& drops=editor.lootDrops();const auto found=drops.find(kimia::kPrimaryCharacter);
  KIMIA_REQUIRE(found!=drops.end() && found->second.contents.reserve==profile.magazine && found->second.contents.medkits==1U);
  KIMIA_REQUIRE(editor.lootInventory(kimia::kPrimaryCharacter).reserve==0U && !editor.roundOver());
  editor.update(0.1);KIMIA_REQUIRE(editor.lootDrops().size()==1U && found->second.contents.medkits==1U);
}

KIMIA_TEST(battleground_drop_injured_bot_seeks_a_safe_crate_with_medkit) {
  WorldEditor editor;createWorldFor(editor,"battleground");auto profile=editor.profile();
  profile.lootDrops=true;profile.loot=true;profile.elimination=true;profile.teamSize=2;profile.aiSkill=0;
  profile.damage=100;profile.matchSeconds=100;profile.safeZone={true,15,15,0,1,20};editor.createWorld(profile);
  const auto kit=editor.createObject("cube",Vec3{4,0,0});KIMIA_REQUIRE(editor.addEntityTag(kit,"pickup_medkit"));
  editor.choose(3);std::vector<u32> enemies;
  for(u32 id:editor.squadIds())if(id!=kimia::kPrimaryCharacter){editor.setSquadPosition(id,Vec3{-8,0.5,0});if(editor.squadTeam(id)==2U)enemies.push_back(id);}
  KIMIA_REQUIRE(enemies.size()==2U);const u32 victim=enemies[0],seeker=enemies[1];
  editor.setPlayerPosition(Vec3{4,0.5,6});editor.setSquadPosition(victim,Vec3{4,0.5,0});editor.update(0.01);
  KIMIA_REQUIRE(editor.lootInventory(victim).medkits==1U);editor.setAimYaw(0);KIMIA_REQUIRE(editor.fire());
  KIMIA_REQUIRE(editor.lootDrops().at(victim).contents.medkits==1U);
  editor.setSquadPosition(seeker,Vec3{20,0.5,0});editor.update(3);KIMIA_REQUIRE(editor.health(seeker)==40U);
  editor.setSquadPosition(seeker,Vec3{0,0.5,0});const Vec3 target=editor.aiTargetFor(seeker);
  KIMIA_REQUIRE(kimia::test::near(target.x,4) && kimia::test::near(target.z,0));
}

KIMIA_TEST(battleground_drop_partial_pickup_keeps_remainder_when_full) {
  WorldEditor editor;createWorldFor(editor,"battleground");auto profile=editor.profile();
  profile.lootDrops=true;profile.loot=true;profile.elimination=true;profile.teamSize=2;profile.aiSkill=0;
  profile.magazine=3;profile.damage=100;profile.reloadTime=0.1;profile.matchSeconds=100;editor.createWorld(profile);
  for(int i=0;i<2;++i){const auto item=editor.createObject("cube",Vec3{4,0,6});KIMIA_REQUIRE(editor.addEntityTag(item,"pickup_ammo"));}
  editor.choose(3);u32 enemy=0;
  for(u32 id:editor.squadIds())if(id!=kimia::kPrimaryCharacter){editor.setSquadPosition(id,Vec3{16,0.5,16});if(editor.squadTeam(id)==2U && !enemy)enemy=id;}
  editor.setPlayerPosition(Vec3{4,0.5,6});editor.setSquadPosition(enemy,Vec3{4,0.5,0});editor.setAimYaw(0);editor.update(0.01);
  KIMIA_REQUIRE(editor.lootInventory(kimia::kPrimaryCharacter).reserve==9U && editor.fire());
  editor.setPlayerPosition(Vec3{4,0.5,0});editor.update(0.01);
  KIMIA_REQUIRE(editor.lootDrops().at(enemy).contents.reserve==3U);
  KIMIA_REQUIRE(editor.reload());editor.update(0.2);
  KIMIA_REQUIRE(editor.lootInventory(kimia::kPrimaryCharacter).reserve==8U);
  editor.update(0.01);KIMIA_REQUIRE(editor.lootInventory(kimia::kPrimaryCharacter).reserve==9U);
  KIMIA_REQUIRE(editor.lootDrops().at(enemy).contents.reserve==2U);
  editor.backToMenu();editor.choose(3);KIMIA_REQUIRE(editor.lootDrops().empty());
}

KIMIA_TEST(battleground_drop_replays_the_same_inputs_to_the_same_state_hash) {
  WorldEditor a,b;createWorldFor(a,"battleground");auto profile=a.profile();
  profile.lootDrops=true;profile.loot=true;profile.armor=true;profile.elimination=true;profile.teamSize=2;
  profile.aiSkill=0;profile.damage=100;profile.matchSeconds=100;
  for(WorldEditor* editor:{&a,&b}){
    editor->createWorld(profile);editor->choose(3);u32 victim=0;
    for(u32 id:editor->squadIds())if(id!=kimia::kPrimaryCharacter){editor->setSquadPosition(id,Vec3{16,0.5,16});if(editor->squadTeam(id)==2U && !victim)victim=id;}
    editor->setPlayerPosition(Vec3{4,0.5,6});editor->setSquadPosition(victim,Vec3{4,0.5,0});editor->setAimYaw(0);
    KIMIA_REQUIRE(editor->fire());
  }
  KIMIA_REQUIRE(a.stateHash()==b.stateHash());
  a.setPlayerPosition(Vec3{4,0.5,0});b.setPlayerPosition(Vec3{4,0.5,0});a.update(0.01);b.update(0.01);
  KIMIA_REQUIRE(a.stateHash()==b.stateHash() && a.lootDrops().empty() && b.lootDrops().empty());
}

KIMIA_TEST(battleground_survival_prototype_enables_both_optional_features) {
  WorldEditor editor;std::string error;KIMIA_REQUIRE(editor.startPublished("Worlds/battleground_survival_prototype.kimia",error));
  KIMIA_REQUIRE(editor.armorMode() && editor.lootDropsMode() && editor.safeZoneActive());
  KIMIA_REQUIRE(editor.lootRemaining(editor.world().scene.find("Armor_South"))==50U);
}

KIMIA_TEST(battleground_hit_feedback_and_tracer_expire_respect_pause_and_restart) {
  WorldEditor editor;createWorldFor(editor,"battleground");auto profile=editor.profile();
  profile.armor=true;profile.loot=true;profile.elimination=true;profile.teamSize=1;profile.aiSkill=0;profile.matchSeconds=100;
  editor.createWorld(profile);const auto item=editor.createObject("cube",Vec3{4,0,0});KIMIA_REQUIRE(editor.addEntityTag(item,"pickup_armor"));
  editor.choose(3);u32 enemy=0;for(u32 id:editor.squadIds())if(editor.squadTeam(id)==2U)enemy=id;
  editor.setPlayerPosition(Vec3{4,0.5,6});editor.setSquadPosition(enemy,Vec3{4,0.5,0});editor.update(0.01);
  KIMIA_REQUIRE(!editor.shotTracerVisible());editor.setAimYaw(0);KIMIA_REQUIRE(editor.fire());
  KIMIA_REQUIRE(editor.shotTracerVisible() && editor.hitFeedback()==WorldEditor::HitFeedback::ArmorHit);
  editor.setPaused(true);editor.update(1.0);KIMIA_REQUIRE(editor.shotTracerVisible() && editor.hitFeedback()==WorldEditor::HitFeedback::ArmorHit);
  editor.setPaused(false);editor.update(0.2);KIMIA_REQUIRE(!editor.shotTracerVisible() && editor.hitFeedback()==WorldEditor::HitFeedback::ArmorHit);
  editor.update(0.6);KIMIA_REQUIRE(editor.hitFeedback()==WorldEditor::HitFeedback::None);
  KIMIA_REQUIRE(editor.fire());editor.backToMenu();editor.choose(3);
  KIMIA_REQUIRE(!editor.shotTracerVisible() && editor.hitFeedback()==WorldEditor::HitFeedback::None);
}

KIMIA_TEST(battleground_hit_feedback_distinguishes_elimination_and_misses) {
  WorldEditor editor;createWorldFor(editor,"battleground");auto profile=editor.profile();
  profile.loot=true;profile.elimination=true;profile.teamSize=2;profile.aiSkill=0;profile.damage=100;profile.matchSeconds=100;
  editor.createWorld(profile);editor.choose(3);u32 enemy=0;
  for(u32 id:editor.squadIds())if(id!=kimia::kPrimaryCharacter){editor.setSquadPosition(id,Vec3{16,0.5,16});if(editor.squadTeam(id)==2U && !enemy)enemy=id;}
  editor.setPlayerPosition(Vec3{4,0.5,6});editor.setSquadPosition(enemy,Vec3{4,0.5,0});editor.setAimYaw(0);
  KIMIA_REQUIRE(editor.fire() && editor.hitFeedback()==WorldEditor::HitFeedback::Elimination);
  KIMIA_REQUIRE(editor.statsLine().find("ELIMINATED")!=std::string::npos);
  editor.update(0.2);editor.setAimYaw(1.57);KIMIA_REQUIRE(editor.fire());
  KIMIA_REQUIRE(editor.hitFeedback()==WorldEditor::HitFeedback::None);
}
