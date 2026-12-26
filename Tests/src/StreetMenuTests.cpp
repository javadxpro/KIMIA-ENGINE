// World suite: the street league's game menu — the shell a player meets
// before the match: the cinematic title over map1H, the mode screen, the
// controls card, the pause menu, and every way back — plus the title modes'
// own rules (پنای ۱v۱ / گل‌رَش / تمرین آزاد / پنالتی), which enterPlay applies
// on top of the loaded profile and restores when the league is picked again.
#include <world_test_helpers.h>

#include <string>
#include <vector>

using namespace kimia::test::world;  // the shared World-suite helpers

namespace {

using kimia::WorldEditor;

constexpr const char* kGame = "Worlds/street_league.kimia";

}  // namespace

KIMIA_TEST(street_menu_the_title_opens_over_the_game) {
  WorldEditor editor;
  std::string error;
  KIMIA_REQUIRE(editor.startPublished(kGame, error));
  editor.showTitle();
  KIMIA_REQUIRE(std::string(editor.currentScreenName()) == "TITLE");
  KIMIA_REQUIRE(editor.menuCinematic());
  // The title names the game (its Persian name) and the selected mode.
  KIMIA_REQUIRE(kimia::test::contains(editor.menuTitle(), "لیگ خیابانی"));
  KIMIA_REQUIRE(kimia::test::contains(editor.menuTitle(), "مسابقهٔ ۵v۵"));
  const std::vector<std::string> options = editor.optionLabels();
  KIMIA_REQUIRE(options.size() == 4U);
  KIMIA_REQUIRE(kimia::test::contains(options[0], "شروع بازی"));
  KIMIA_REQUIRE(kimia::test::contains(options[1], "حالت بازی"));
  KIMIA_REQUIRE(kimia::test::contains(options[2], "کنترل‌ها"));
  KIMIA_REQUIRE(kimia::test::contains(options[3], "خروج"));
}

KIMIA_TEST(street_menu_navigation_walks_modes_and_controls_and_back) {
  WorldEditor editor;
  std::string error;
  KIMIA_REQUIRE(editor.startPublished(kGame, error));
  editor.showTitle();
  // «حالت بازی» → the five modes; picking گل‌رَش stores it and lands back.
  editor.choose(1);
  KIMIA_REQUIRE(std::string(editor.currentScreenName()) == "MODE");
  KIMIA_REQUIRE(editor.optionLabels().size() == 10U);  // 5 modes + 4 regions + back
  editor.choose(2);
  KIMIA_REQUIRE(std::string(editor.currentScreenName()) == "TITLE");
  KIMIA_REQUIRE(editor.menuMode() == 2);
  KIMIA_REQUIRE(kimia::test::contains(editor.menuModeName(editor.menuMode()), "گل‌رَش"));
  // The title shows the chosen mode now.
  KIMIA_REQUIRE(kimia::test::contains(editor.menuTitle(), "گل‌رَش"));
  // «کنترل‌ها» opens the card and comes back to the title.
  editor.choose(2);
  KIMIA_REQUIRE(std::string(editor.currentScreenName()) == "CONTROLS");
  KIMIA_REQUIRE(editor.menuCinematic());  // the card floats over the drifting scene
  editor.choose(0);
  KIMIA_REQUIRE(std::string(editor.currentScreenName()) == "TITLE");
}

KIMIA_TEST(street_menu_start_pause_and_resume_round_trip) {
  WorldEditor editor;
  std::string error;
  KIMIA_REQUIRE(editor.startPublished(kGame, error));
  editor.showTitle();
  // «شروع بازی» drops into the match; the cinematic is over.
  editor.choose(0);
  KIMIA_REQUIRE(editor.playing());
  KIMIA_REQUIRE(!editor.menuCinematic());
  // In play the menu button is «توقف»; it pauses, it does not quit.
  const std::vector<std::string> inPlay = editor.optionLabels();
  KIMIA_REQUIRE(inPlay.size() == 1U);
  KIMIA_REQUIRE(kimia::test::contains(inPlay[0], "توقف"));
  editor.choose(0);
  KIMIA_REQUIRE(std::string(editor.currentScreenName()) == "PAUSED");
  const std::vector<std::string> paused = editor.optionLabels();
  KIMIA_REQUIRE(paused.size() == 4U);
  KIMIA_REQUIRE(kimia::test::contains(paused[0], "ادامه"));
  KIMIA_REQUIRE(kimia::test::contains(paused[3], "منوی اصلی"));
  // «ادامه» returns to the match.
  editor.choose(0);
  KIMIA_REQUIRE(editor.playing());
  // Paused again — this time «منوی اصلی» walks home to the title.
  editor.choose(0);
  KIMIA_REQUIRE(std::string(editor.currentScreenName()) == "PAUSED");
  editor.choose(3);
  KIMIA_REQUIRE(std::string(editor.currentScreenName()) == "TITLE");
  KIMIA_REQUIRE(editor.menuCinematic());
}

