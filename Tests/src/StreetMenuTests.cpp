// World suite: the street league's game menu — the shell a player meets
// before the match: the cinematic title over map1H, the mode screen, the
// controls card, the pause menu, and every way back. The rules of the modes
// themselves come in their own milestone; this file guards the shell.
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
  KIMIA_REQUIRE(editor.optionLabels().size() == 6U);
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