KIMIA_TEST(street_menu_paused_controls_card_returns_to_the_pause) {
  WorldEditor editor;
  std::string error;
  KIMIA_REQUIRE(editor.startPublished(kGame, error));
  editor.showTitle();
  editor.choose(0);   // play
  editor.choose(0);   // pause
  KIMIA_REQUIRE(std::string(editor.currentScreenName()) == "PAUSED");
  editor.choose(2);   // «کنترل‌ها» from the pause menu
  KIMIA_REQUIRE(std::string(editor.currentScreenName()) == "CONTROLS");
  editor.choose(0);   // «بازگشت» — back to the pause, not to the title
  KIMIA_REQUIRE(std::string(editor.currentScreenName()) == "PAUSED");
}


// --- The title modes' rules --------------------------------------------------
// The menuModeName labels used to say «در حالِ ساخت»; these tests are why they
// no longer do: each mode changes how the match is laid out and how it ends.

namespace {

// A street-profile pitch with one goal on the -Z line (team 2's net), the
// same small stage the match tests score on.
void streetWithFarGoal(WorldEditor& editor) {
  createWorldFor(editor, "street");
  addGolfBall(editor, kimia::Vec3{0.0, 0.0, 0.0});
  exitPlace(editor);
  addGoal(editor, 1, kimia::Vec3{0.0, 0.0, -2.0});
  exitPlace(editor);
}

// Title -> «حالت بازی» -> pick the mode -> «شروع بازی».
void startTitleMode(WorldEditor& editor, kimia::i32 mode) {
  editor.showTitle();
  editor.choose(1);
  editor.choose(mode);
  editor.choose(0);
  KIMIA_REQUIRE(editor.playing());
}

// Scores on the far (-Z) net the way the match tests do: the opposition
// switched off, the human walks the ball into the mouth from behind it.
void scoreFarGoal(WorldEditor& editor) {
  editor.setAiSkill(0.0);
  editor.setBallPosition(kimia::Vec3{0.0, editor.world().ball.radius, 0.0});
  editor.setPlayerPosition(kimia::Vec3{0.0, 0.5, 0.6});
  editor.setMoveInput(0.0, -1.0);
  editor.update(0.0);  // kick it toward -Z
  bool scored = false;
  for (kimia::i32 i = 0; i < 600; ++i) {
    editor.update(1.0 / 60.0);
    if (editor.celebrating()) {
      scored = true;
      break;
    }
  }
  editor.setMoveInput(0.0, 0.0);
  KIMIA_REQUIRE(scored);
  KIMIA_REQUIRE(editor.teamScore(1U) >= 1U);
}

}  // namespace

KIMIA_TEST(street_modes_panna_duel_is_one_v_one_and_the_first_panna_wins) {
  WorldEditor editor;
  streetWithFarGoal(editor);
  startTitleMode(editor, 1);
  // The duel layout: just the human and one opponent, on a 2-minute clock.
  KIMIA_REQUIRE(editor.teamSize() == 1U);
  KIMIA_REQUIRE(editor.matchMode());
  KIMIA_REQUIRE(editor.squadCount() == 2U);
  KIMIA_REQUIRE(editor.world().profile.matchSeconds == 120.0);
  KIMIA_REQUIRE(kimia::test::contains(editor.menuTitle(), "پنای ۱v۱"));
  // Stage the nutmeg the way the panna tests do: the foe holds still, the
  // ball crosses its stance at leg height.
  editor.setAiSkill(0.0);
  kimia::u32 foe = 0U;
  for (const kimia::u32 id : editor.characterIds()) {
    if (id != editor.localCharacter()) foe = id;
  }
  KIMIA_REQUIRE(foe != 0U);
  const kimia::Vec3 at = editor.squadPosition(foe);
  editor.setPlayerPosition(kimia::Vec3{at.x - 1.5, 0.5, at.z + 0.9});
  editor.setBallPosition(kimia::Vec3{at.x - 1.2, editor.world().ball.radius, at.z + 0.6});
  editor.setMoveInput(1.0, 0.0);
  for (kimia::i32 i = 0; i < 40 && editor.playing(); ++i) editor.update(1.0 / 60.0);
  editor.setMoveInput(0.0, 0.0);
  KIMIA_REQUIRE(editor.pannaCount(1U) >= 1U);
  // One panna ends the duel on the spot.
  KIMIA_REQUIRE(std::string(editor.currentScreenName()) == "ROUNDEND");
  KIMIA_REQUIRE(editor.hudAnnounceText().find("PANNA!") == 0U);
}

KIMIA_TEST(street_modes_goal_rush_is_a_race_to_three_goals) {
  WorldEditor editor;
  streetWithFarGoal(editor);
  const kimia::u32 leagueSize = editor.teamSize();
  startTitleMode(editor, 2);
  KIMIA_REQUIRE(editor.teamSize() == leagueSize);  // full squads stay
  KIMIA_REQUIRE(editor.world().profile.matchSeconds == 120.0);
  editor.setAiSkill(0.0);
  scoreFarGoal(editor);
  editor.update(2.5);  // celebration ends in a kick-off, match alive
  KIMIA_REQUIRE(editor.playing());
  KIMIA_REQUIRE(editor.teamScore(1U) == 1U);
  scoreFarGoal(editor);
  editor.update(2.5);
  KIMIA_REQUIRE(editor.playing());
  KIMIA_REQUIRE(editor.teamScore(1U) == 2U);
  scoreFarGoal(editor);
  KIMIA_REQUIRE(editor.teamScore(1U) == 3U);
  editor.update(2.5);  // the third goal's celebration ends the rush
  KIMIA_REQUIRE(std::string(editor.currentScreenName()) == "ROUNDEND");
  KIMIA_REQUIRE(editor.matchWinner() == 1U);
}

KIMIA_TEST(street_modes_free_practice_never_runs_a_clock) {
  WorldEditor editor;
  streetWithFarGoal(editor);
  startTitleMode(editor, 3);
  // Solo kickabout: nobody to play against, no clock to run out.
  KIMIA_REQUIRE(editor.teamSize() == 0U);
  KIMIA_REQUIRE(!editor.matchMode());
  KIMIA_REQUIRE(editor.squadCount() == 1U);
  for (kimia::i32 i = 0; i < 10; ++i) editor.update(5.0);
  KIMIA_REQUIRE(editor.playing());
  KIMIA_REQUIRE(std::string(editor.currentScreenName()) == "PLAY");
}

KIMIA_TEST(street_modes_penalty_starts_on_the_spot_and_five_goals_end_it) {
  WorldEditor editor;
  streetWithFarGoal(editor);
  startTitleMode(editor, 4);
  KIMIA_REQUIRE(editor.teamSize() == 1U);
  KIMIA_REQUIRE(editor.squadCount() == 2U);  // shooter + the keeper-foe
  // The ball waits on the spot, 3 m in front of the far goal.
  const kimia::f64 radius = editor.world().ball.radius;
  const kimia::f64 spotZ = -(editor.world().halfLength() - 3.0);
  KIMIA_REQUIRE(kimia::test::near3(editor.ballPosition(), kimia::Vec3{0.0, radius, spotZ}, 1e-6));
  editor.setAiSkill(0.0);
  for (kimia::u32 goal = 1U; goal <= 5U; ++goal) {
    scoreFarGoal(editor);
    KIMIA_REQUIRE(editor.teamScore(1U) == goal);
    editor.update(2.5);
    if (goal < 5U) {
      KIMIA_REQUIRE(editor.playing());
      // The taker resets to the spot for the next kick.
      KIMIA_REQUIRE(kimia::test::near3(editor.ballPosition(), kimia::Vec3{0.0, radius, spotZ}, 1e-6));
    }
  }
  KIMIA_REQUIRE(std::string(editor.currentScreenName()) == "ROUNDEND");
  KIMIA_REQUIRE(editor.matchWinner() == 1U);
}

KIMIA_TEST(street_modes_picking_the_league_again_restores_the_profile) {
  WorldEditor editor;
  streetWithFarGoal(editor);
  const kimia::u32 leagueSize = editor.teamSize();
  const kimia::f64 leagueSeconds = editor.world().profile.matchSeconds;
  startTitleMode(editor, 1);
  KIMIA_REQUIRE(editor.teamSize() == 1U);
  // Pause -> back to the title -> the league match again.
  editor.choose(0);  // «توقف»
  editor.choose(3);  // «منوی اصلی»
  KIMIA_REQUIRE(std::string(editor.currentScreenName()) == "TITLE");
  startTitleMode(editor, 0);
  KIMIA_REQUIRE(editor.teamSize() == leagueSize);
  KIMIA_REQUIRE(editor.world().profile.matchSeconds == leagueSeconds);
}


// --- The districts (منطقه) ----------------------------------------------------
// Four real worlds behind the title's region list: the crossroads,
// the league's alley (the default), the little kids' square, and the
// Copacabana beach court. Picking one
// loads its world; the chosen mode's rules still land on top.

KIMIA_TEST(street_regions_the_alley_is_the_default_district) {
  WorldEditor editor;
  std::string error;
  KIMIA_REQUIRE(editor.startPublished(kGame, error));
  editor.showTitle();
  KIMIA_REQUIRE(editor.menuRegion() == 1);
  KIMIA_REQUIRE(kimia::test::contains(kimia::WorldEditor::menuRegionName(editor.menuRegion()), "کوچهٔ باریک"));
  KIMIA_REQUIRE(kimia::test::contains(editor.menuTitle(), "منطقه: کوچهٔ باریک"));
  editor.choose(1);  // «حالت بازی» — modes and regions on one screen
  KIMIA_REQUIRE(std::string(editor.currentScreenName()) == "MODE");
  const std::vector<std::string> options = editor.optionLabels();
  KIMIA_REQUIRE(kimia::test::contains(options[5], "چهارراه محله"));
  KIMIA_REQUIRE(kimia::test::contains(options[6], "کوچهٔ باریک"));
  KIMIA_REQUIRE(kimia::test::contains(options[7], "میدانچهٔ محله"));
}

KIMIA_TEST(street_regions_picking_the_crossroads_loads_and_plays_it) {
  WorldEditor editor;
  std::string error;
  KIMIA_REQUIRE(editor.startPublished(kGame, error));
  editor.showTitle();
  editor.choose(1);
  editor.choose(5);  // چهارراه محله
  KIMIA_REQUIRE(std::string(editor.currentScreenName()) == "TITLE");
  KIMIA_REQUIRE(editor.menuRegion() == 0);
  KIMIA_REQUIRE(editor.world().name == "KoocheAbuzar");
  KIMIA_REQUIRE(kimia::test::contains(editor.menuTitle(), "چهارراه محله"));
  editor.choose(0);  // «شروع بازی» on the crossroads pitch
  KIMIA_REQUIRE(editor.playing());
  KIMIA_REQUIRE(editor.matchMode());
  KIMIA_REQUIRE(editor.squadCount() > 1U);
}

KIMIA_TEST(street_regions_picking_the_square_loads_and_plays_it) {
  WorldEditor editor;
  std::string error;
  KIMIA_REQUIRE(editor.startPublished(kGame, error));
  editor.showTitle();
  editor.choose(1);
  editor.choose(7);  // میدانچهٔ محله
  KIMIA_REQUIRE(std::string(editor.currentScreenName()) == "TITLE");
  KIMIA_REQUIRE(editor.menuRegion() == 2);
  KIMIA_REQUIRE(editor.world().name == "StreetKids");
  editor.choose(0);
  KIMIA_REQUIRE(editor.playing());
}

KIMIA_TEST(street_regions_picking_brazil_loads_and_plays_it) {
  WorldEditor editor;
  std::string error;
  KIMIA_REQUIRE(editor.startPublished(kGame, error));
  editor.showTitle();
  editor.choose(1);
  editor.choose(8);  // ساحل برزیل
  KIMIA_REQUIRE(std::string(editor.currentScreenName()) == "TITLE");
  KIMIA_REQUIRE(editor.menuRegion() == 3);
  KIMIA_REQUIRE(editor.world().name == "BrazilStreet");
  KIMIA_REQUIRE(kimia::test::contains(editor.menuTitle(), "ساحل برزیل"));
  editor.choose(0);  // start on the beach court
  KIMIA_REQUIRE(editor.playing());
  KIMIA_REQUIRE(editor.squadCount() > 1U);
}

KIMIA_TEST(street_regions_a_mode_still_applies_after_a_region_switch) {
  WorldEditor editor;
  std::string error;
  KIMIA_REQUIRE(editor.startPublished(kGame, error));
  editor.showTitle();
  editor.choose(1);
  editor.choose(5);  // چهارراه محله
  editor.choose(1);
  editor.choose(1);  // پنای ۱v۱
  editor.choose(0);  // start
  KIMIA_REQUIRE(editor.playing());
  KIMIA_REQUIRE(editor.teamSize() == 1U);  // the duel lands on the new pitch
  KIMIA_REQUIRE(editor.squadCount() == 2U);
  KIMIA_REQUIRE(kimia::test::contains(editor.menuTitle(), "چهارراه محله"));
  KIMIA_REQUIRE(kimia::test::contains(editor.menuTitle(), "پنای ۱v۱"));
}
