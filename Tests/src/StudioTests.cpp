#include <kimia/Architecture.h>
#include <kimia/AssetPipeline.h>
#include <kimia/Hud.h>
#include <kimia/Input.h>
#include <kimia/Library.h>
#include <kimia/RenderSceneBuilder.h>
#include <kimia/Studio.h>
#include <kimia/WorldIO.h>
#include <kimia_test.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <string>

namespace {

using kimia::test::near;

using kimia::Vec3;
using kimia::WorldEditor;
using kimia::i32;
using kimia::usize;

using Params = std::map<std::string, std::string>;

std::string ask(WorldEditor& editor, const std::string& path, const Params& params = Params{}) {
  return kimia::studio::handleApi(editor, path, params);
}

bool has(const std::string& haystack, const std::string& needle) {
  return haystack.find(needle) != std::string::npos;
}

void streetWorld(WorldEditor& editor) {
  // Reach «street» by name rather than through the «which game?» screen,
  // so this suite does not depend on the menu's order.
  for (usize i = 0; i < editor.profileCount(); ++i) {
    if (editor.profileAt(i).name == "street") {
      editor.createWorld(editor.profileAt(i));
      return;
    }
  }
}

}  // namespace

// --- Stage 32: the Workbench API ---

KIMIA_TEST(studio_rack_lists_the_world_and_survives_having_none) {
  WorldEditor editor;
  // No world open yet: the Bench must show an empty rack rather than fail.
  const std::string empty = ask(editor, "/api/rack");
  KIMIA_REQUIRE(has(empty, "\"ok\":true"));
  KIMIA_REQUIRE(has(empty, "\"world\":null"));

  streetWorld(editor);
  const std::string rack = ask(editor, "/api/rack");
  KIMIA_REQUIRE(has(rack, "\"ok\":true"));
  KIMIA_REQUIRE(has(rack, "\"game\":\"street\""));
  KIMIA_REQUIRE(has(rack, "\"name\":\"Ground\""));
}

KIMIA_TEST(studio_brings_a_model_in_and_reports_its_dossier) {
  WorldEditor editor;
  streetWorld(editor);

  const std::string brought =
      ask(editor, "/api/bring-in", {{"file", "Tests/assets/spider.obj"}, {"size", "2"}});
  KIMIA_REQUIRE(has(brought, "\"ok\":true"));
  KIMIA_REQUIRE(has(brought, "\"name\":\"Model_1\""));

  const std::string sheet = ask(editor, "/api/dossier", {{"name", "Model_1"}});
  KIMIA_REQUIRE(has(sheet, "\"mesh\":\"Tests/assets/spider.obj\""));
  // The Dossier reports the MEASURED size, not the raw scale multiplier:
  // after bring-in auto-fits a file, a scale of 3 would mean three times
  // the original, which tells the user nothing.
  KIMIA_REQUIRE(has(sheet, "\"span\":2.0"));
  // Nothing bolted on yet.
  KIMIA_REQUIRE(has(sheet, "\"body\":null"));
  KIMIA_REQUIRE(has(sheet, "\"motions\":[]"));
  KIMIA_REQUIRE(has(sheet, "\"noises\":[]"));

  // A file that is not there is refused with a reason, not a crash.
  const std::string missing = ask(editor, "/api/bring-in", {{"file", "Tests/assets/nope.obj"}});
  KIMIA_REQUIRE(has(missing, "\"ok\":false"));
  KIMIA_REQUIRE(has(missing, "\"error\""));
}

KIMIA_TEST(studio_bolts_a_body_on_and_the_physics_world_changes) {
  // The Bench is only worth having if pressing a button changes the actual
  // simulation, not just a data field.
  WorldEditor editor;
  streetWorld(editor);
  ask(editor, "/api/bring-in", {{"file", "Tests/assets/spider.obj"}, {"size", "1"}});
  const usize boxes = editor.physicsBoxCount();

  const std::string fitted =
      ask(editor, "/api/fit-body", {{"name", "Model_1"}, {"kind", "static"}, {"mass", "2"}});
  KIMIA_REQUIRE(has(fitted, "\"ok\":true"));
  KIMIA_REQUIRE(editor.physicsBoxCount() == boxes + 1U);
  KIMIA_REQUIRE(has(ask(editor, "/api/dossier", {{"name", "Model_1"}}), "\"kind\":\"static\""));

  // Switching it to dynamic moves it between the two physics lists.
  const usize dynamics = editor.physicsDynamicCount();
  ask(editor, "/api/fit-body", {{"name", "Model_1"}, {"kind", "dynamic"}});
  KIMIA_REQUIRE(editor.physicsBoxCount() == boxes);
  KIMIA_REQUIRE(editor.physicsDynamicCount() == dynamics + 1U);

  // And taking it off removes the solid again.
  KIMIA_REQUIRE(has(ask(editor, "/api/fit-body", {{"name", "Model_1"}, {"kind", "off"}}), "\"ok\":true"));
  KIMIA_REQUIRE(editor.physicsDynamicCount() == dynamics);
}

KIMIA_TEST(studio_labels_address_a_group) {
  WorldEditor editor;
  streetWorld(editor);
  ask(editor, "/api/bring-in", {{"file", "Tests/assets/spider.obj"}});
  ask(editor, "/api/bring-in", {{"file", "Tests/assets/spider.obj"}});

  ask(editor, "/api/label", {{"name", "Model_1"}, {"label", "enemy"}});
  ask(editor, "/api/label", {{"name", "Model_2"}, {"label", "enemy"}});
  ask(editor, "/api/label", {{"name", "Model_1"}, {"label", "breakable"}});

  const std::string enemies = ask(editor, "/api/labelled", {{"label", "enemy"}});
  KIMIA_REQUIRE(has(enemies, "Model_1"));
  KIMIA_REQUIRE(has(enemies, "Model_2"));
  const std::string breakable = ask(editor, "/api/labelled", {{"label", "breakable"}});
  KIMIA_REQUIRE(has(breakable, "Model_1"));
  KIMIA_REQUIRE(!has(breakable, "Model_2"));

  // The rack advertises every label in the world, for the Bench's list.
  KIMIA_REQUIRE(has(ask(editor, "/api/rack"), "\"labels\":[\"breakable\",\"enemy\"]"));

  ask(editor, "/api/unlabel", {{"name", "Model_1"}, {"label", "enemy"}});
  KIMIA_REQUIRE(!has(ask(editor, "/api/labelled", {{"label", "enemy"}}), "Model_1"));
}

KIMIA_TEST(studio_wires_a_motion_to_a_button_and_pulling_it_fires) {
  // The whole point: connect a clip to a button from the Bench, with no
  // code, and prove it fires.
  WorldEditor editor;
  streetWorld(editor);
  ask(editor, "/api/bring-in", {{"file", "Tests/assets/spider.obj"}});

  KIMIA_REQUIRE(has(ask(editor, "/api/wire-motion", {{"name", "Model_1"}, {"clip", "Bend"}, {"wiring", "k"}}),
                    "\"ok\":true"));
  KIMIA_REQUIRE(has(ask(editor, "/api/wire-noise", {{"name", "Model_1"}, {"sound", "kick"}, {"wiring", "k"}}),
                    "\"ok\":true"));

  // Pulling a wire nothing is on does nothing.
  KIMIA_REQUIRE(has(ask(editor, "/api/pull", {{"wiring", "zzz"}}), "\"fired\":0"));
  // Pulling the real one fires both fittings and reports what happened.
  const std::string pulled = ask(editor, "/api/pull", {{"wiring", "k"}});
  KIMIA_REQUIRE(has(pulled, "\"fired\":2"));
  KIMIA_REQUIRE(has(pulled, "Model_1:Bend"));
  KIMIA_REQUIRE(has(pulled, "\"sounds\":[\"kick\"]"));

  // A half-filled form is refused rather than saved broken.
  KIMIA_REQUIRE(
      has(ask(editor, "/api/wire-motion", {{"name", "Model_1"}, {"clip", "Bend"}}), "\"ok\":false"));
  KIMIA_REQUIRE(has(ask(editor, "/api/wire-noise", {{"name", "Model_1"}, {"wiring", "k"}}), "\"ok\":false"));

  // Clearing takes the wiring back off.
  KIMIA_REQUIRE(has(ask(editor, "/api/unwire", {{"name", "Model_1"}, {"what", "motions"}}), "\"ok\":true"));
  KIMIA_REQUIRE(has(ask(editor, "/api/dossier", {{"name", "Model_1"}}), "\"motions\":[]"));
}

KIMIA_TEST(studio_places_paints_and_scraps) {
  WorldEditor editor;
  streetWorld(editor);
  ask(editor, "/api/bring-in", {{"file", "Tests/assets/spider.obj"}});

  ask(editor, "/api/place",
      {{"name", "Model_1"}, {"px", "1.5"}, {"py", "0"}, {"pz", "-2"}, {"sx", "2"}, {"sy", "2"}, {"sz", "2"}});
  const std::string moved = ask(editor, "/api/dossier", {{"name", "Model_1"}});
  KIMIA_REQUIRE(has(moved, "\"position\":[1.500000,0.000000,-2.000000]"));
  KIMIA_REQUIRE(has(moved, "\"scale\":[2.000000,2.000000,2.000000]"));

  ask(editor, "/api/paint", {{"name", "Model_1"}, {"r", "0.25"}, {"g", "0.5"}, {"b", "0.75"}});
  KIMIA_REQUIRE(
      has(ask(editor, "/api/dossier", {{"name", "Model_1"}}), "\"color\":[0.250000,0.500000,0.750000]"));

  KIMIA_REQUIRE(has(ask(editor, "/api/scrap", {{"name", "Model_1"}}), "\"ok\":true"));
  KIMIA_REQUIRE(has(ask(editor, "/api/dossier", {{"name", "Model_1"}}), "\"ok\":false"));
}

KIMIA_TEST(studio_refuses_nonsense_without_falling_over) {
  // A stale page must never be able to wedge the engine.
  WorldEditor editor;
  streetWorld(editor);
  KIMIA_REQUIRE(has(ask(editor, "/api/nonsense"), "\"ok\":false"));
  KIMIA_REQUIRE(has(ask(editor, "/api/dossier", {{"name", "ghost"}}), "\"ok\":false"));
  KIMIA_REQUIRE(has(ask(editor, "/api/place", {{"name", "ghost"}}), "\"ok\":false"));
  KIMIA_REQUIRE(has(ask(editor, "/api/label", {{"name", "ghost"}, {"label", "x"}}), "\"ok\":false"));
  KIMIA_REQUIRE(has(ask(editor, "/api/scrap", {{"name", "ghost"}}), "\"ok\":false"));
  KIMIA_REQUIRE(has(ask(editor, "/api/unwire", {{"name", "Ground"}, {"what", "wat"}}), "\"ok\":false"));
  // Missing parameters fall back instead of throwing.
  KIMIA_REQUIRE(has(ask(editor, "/api/labelled"), "\"ok\":true"));
  KIMIA_REQUIRE(has(ask(editor, "/api/pull"), "\"fired\":0"));
  // A junk number is ignored rather than parsed into nonsense.
  ask(editor, "/api/bring-in", {{"file", "Tests/assets/spider.obj"}});
  KIMIA_REQUIRE(has(ask(editor, "/api/place", {{"name", "Model_1"}, {"px", "abc"}}), "\"ok\":true"));
}

KIMIA_TEST(studio_json_escapes_text_so_the_page_cannot_break) {
  // World titles are Persian and object names come from files, so the JSON
  // has to survive quotes and backslashes.
  WorldEditor editor;
  streetWorld(editor);
  const std::string rack = ask(editor, "/api/rack");
  // Balanced braces is a cheap proof the document is well formed.
  i32 depth = 0;
  for (const char c : rack) {
    if (c == '{') ++depth;
    if (c == '}') --depth;
    KIMIA_REQUIRE(depth >= 0);
  }
  KIMIA_REQUIRE(depth == 0);
  KIMIA_REQUIRE(has(rack, "\"ok\":true"));
}

KIMIA_TEST(studio_bench_page_is_the_embedded_html_file) {
  // The editor page is authored as Engine/World/web/editor.html and turned
  // into a byte array by cmake/EmbedFile.cmake at build time. What the
  // server sends must be that file, byte for byte — otherwise an edit to
  // the HTML silently never reaches the binary.
  std::ifstream file(std::string(KIMIA_SOURCE_DIR) + "/Engine/World/web/editor.html", std::ios::binary);
  KIMIA_REQUIRE(static_cast<bool>(file));
  const std::string authored((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  KIMIA_REQUIRE(!authored.empty());
  KIMIA_REQUIRE(kimia::studio::benchPage() == authored);
}

KIMIA_TEST(studio_bench_page_is_self_contained) {
  // It has to work offline on a phone: no CDN, no external stylesheet, no
  // font download.
  const std::string page = kimia::studio::benchPage();
  KIMIA_REQUIRE(page.size() > 4000U);
  KIMIA_REQUIRE(has(page, "<!doctype html>"));
  KIMIA_REQUIRE(has(page, "KIMIA"));
  KIMIA_REQUIRE(!has(page, "http://"));
  KIMIA_REQUIRE(!has(page, "https://"));
  KIMIA_REQUIRE(!has(page, "<link"));
  KIMIA_REQUIRE(!has(page, "<script src"));
  // It talks to the API this file implements.
  KIMIA_REQUIRE(has(page, "/api/"));
  KIMIA_REQUIRE(has(page, "frame.jpg"));
}

// --- Stage 34: an imported model keeps its texture ---

KIMIA_TEST(studio_imported_model_reports_its_texture) {
  // The whole chain: a .obj that names a .mtl that names a .png. The
  // importer has always resolved that path; until this stage nothing
  // loaded the image, so every model rendered as a flat colour.
  std::string error;
  auto asset = kimia::assets::loadMeshAsset("Tests/assets/crate.obj", error);
  KIMIA_REQUIRE(asset.has_value());
  KIMIA_REQUIRE(!asset->materials.empty());

  std::string skin;
  for (const kimia::MaterialData& material : asset->materials) {
    if (!material.texturePath.empty()) skin = material.texturePath;
  }
  KIMIA_REQUIRE(!skin.empty());
  KIMIA_REQUIRE(skin.find("crate_skin.png") != std::string::npos);

  // And the image at that path really loads, with real pixels in it.
  auto image = kimia::assets::loadImage(skin, error);
  KIMIA_REQUIRE(image.has_value());
  KIMIA_REQUIRE(image->width == 32);
  KIMIA_REQUIRE(image->height == 32);
  KIMIA_REQUIRE(image->channels >= 3);

  // The mesh carries UVs, without which a texture cannot be applied.
  KIMIA_REQUIRE(!asset->mesh.uvs.empty());
  KIMIA_REQUIRE(asset->mesh.uvs.size() == asset->mesh.positions.size());
}

// --- Stage 35: a character's own bones ---

KIMIA_TEST(studio_fits_a_default_frame_you_can_then_edit) {
  // The player asked to place the bones themselves. The default frame is a
  // STARTING POINT to drag, not something to accept: it comes back as real
  // editable coordinates rather than hiding inside the engine.
  WorldEditor editor;
  streetWorld(editor);
  ask(editor, "/api/bring-in", {{"file", "Tests/assets/crate.obj"}, {"size", "1"}});

  KIMIA_REQUIRE(has(ask(editor, "/api/dossier", {{"name", "Model_1"}}), "\"bones\":[]"));
  KIMIA_REQUIRE(
      has(ask(editor, "/api/default-rig", {{"name", "Model_1"}, {"height", "1.7"}}), "\"ok\":true"));

  const std::string sheet = ask(editor, "/api/dossier", {{"name", "Model_1"}});
  KIMIA_REQUIRE(has(sheet, "\"name\":\"LeftLeg\""));
  KIMIA_REQUIRE(has(sheet, "\"name\":\"Head\""));
  // Each bone says where it runs from and to, and how it swings.
  KIMIA_REQUIRE(has(sheet, "\"from\":"));
  KIMIA_REQUIRE(has(sheet, "\"swing\":"));
  // A foot hangs off a leg: the parent chain is real, not decoration.
  KIMIA_REQUIRE(has(sheet, "\"parent\":\"LeftLeg\""));

  const kimia::EntityData* model = editor.entity("Model_1");
  KIMIA_REQUIRE(model != nullptr);
  KIMIA_REQUIRE(model->rig.size() == 11U);
}

KIMIA_TEST(studio_setting_a_bone_moves_it_rather_than_duplicating_it) {
  WorldEditor editor;
  streetWorld(editor);
  ask(editor, "/api/bring-in", {{"file", "Tests/assets/crate.obj"}, {"size", "1"}});
  ask(editor, "/api/default-rig", {{"name", "Model_1"}, {"height", "1.7"}});
  const kimia::usize before = editor.entity("Model_1")->rig.size();

  // Dragging a bone in the Bench calls this repeatedly with one name.
  ask(editor, "/api/set-bone",
      {{"name", "Model_1"},
       {"bone", "LeftLeg"},
       {"parent", ""},
       {"fx", "0"},
       {"fy", "0.9"},
       {"fz", "0"},
       {"tx", "0.2"},
       {"ty", "0.3"},
       {"tz", "0"},
       {"thickness", "0.1"},
       {"swing", "1.4"}});
  KIMIA_REQUIRE(editor.entity("Model_1")->rig.size() == before);

  bool found = false;
  for (const kimia::RigBone& bone : editor.entity("Model_1")->rig) {
    if (bone.name != "LeftLeg") continue;
    found = true;
    KIMIA_REQUIRE(near(bone.to.x, 0.2));
    KIMIA_REQUIRE(near(bone.to.y, 0.3));
    KIMIA_REQUIRE(near(bone.swing, 1.4));
  }
  KIMIA_REQUIRE(found);

  // A brand new name really is a new bone: characters are not limited to
  // the default frame's parts.
  ask(editor, "/api/set-bone",
      {{"name", "Model_1"},
       {"bone", "Tail"},
       {"parent", "Torso"},
       {"fx", "0"},
       {"fy", "0.9"},
       {"fz", "0"},
       {"tx", "0"},
       {"ty", "0.7"},
       {"tz", "-0.5"},
       {"thickness", "0.05"},
       {"swing", "0.4"}});
  KIMIA_REQUIRE(editor.entity("Model_1")->rig.size() == before + 1U);

  // A bone with no name is refused rather than saved unusable.
  KIMIA_REQUIRE(has(ask(editor, "/api/set-bone", {{"name", "Model_1"}, {"bone", ""}}), "\"ok\":false"));
}

KIMIA_TEST(studio_dropping_a_bone_orphans_its_children_rather_than_losing_them) {
  WorldEditor editor;
  streetWorld(editor);
  ask(editor, "/api/bring-in", {{"file", "Tests/assets/crate.obj"}, {"size", "1"}});
  ask(editor, "/api/default-rig", {{"name", "Model_1"}, {"height", "1.7"}});

  KIMIA_REQUIRE(
      has(ask(editor, "/api/drop-bone", {{"name", "Model_1"}, {"bone", "LeftLeg"}}), "\"ok\":true"));
  // The foot that hung off it is still there, now standing on its own,
  // because silently deleting somebody's work would be worse.
  bool footSurvived = false;
  for (const kimia::RigBone& bone : editor.entity("Model_1")->rig) {
    if (bone.name != "LeftFoot") continue;
    footSurvived = true;
    KIMIA_REQUIRE(bone.parent.empty());
  }
  KIMIA_REQUIRE(footSurvived);

  KIMIA_REQUIRE(has(ask(editor, "/api/drop-bone", {{"name", "Model_1"}, {"bone", "Nope"}}), "\"ok\":false"));
  KIMIA_REQUIRE(has(ask(editor, "/api/clear-rig", {{"name", "Model_1"}}), "\"ok\":true"));
  KIMIA_REQUIRE(editor.entity("Model_1")->rig.empty());
}

KIMIA_TEST(studio_custom_bones_survive_a_save_and_load) {
  WorldEditor editor;
  streetWorld(editor);
  ask(editor, "/api/bring-in", {{"file", "Tests/assets/crate.obj"}, {"size", "1"}});
  ask(editor, "/api/default-rig", {{"name", "Model_1"}, {"height", "1.7"}});
  ask(editor, "/api/set-bone",
      {{"name", "Model_1"},
       {"bone", "Tail"},
       {"parent", "Torso"},
       {"fx", "0.1"},
       {"fy", "0.9"},
       {"fz", "0.2"},
       {"tx", "0.3"},
       {"ty", "0.7"},
       {"tz", "-0.5"},
       {"thickness", "0.06"},
       {"swing", "0.4"}});

  std::string text;
  KIMIA_REQUIRE(kimia::WorldIO::save(editor.world(), text));
  kimia::WorldData reloaded;
  std::string error;
  KIMIA_REQUIRE(kimia::WorldIO::load(text, reloaded, error));

  const kimia::EntityData* back = reloaded.scene.get(reloaded.scene.find("Model_1"));
  KIMIA_REQUIRE(back != nullptr);
  KIMIA_REQUIRE(back->rig.size() == 12U);
  bool tail = false;
  for (const kimia::RigBone& bone : back->rig) {
    if (bone.name != "Tail") continue;
    tail = true;
    KIMIA_REQUIRE(bone.parent == "Torso");
    KIMIA_REQUIRE(near(bone.from.x, 0.1));
    KIMIA_REQUIRE(near(bone.to.z, -0.5));
    KIMIA_REQUIRE(near(bone.thickness, 0.06));
    KIMIA_REQUIRE(near(bone.swing, 0.4));
  }
  KIMIA_REQUIRE(tail);

  // A world with no custom bones still saves exactly as before.
  WorldEditor plain;
  streetWorld(plain);
  std::string plainText;
  kimia::WorldIO::save(plain.world(), plainText);
  KIMIA_REQUIRE(plainText.find(" bone ") == std::string::npos);
}

// --- Visual logic through the Workbench: a game with no code ---

KIMIA_TEST(studio_builds_a_whole_game_out_of_rules) {
  // The point of the whole feature: a person makes a working game by
  // filling in forms, and never writes a line of C++.
  WorldEditor editor;
  streetWorld(editor);

  // WHEN start DO set score 0
  KIMIA_REQUIRE(
      has(ask(editor, "/api/add-rule", {{"rulename", "setup"}, {"trigger", "start"}}), "\"index\":0"));
  ask(editor, "/api/add-action", {{"index", "0"}, {"act", "set"}, {"target", "score"}, {"number", "0"}});

  // WHEN key space DO add score 1
  ask(editor, "/api/add-rule", {{"rulename", "score"}, {"trigger", "key"}, {"subject", "space"}});
  ask(editor, "/api/add-action", {{"index", "1"}, {"act", "add"}, {"target", "score"}, {"number", "1"}});

  // WHEN every-frame IF score >= 3 DO message, end-game
  ask(editor, "/api/add-rule", {{"rulename", "win"}, {"trigger", "every-frame"}});
  ask(editor, "/api/add-condition",
      {{"index", "2"}, {"variable", "score"}, {"compare", ">="}, {"number", "3"}});
  ask(editor, "/api/add-action", {{"index", "2"}, {"act", "message"}, {"text", "YOU WIN"}});
  ask(editor, "/api/add-action", {{"index", "2"}, {"act", "end-game"}, {"number", "1"}});

  // The rule list reads back as sentences, which is what the user sees.
  const std::string rules = ask(editor, "/api/rules");
  KIMIA_REQUIRE(has(rules, "WHEN start  DO set score 0"));
  KIMIA_REQUIRE(has(rules, "WHEN key space  DO add score 1"));
  KIMIA_REQUIRE(has(rules, "IF score >= 3"));

  // Now PLAY it. Nothing below touches the rules: it is the engine
  // running the game the user built.
  editor.choose(3);
  editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.logic().numberOf("score") == 0.0);  // the start rule ran

  for (i32 press = 0; press < 3; ++press) {
    editor.setLogicKeys({"space"}, {});
    editor.update(1.0 / 60.0);
  }
  KIMIA_REQUIRE(editor.logic().numberOf("score") == 3.0);
  KIMIA_REQUIRE(editor.logicFinished());
  KIMIA_REQUIRE(editor.logicWon());
  KIMIA_REQUIRE(editor.logicMessage() == "YOU WIN");

  // And the message reaches the HUD, or winning is invisible.
  bool onScreen = false;
  for (const std::string& line : editor.hudLines()) {
    if (line == "YOU WIN") onScreen = true;
  }
  KIMIA_REQUIRE(onScreen);
}

KIMIA_TEST(studio_a_pressed_key_lasts_one_frame_only) {
  // Held-down keys would otherwise count once per frame and a "press to
  // score" rule would rack up hundreds of points from one tap.
  WorldEditor editor;
  streetWorld(editor);
  ask(editor, "/api/add-rule", {{"rulename", "tap"}, {"trigger", "key"}, {"subject", "space"}});
  ask(editor, "/api/add-action", {{"index", "0"}, {"act", "add"}, {"target", "taps"}, {"number", "1"}});
  editor.choose(3);

  editor.setLogicKeys({"space"}, {});
  editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.logic().numberOf("taps") == 1.0);
  // Ten more frames with nobody telling it about a new press.
  for (i32 f = 0; f < 10; ++f) editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.logic().numberOf("taps") == 1.0);
}

KIMIA_TEST(studio_rules_can_be_reordered_disabled_and_dropped) {
  // Order decides which rule wins when two disagree, so the user has to
  // be able to control it.
  WorldEditor editor;
  streetWorld(editor);
  ask(editor, "/api/add-rule", {{"rulename", "first"}, {"trigger", "start"}});
  ask(editor, "/api/add-rule", {{"rulename", "second"}, {"trigger", "start"}});
  KIMIA_REQUIRE(editor.logic().rules[0].name == "first");

  KIMIA_REQUIRE(has(ask(editor, "/api/move-rule", {{"index", "1"}, {"dir", "up"}}), "\"ok\":true"));
  KIMIA_REQUIRE(editor.logic().rules[0].name == "second");
  // The top rule cannot move up, and the bottom one cannot move down.
  KIMIA_REQUIRE(has(ask(editor, "/api/move-rule", {{"index", "0"}, {"dir", "up"}}), "\"ok\":false"));
  KIMIA_REQUIRE(has(ask(editor, "/api/move-rule", {{"index", "1"}, {"dir", "down"}}), "\"ok\":false"));

  // A disabled rule stays in the list but does nothing.
  ask(editor, "/api/add-action", {{"index", "0"}, {"act", "add"}, {"target", "n"}, {"number", "1"}});
  ask(editor, "/api/toggle-rule", {{"index", "0"}, {"on", "0"}});
  KIMIA_REQUIRE(!editor.logic().rules[0].enabled);
  editor.choose(3);
  editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.logic().numberOf("n") == 0.0);

  KIMIA_REQUIRE(has(ask(editor, "/api/drop-rule", {{"index", "0"}}), "\"ok\":true"));
  KIMIA_REQUIRE(editor.logic().rules.size() == 1U);
  KIMIA_REQUIRE(has(ask(editor, "/api/drop-rule", {{"index", "9"}}), "\"ok\":false"));
}

KIMIA_TEST(studio_rules_survive_a_save_and_load) {
  // A game the user built has to still be there next time.
  WorldEditor editor;
  streetWorld(editor);
  ask(editor, "/api/add-rule", {{"rulename", "on goal"}, {"trigger", "event"}, {"subject", "goal"}});
  ask(editor, "/api/add-condition",
      {{"index", "0"}, {"variable", "lives"}, {"compare", ">"}, {"number", "0"}});
  ask(editor, "/api/add-action", {{"index", "0"}, {"act", "add"}, {"target", "score"}, {"number", "10"}});
  ask(editor, "/api/set-var", {{"variable", "lives"}, {"number", "3"}});

  std::string text;
  KIMIA_REQUIRE(kimia::WorldIO::save(editor.world(), text));
  kimia::WorldData reloaded;
  std::string error;
  KIMIA_REQUIRE(kimia::WorldIO::load(text, reloaded, error));

  KIMIA_REQUIRE(reloaded.logic.rules.size() == 1U);
  const kimia::Rule& rule = reloaded.logic.rules[0];
  KIMIA_REQUIRE(rule.name == "on goal");
  KIMIA_REQUIRE(rule.trigger == kimia::Trigger::Event);
  KIMIA_REQUIRE(rule.subject == "goal");
  KIMIA_REQUIRE(rule.conditions.size() == 1U);
  KIMIA_REQUIRE(rule.conditions[0].variable == "lives");
  KIMIA_REQUIRE(rule.conditions[0].compare == kimia::Compare::Greater);
  KIMIA_REQUIRE(rule.actions.size() == 1U);
  KIMIA_REQUIRE(rule.actions[0].act == kimia::Act::AddVariable);
  KIMIA_REQUIRE(near(rule.actions[0].number, 10.0));
  KIMIA_REQUIRE(near(reloaded.logic.numberOf("lives"), 3.0));

  // A world with no rules still saves exactly as it always did.
  WorldEditor plain;
  streetWorld(plain);
  std::string plainText;
  kimia::WorldIO::save(plain.world(), plainText);
  KIMIA_REQUIRE(plainText.find("# rule ") == std::string::npos);
  KIMIA_REQUIRE(plainText.find("# var ") == std::string::npos);
}

KIMIA_TEST(studio_rule_forms_refuse_nonsense) {
  WorldEditor editor;
  streetWorld(editor);
  // Adding to a rule that does not exist.
  KIMIA_REQUIRE(has(ask(editor, "/api/add-action", {{"index", "5"}, {"act", "add"}}), "\"ok\":false"));
  KIMIA_REQUIRE(has(ask(editor, "/api/add-condition", {{"index", "5"}, {"variable", "x"}}), "\"ok\":false"));
  // A condition with no variable to test.
  ask(editor, "/api/add-rule", {{"rulename", "r"}, {"trigger", "start"}});
  KIMIA_REQUIRE(has(ask(editor, "/api/add-condition", {{"index", "0"}}), "\"ok\":false"));
  // A variable with no name.
  KIMIA_REQUIRE(has(ask(editor, "/api/set-var", {{"number", "1"}}), "\"ok\":false"));
  KIMIA_REQUIRE(has(ask(editor, "/api/drop-var", {{"variable", "ghost"}}), "\"ok\":false"));
  // An unknown trigger falls back rather than being refused, so a newer
  // save opened in an older build still loads.
  KIMIA_REQUIRE(has(ask(editor, "/api/add-rule", {{"rulename", "odd"}, {"trigger", "wat"}}), "\"ok\":true"));
}

// --- Blueprints and stages: the parts a real game is built from ---

KIMIA_TEST(studio_keeps_a_blueprint_with_everything_set_up) {
  // The point of a blueprint: set an object up ONCE, then stamp it twenty
  // times without twenty rounds of the same form-filling.
  WorldEditor editor;
  streetWorld(editor);
  ask(editor, "/api/bring-in", {{"file", "Tests/assets/crate.obj"}, {"size", "1"}});
  ask(editor, "/api/fit-body", {{"name", "Model_1"}, {"kind", "dynamic"}, {"mass", "3"}});
  ask(editor, "/api/label", {{"name", "Model_1"}, {"label", "enemy"}});
  ask(editor, "/api/wire-noise", {{"name", "Model_1"}, {"sound", "kick"}, {"wiring", "k"}});

  KIMIA_REQUIRE(has(ask(editor, "/api/keep", {{"name", "Model_1"}, {"as", "Barrel"}}), "\"ok\":true"));
  KIMIA_REQUIRE(has(ask(editor, "/api/library"), "\"blueprints\":[\"Barrel\"]"));

  // Stamping brings the WHOLE object, not just its shape.
  const std::string stamped = ask(editor, "/api/stamp", {{"blueprint", "Barrel"}, {"x", "4"}, {"z", "2"}});
  KIMIA_REQUIRE(has(stamped, "\"ok\":true"));
  const kimia::EntityData* copy = editor.entity("Barrel");
  KIMIA_REQUIRE(copy != nullptr);
  KIMIA_REQUIRE(copy->meshFile == "Tests/assets/crate.obj");
  KIMIA_REQUIRE(copy->body.has_value());
  KIMIA_REQUIRE(copy->body->kind == kimia::BodyKind::Dynamic);
  KIMIA_REQUIRE(near(copy->body->mass, 3.0));
  KIMIA_REQUIRE(copy->hasTag("enemy"));
  KIMIA_REQUIRE(copy->sounds.size() == 1U);
  KIMIA_REQUIRE(near(copy->transform.position.x, 4.0));

  // And it is SOLID immediately, not after a reload.
  const kimia::usize dynamics = editor.physicsDynamicCount();
  ask(editor, "/api/stamp", {{"blueprint", "Barrel"}, {"x", "-4"}});
  KIMIA_REQUIRE(editor.physicsDynamicCount() == dynamics + 1U);
}

KIMIA_TEST(studio_two_stamps_are_two_objects) {
  // Two copies must be two things the rules can tell apart, or a rule
  // saying "destroy Barrel" would be ambiguous.
  WorldEditor editor;
  streetWorld(editor);
  ask(editor, "/api/bring-in", {{"file", "Tests/assets/crate.obj"}, {"size", "1"}});
  ask(editor, "/api/keep", {{"name", "Model_1"}, {"as", "Barrel"}});

  const std::string first = ask(editor, "/api/stamp", {{"blueprint", "Barrel"}});
  const std::string second = ask(editor, "/api/stamp", {{"blueprint", "Barrel"}});
  KIMIA_REQUIRE(has(first, "\"name\":\"Barrel\""));
  KIMIA_REQUIRE(has(second, "\"name\":\"Barrel_2\""));
  KIMIA_REQUIRE(editor.entity("Barrel") != nullptr);
  KIMIA_REQUIRE(editor.entity("Barrel_2") != nullptr);

  // Keeping under an existing name EDITS that blueprint rather than
  // making a second one you cannot tell apart.
  ask(editor, "/api/keep", {{"name", "Barrel_2"}, {"as", "Barrel"}});
  KIMIA_REQUIRE(has(ask(editor, "/api/library"), "\"blueprints\":[\"Barrel\"]"));

  KIMIA_REQUIRE(has(ask(editor, "/api/forget", {{"blueprint", "Barrel"}}), "\"ok\":true"));
  KIMIA_REQUIRE(has(ask(editor, "/api/stamp", {{"blueprint", "Barrel"}}), "\"ok\":false"));
  KIMIA_REQUIRE(has(ask(editor, "/api/keep", {{"name", "ghost"}, {"as", "X"}}), "\"ok\":false"));
}

KIMIA_TEST(studio_stages_keep_their_own_scenes) {
  // A game is a menu, a level and a victory screen — not one endless
  // field. Switching away must not throw the work away.
  WorldEditor editor;
  streetWorld(editor);
  ask(editor, "/api/bring-in", {{"file", "Tests/assets/crate.obj"}, {"size", "1"}});
  KIMIA_REQUIRE(editor.entity("Model_1") != nullptr);
  KIMIA_REQUIRE(editor.currentStage() == "Main");

  KIMIA_REQUIRE(has(ask(editor, "/api/add-stage", {{"stage", "Level 2"}}), "\"ok\":true"));
  // A stage that already exists is refused rather than silently replacing.
  KIMIA_REQUIRE(has(ask(editor, "/api/add-stage", {{"stage", "Level 2"}}), "\"ok\":false"));
  KIMIA_REQUIRE(has(ask(editor, "/api/add-stage", {{"stage", "Main"}}), "\"ok\":false"));

  // The new stage is its own empty room.
  KIMIA_REQUIRE(has(ask(editor, "/api/go-stage", {{"stage", "Level 2"}}), "\"ok\":true"));
  KIMIA_REQUIRE(editor.currentStage() == "Level 2");
  KIMIA_REQUIRE(editor.entity("Model_1") == nullptr);
  KIMIA_REQUIRE(editor.entity("Ground") != nullptr);  // never opens on nothing

  // Going back brings the first stage's work back untouched.
  KIMIA_REQUIRE(has(ask(editor, "/api/go-stage", {{"stage", "Main"}}), "\"ok\":true"));
  KIMIA_REQUIRE(editor.entity("Model_1") != nullptr);

  // Work done AFTER a stage has been visited once must also survive.
  // Testing only the first switch missed this: the first time you leave a
  // stage it is filed away for the first time, and a later departure takes
  // a different path through the code. Editing on the second visit and
  // switching again is what actually exercises it.
  ask(editor, "/api/bring-in", {{"file", "Tests/assets/crate.obj"}, {"size", "1"}});
  KIMIA_REQUIRE(editor.entity("Model_2") != nullptr);
  ask(editor, "/api/go-stage", {{"stage", "Level 2"}});
  KIMIA_REQUIRE(editor.entity("Model_2") == nullptr);
  ask(editor, "/api/go-stage", {{"stage", "Main"}});
  KIMIA_REQUIRE(editor.entity("Model_1") != nullptr);
  KIMIA_REQUIRE(editor.entity("Model_2") != nullptr);

  // And the other stage keeps ITS own later work too.
  ask(editor, "/api/go-stage", {{"stage", "Level 2"}});
  ask(editor, "/api/bring-in", {{"file", "Tests/assets/crate.obj"}, {"size", "1"}});
  const std::string onLevelTwo = "Model_1";
  KIMIA_REQUIRE(editor.entity(onLevelTwo) != nullptr);
  ask(editor, "/api/go-stage", {{"stage", "Main"}});
  ask(editor, "/api/go-stage", {{"stage", "Level 2"}});
  KIMIA_REQUIRE(editor.entity(onLevelTwo) != nullptr);

  // Back to Main for the deletion checks below.
  ask(editor, "/api/go-stage", {{"stage", "Main"}});
  KIMIA_REQUIRE(editor.currentStage() == "Main");

  // The stage you are standing on cannot be deleted.
  KIMIA_REQUIRE(has(ask(editor, "/api/drop-stage", {{"stage", "Main"}}), "\"ok\":false"));
  KIMIA_REQUIRE(has(ask(editor, "/api/drop-stage", {{"stage", "Level 2"}}), "\"ok\":true"));
  KIMIA_REQUIRE(has(ask(editor, "/api/go-stage", {{"stage", "Level 2"}}), "\"ok\":false"));
}

KIMIA_TEST(studio_a_rule_can_send_the_player_to_another_stage) {
  // Several stages are only worth having if the game can move between
  // them, so the "scene" action has to really switch.
  WorldEditor editor;
  streetWorld(editor);
  ask(editor, "/api/add-stage", {{"stage", "Level 2"}});
  ask(editor, "/api/add-rule", {{"rulename", "next level"}, {"trigger", "key"}, {"subject", "n"}});
  ask(editor, "/api/add-action", {{"index", "0"}, {"act", "scene"}, {"text", "Level 2"}});

  editor.choose(3);  // PLAY
  KIMIA_REQUIRE(editor.currentStage() == "Main");
  editor.setLogicKeys({"n"}, {});
  editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.currentStage() == "Level 2");
}

// --- The game's own interface ---

KIMIA_TEST(studio_lays_out_a_hud_that_shows_the_game) {
  WorldEditor editor;
  streetWorld(editor);
  // A score label and a health bar, placed by fractions of the screen.
  KIMIA_REQUIRE(has(
      ask(editor, "/api/set-panel",
          {{"panel", "score"}, {"kind", "label"}, {"text", "Score: {score}"}, {"x", "0.02"}, {"y", "0.02"}}),
      "\"ok\":true"));
  KIMIA_REQUIRE(has(ask(editor, "/api/set-panel",
                        {{"panel", "health"}, {"kind", "bar"}, {"variable", "lives"}, {"maximum", "3"}}),
                    "\"ok\":true"));

  const std::string panels = ask(editor, "/api/panels");
  KIMIA_REQUIRE(has(panels, "\"name\":\"score\""));
  KIMIA_REQUIRE(has(panels, "Score: {score}"));
  KIMIA_REQUIRE(has(panels, "\"kind\":\"bar\""));
  KIMIA_REQUIRE(has(panels, "\"variable\":\"lives\""));

  // Moving a panel is a repeat call, not a second panel.
  ask(editor, "/api/set-panel", {{"panel", "score"}, {"kind", "label"}, {"x", "0.5"}});
  KIMIA_REQUIRE(editor.hud().panels.size() == 2U);
  KIMIA_REQUIRE(near(editor.hud().find("score")->x, 0.5));

  KIMIA_REQUIRE(has(ask(editor, "/api/set-panel", {{"kind", "label"}}), "\"ok\":false"));
  KIMIA_REQUIRE(has(ask(editor, "/api/drop-panel", {{"panel", "score"}}), "\"ok\":true"));
  KIMIA_REQUIRE(has(ask(editor, "/api/drop-panel", {{"panel", "score"}}), "\"ok\":false"));
}

KIMIA_TEST(studio_a_hud_button_drives_the_rules) {
  // The whole chain with no code: draw a button, wire a rule to its
  // event, press it, and watch the game change.
  WorldEditor editor;
  streetWorld(editor);
  ask(editor, "/api/set-panel",
      {{"panel", "give"},
       {"kind", "button"},
       {"text", "+10"},
       {"event", "bonus"},
       {"x", "0.3"},
       {"y", "0.4"},
       {"w", "0.4"},
       {"h", "0.2"}});
  ask(editor, "/api/add-rule", {{"rulename", "bonus"}, {"trigger", "event"}, {"subject", "bonus"}});
  ask(editor, "/api/add-action", {{"index", "0"}, {"act", "add"}, {"target", "score"}, {"number", "10"}});

  editor.choose(3);  // PLAY
  editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.logic().numberOf("score") == 0.0);

  KIMIA_REQUIRE(has(ask(editor, "/api/press", {{"panel", "give"}}), "\"ok\":true"));
  editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.logic().numberOf("score") == 10.0);

  // Pressing again adds again — the event is not a one-off.
  ask(editor, "/api/press", {{"panel", "give"}});
  editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.logic().numberOf("score") == 20.0);

  // A label is not a button, however much it looks like one.
  ask(editor, "/api/set-panel", {{"panel", "title"}, {"kind", "label"}, {"text", "hi"}});
  KIMIA_REQUIRE(has(ask(editor, "/api/press", {{"panel", "title"}}), "\"ok\":false"));
  KIMIA_REQUIRE(has(ask(editor, "/api/press", {{"panel", "ghost"}}), "\"ok\":false"));
}

KIMIA_TEST(studio_the_hud_layout_survives_a_save_and_load) {
  WorldEditor editor;
  streetWorld(editor);
  ask(editor, "/api/set-panel",
      {{"panel", "score"},
       {"kind", "label"},
       {"text", "Score: {score}"},
       {"x", "0.1"},
       {"y", "0.2"},
       {"w", "0.4"},
       {"h", "0.09"},
       {"r", "1"},
       {"g", "0.5"},
       {"b", "0"},
       {"scale", "3"}});
  ask(editor, "/api/set-panel", {{"panel", "go"}, {"kind", "button"}, {"event", "start"}, {"text", "PLAY"}});

  std::string text;
  KIMIA_REQUIRE(kimia::WorldIO::save(editor.world(), text));
  kimia::WorldData reloaded;
  std::string error;
  KIMIA_REQUIRE(kimia::WorldIO::load(text, reloaded, error));

  KIMIA_REQUIRE(reloaded.hud.panels.size() == 2U);
  const kimia::Panel* score = reloaded.hud.find("score");
  KIMIA_REQUIRE(score != nullptr);
  KIMIA_REQUIRE(score->kind == kimia::PanelKind::Label);
  // Text with a space AND braces has to survive intact.
  KIMIA_REQUIRE(score->text == "Score: {score}");
  KIMIA_REQUIRE(near(score->x, 0.1));
  KIMIA_REQUIRE(near(score->height, 0.09));
  KIMIA_REQUIRE(near(score->color.x, 1.0));
  KIMIA_REQUIRE(score->scale == 3);
  const kimia::Panel* go = reloaded.hud.find("go");
  KIMIA_REQUIRE(go != nullptr);
  KIMIA_REQUIRE(go->kind == kimia::PanelKind::Button);
  KIMIA_REQUIRE(go->event == "start");

  // A world with no panels still saves exactly as it always did.
  WorldEditor plain;
  streetWorld(plain);
  std::string plainText;
  kimia::WorldIO::save(plain.world(), plainText);
  KIMIA_REQUIRE(plainText.find("# panel ") == std::string::npos);
}

// --- Publishing: handing the game to somebody else ---

KIMIA_TEST(studio_publishes_a_folder_that_can_be_played) {
  // Everything a person needs to run the game, and nothing they need to
  // understand about the engine.
  WorldEditor editor;
  streetWorld(editor);
  ask(editor, "/api/add-rule", {{"rulename", "score"}, {"trigger", "key"}, {"subject", "space"}});
  ask(editor, "/api/add-action", {{"index", "0"}, {"act", "add"}, {"target", "score"}, {"number", "1"}});
  ask(editor, "/api/set-panel", {{"panel", "hud"}, {"kind", "label"}, {"text", "SCORE {score}"}});

  // Inside the build's scratch directory: Termux has no /tmp at all, and a
  // test must not depend on where it is run.
  const std::string folder = kimia::test::tmpPath("kimia_publish_test");
  std::error_code ignored;
  std::filesystem::remove_all(folder, ignored);
  KIMIA_REQUIRE(has(ask(editor, "/api/publish", {{"folder", folder}}), "\"ok\":true"));

  // The game itself, plus a way to start it without knowing any options.
  KIMIA_REQUIRE(std::filesystem::exists(folder + "/game.kimia"));
  KIMIA_REQUIRE(std::filesystem::exists(folder + "/play.sh"));
  KIMIA_REQUIRE(std::filesystem::exists(folder + "/README.txt"));

  // The world file carries the WHOLE game — rules and screen included —
  // so a published game is one file plus a runner.
  std::ifstream saved(folder + "/game.kimia", std::ios::binary);
  const std::string body((std::istreambuf_iterator<char>(saved)), std::istreambuf_iterator<char>());
  KIMIA_REQUIRE(body.find("# rule ") != std::string::npos);
  KIMIA_REQUIRE(body.find("# panel ") != std::string::npos);

  // The runner starts it in play mode, not in the editor.
  std::ifstream script(folder + "/play.sh", std::ios::binary);
  const std::string runner((std::istreambuf_iterator<char>(script)), std::istreambuf_iterator<char>());
  KIMIA_REQUIRE(runner.find("--play game.kimia") != std::string::npos);

  std::filesystem::remove_all(folder, ignored);
}

KIMIA_TEST(studio_a_published_game_opens_in_play_with_no_editor) {
  // The person you gave the game to is a PLAYER. Every editor control on
  // screen is a way for them to break what you made.
  WorldEditor editor;
  streetWorld(editor);
  ask(editor, "/api/add-rule", {{"rulename", "score"}, {"trigger", "key"}, {"subject", "space"}});
  ask(editor, "/api/add-action", {{"index", "0"}, {"act", "add"}, {"target", "score"}, {"number", "1"}});

  const std::string folder = kimia::test::tmpPath("kimia_publish_play");
  std::error_code ignored;
  std::filesystem::remove_all(folder, ignored);
  KIMIA_REQUIRE(has(ask(editor, "/api/publish", {{"folder", folder}}), "\"ok\":true"));

  // Open it the way the runner does.
  WorldEditor game;
  std::string error;
  KIMIA_REQUIRE(game.startPublished(folder + "/game.kimia", error));
  KIMIA_REQUIRE(game.playOnly());
  // Straight into the game, not onto a menu.
  KIMIA_REQUIRE(game.playing());

  // No route back into the builder anywhere on the pads.
  for (const auto& pad : game.tapPad()) {
    KIMIA_REQUIRE(pad.second != "b");
  }
  // And the rules the author wrote really came along.
  game.setLogicKeys({"space"}, {});
  game.update(1.0 / 60.0);
  KIMIA_REQUIRE(game.logic().numberOf("score") == 1.0);

  // A missing file is refused with a reason rather than opening blank.
  WorldEditor missing;
  std::string why;
  KIMIA_REQUIRE(!missing.startPublished(folder + "/nope.kimia", why));
  KIMIA_REQUIRE(!why.empty());
  KIMIA_REQUIRE(!missing.playOnly());

  std::filesystem::remove_all(folder, ignored);
}

// --- Files, controls and textures, through the Workbench ---

KIMIA_TEST(studio_scans_the_asset_folder_and_finds_clips) {
  WorldEditor editor;
  streetWorld(editor);
  editor.setImportDirectory("Tests/assets");

  // A plain listing is the fast path and opens nothing.
  const std::string shallow = ask(editor, "/api/assets");
  KIMIA_REQUIRE(has(shallow, "\"deep\":false"));
  KIMIA_REQUIRE(has(shallow, "skinned_bar.fbx"));
  KIMIA_REQUIRE(has(shallow, "\"kind\":\"texture\""));

  // A deep scan looks inside, which is what lets a person PICK a clip
  // from a list instead of typing its name from memory.
  const std::string deep = ask(editor, "/api/assets", {{"deep", "1"}});
  KIMIA_REQUIRE(has(deep, "\"deep\":true"));
  KIMIA_REQUIRE(has(deep, "\"clips\":[\"Bend\"]"));
  KIMIA_REQUIRE(has(deep, "\"bones\":2"));
  KIMIA_REQUIRE(has(deep, "\"skinnedMesh\":true"));
  KIMIA_REQUIRE(has(deep, "\"vertices\":"));
  KIMIA_REQUIRE(has(deep, "\"triangles\":"));
  KIMIA_REQUIRE(has(deep, "\"suggestedRole\":\"character\""));
  KIMIA_REQUIRE(has(deep, "\"confidence\":"));
  KIMIA_REQUIRE(has(deep, "\"reasons\":["));
}

KIMIA_TEST(studio_previews_and_applies_a_safe_mixamo_character_setup_with_undo) {
  WorldEditor editor;
  std::string error;
  KIMIA_REQUIRE(editor.loadWorld("Worlds/street_iran.kimia", error));
  const kimia::EntityData* before = editor.entity("Player");
  KIMIA_REQUIRE(before != nullptr);
  const std::string originalFile = before->meshFile;
  const kimia::Vec3 originalScale = before->transform.scale;
  const std::vector<kimia::AnimationComponent> originalAnimations = before->animations;

  const std::string preview = ask(editor, "/api/model/setup",
                                  {{"file", "characters/kid_simple.fbx"}, {"target", "Player"}});
  KIMIA_REQUIRE(has(preview, "\"ok\":true"));
  KIMIA_REQUIRE(has(preview, "\"applied\":false"));
  KIMIA_REQUIRE(has(preview, "\"fitHeight\":1.650000"));
  KIMIA_REQUIRE(has(preview, "\"trigger\":\"idle\""));
  KIMIA_REQUIRE(has(preview, "\"trigger\":\"walk\""));
  KIMIA_REQUIRE(editor.entity("Player")->meshFile == originalFile);
  KIMIA_REQUIRE(editor.entity("Player")->animations.size() == originalAnimations.size());
  const std::string rejected = ask(editor, "/api/model/setup",
                                   {{"file", "street/props/goal_small.obj"}, {"target", "Player"}, {"apply", "1"}});
  KIMIA_REQUIRE(has(rejected, "\"ok\":false"));
  KIMIA_REQUIRE(editor.entity("Player")->meshFile == originalFile);

  const std::string applied = ask(editor, "/api/model/setup",
                                  {{"file", "characters/kid_simple.fbx"}, {"target", "Player"}, {"apply", "1"}});
  if (!has(applied, "\"ok\":true")) std::printf("auto setup response: %s\\n", applied.c_str());
  KIMIA_REQUIRE(has(applied, "\"ok\":true"));
  KIMIA_REQUIRE(has(applied, "\"applied\":true"));
  KIMIA_REQUIRE(editor.entity("Player")->meshFile == "characters/kid_simple.fbx");
  KIMIA_REQUIRE(editor.entity("Player")->animations.size() >= 2U);
  const kimia::assets::SkinnedAsset* model = editor.assetManager().skinned("characters/kid_simple.fbx");
  KIMIA_REQUIRE(model != nullptr);
  const auto bounds = std::minmax_element(
      model->skinned.bindMesh.positions.begin(), model->skinned.bindMesh.positions.end(),
      [](const kimia::Vec3& a, const kimia::Vec3& b) { return a.y < b.y; });
  const double sourceHeight = bounds.second->y - bounds.first->y;
  KIMIA_REQUIRE(std::abs(editor.entity("Player")->transform.scale.y * sourceHeight - 1.65) < 1e-8);

  KIMIA_REQUIRE(has(ask(editor, "/api/model/setup/undo"), "\"ok\":true"));
  KIMIA_REQUIRE(editor.entity("Player")->meshFile == originalFile);
  KIMIA_REQUIRE(editor.entity("Player")->transform.scale.x == originalScale.x);
  KIMIA_REQUIRE(editor.entity("Player")->animations.size() == originalAnimations.size());

  // A stale undo must not discard a manual edit made after applying.
  const std::string reapplied = ask(editor, "/api/model/setup",
                                    {{"file", "characters/kid_simple.fbx"}, {"target", "Player"}, {"apply", "1"}});
  KIMIA_REQUIRE(has(reapplied, "\"applied\":true"));
  kimia::Vec3 editedScale = editor.entity("Player")->transform.scale;
  editedScale.x *= 1.2;
  KIMIA_REQUIRE(editor.setEntityTransform("Player", editor.entity("Player")->transform.position, editedScale));
  KIMIA_REQUIRE(has(ask(editor, "/api/model/setup/undo"), "\"ok\":false"));
  KIMIA_REQUIRE(editor.entity("Player")->meshFile == "characters/kid_simple.fbx");
}

KIMIA_TEST(studio_paints_an_image_from_the_file_list_onto_an_object) {
  WorldEditor editor;
  streetWorld(editor);
  ask(editor, "/api/bring-in", {{"file", "Tests/assets/crate.obj"}, {"size", "1"}});
  KIMIA_REQUIRE(editor.entity("Model_1")->texture.empty());

  KIMIA_REQUIRE(has(ask(editor, "/api/skin", {{"name", "Model_1"}, {"image", "Tests/assets/crate_skin.png"}}),
                    "\"ok\":true"));
  KIMIA_REQUIRE(editor.entity("Model_1")->texture == "Tests/assets/crate_skin.png");

  // A file that is not an image is refused, rather than leaving a blank
  // object and a person wondering why.
  KIMIA_REQUIRE(has(ask(editor, "/api/skin", {{"name", "Model_1"}, {"image", "Tests/assets/crate.obj"}}),
                    "\"ok\":false"));
  // The good texture survived the failed attempt.
  KIMIA_REQUIRE(editor.entity("Model_1")->texture == "Tests/assets/crate_skin.png");

  // An empty image means "take it off".
  KIMIA_REQUIRE(has(ask(editor, "/api/skin", {{"name", "Model_1"}}), "\"ok\":true"));
  KIMIA_REQUIRE(editor.entity("Model_1")->texture.empty());
}

KIMIA_TEST(studio_one_control_serves_key_screen_and_gamepad) {
  // The player might tap glass, press a key, or push a pad button. The
  // game says "jump" once and the engine sorts out the hardware.
  WorldEditor editor;
  streetWorld(editor);
  KIMIA_REQUIRE(has(ask(editor, "/api/set-control",
                        {{"control", "jump"},
                         {"label", "JUMP"},
                         {"key", "space"},
                         {"pad", "a"},
                         {"touch", "1"},
                         {"clipfile", "Tests/assets/skinned_bar.fbx"},
                         {"clip", "Bend"}}),
                    "\"ok\":true"));

  KIMIA_REQUIRE(editor.actionFromControl(kimia::Source::Key, "space") == "jump");
  KIMIA_REQUIRE(editor.actionFromControl(kimia::Source::Pad, "a") == "jump");
  KIMIA_REQUIRE(editor.actionFromControl(kimia::Source::Touch, "jump") == "jump");
  KIMIA_REQUIRE(editor.actionFromControl(kimia::Source::Key, "z").empty());

  // Firing it plays the clip the user chose from the scanned FBX. A clip
  // picked this way has no animation component behind it, so it needs a
  // path of its own — without which choosing a clip for a button did
  // nothing at all.
  KIMIA_REQUIRE(editor.playingAnimations().empty());
  KIMIA_REQUIRE(has(ask(editor, "/api/do", {{"control", "jump"}}), "\"ok\":true"));
  const std::vector<std::string> playing = editor.playingAnimations();
  KIMIA_REQUIRE(playing.size() == 1U);
  KIMIA_REQUIRE(playing[0] == "Tests/assets/skinned_bar.fbx:Bend");

  // Pressing twice replays rather than stacking two copies.
  ask(editor, "/api/do", {{"control", "jump"}});
  KIMIA_REQUIRE(editor.playingAnimations().size() == 1U);

  KIMIA_REQUIRE(has(ask(editor, "/api/do", {{"control", "ghost"}}), "\"ok\":false"));
  KIMIA_REQUIRE(has(ask(editor, "/api/set-control", {{"key", "x"}}), "\"ok\":false"));
}

KIMIA_TEST(studio_a_control_is_an_event_the_rules_can_use) {
  // A button has to work before anyone attaches a clip to it, or the
  // input system would only be useful to people who have models.
  WorldEditor editor;
  streetWorld(editor);
  ask(editor, "/api/set-control", {{"control", "fire"}, {"key", "f"}, {"touch", "1"}});
  ask(editor, "/api/add-rule", {{"rulename", "shoot"}, {"trigger", "event"}, {"subject", "fire"}});
  ask(editor, "/api/add-action", {{"index", "0"}, {"act", "add"}, {"target", "shots"}, {"number", "1"}});

  editor.choose(3);  // PLAY
  editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.logic().numberOf("shots") == 0.0);

  ask(editor, "/api/do", {{"control", "fire"}});
  editor.update(1.0 / 60.0);
  KIMIA_REQUIRE(editor.logic().numberOf("shots") == 1.0);
}

KIMIA_TEST(studio_controls_survive_a_save_and_load) {
  WorldEditor editor;
  streetWorld(editor);
  ask(editor, "/api/set-control",
      {{"control", "jump"},
       {"label", "JUMP UP"},
       {"key", "space"},
       {"pad", "a"},
       {"touch", "1"},
       {"x", "0.7"},
       {"y", "0.8"},
       {"clipfile", "assets/hero.fbx"},
       {"clip", "Leap"},
       {"sound", "boing"}});
  ask(editor, "/api/stick", {{"on", "1"}});

  std::string text;
  KIMIA_REQUIRE(kimia::WorldIO::save(editor.world(), text));
  kimia::WorldData reloaded;
  std::string error;
  KIMIA_REQUIRE(kimia::WorldIO::load(text, reloaded, error));

  KIMIA_REQUIRE(reloaded.input.showStick);
  KIMIA_REQUIRE(reloaded.input.controls.size() == 1U);
  const kimia::Control& back = reloaded.input.controls[0];
  KIMIA_REQUIRE(back.name == "jump");
  // A label with a space in it has to come back whole.
  KIMIA_REQUIRE(back.spot.label == "JUMP UP");
  KIMIA_REQUIRE(near(back.spot.x, 0.7));
  KIMIA_REQUIRE(back.clipFile == "assets/hero.fbx");
  KIMIA_REQUIRE(back.clip == "Leap");
  KIMIA_REQUIRE(back.sound == "boing");
  KIMIA_REQUIRE(back.bindings.size() == 3U);
  KIMIA_REQUIRE(reloaded.input.actionFor(kimia::Source::Pad, "a") == "jump");

  // A world with no controls still saves exactly as it always did.
  WorldEditor plain;
  streetWorld(plain);
  std::string plainText;
  kimia::WorldIO::save(plain.world(), plainText);
  KIMIA_REQUIRE(plainText.find("# control ") == std::string::npos);
  KIMIA_REQUIRE(plainText.find("# stick ") == std::string::npos);
}

// --- Unity-style editing: Hierarchy verbs, Inspector rotation, transport ---

KIMIA_TEST(studio_object_create_duplicate_rename) {
  WorldEditor editor;
  streetWorld(editor);
  const std::string made = ask(editor, "/api/object/create", {{"kind", "cube"}});
  KIMIA_REQUIRE(has(made, "\"ok\":true"));
  KIMIA_REQUIRE(has(made, "\"name\":\"Cube\""));
  // Unknown kinds and missing worlds make nothing.
  KIMIA_REQUIRE(has(ask(editor, "/api/object/create", {{"kind", "dragon"}}), "\"ok\":false"));
  WorldEditor bare;
  KIMIA_REQUIRE(has(ask(bare, "/api/object/create", {{"kind", "cube"}}), "\"ok\":false"));

  const std::string copied = ask(editor, "/api/object/duplicate", {{"name", "Cube"}});
  KIMIA_REQUIRE(has(copied, "\"name\":\"Cube_2\""));
  KIMIA_REQUIRE(has(ask(editor, "/api/object/duplicate", {{"name", "ghost"}}), "\"ok\":false"));

  KIMIA_REQUIRE(has(ask(editor, "/api/object/rename", {{"name", "Cube_2"}, {"to", "Tower"}}), "\"ok\":true"));
  KIMIA_REQUIRE(has(ask(editor, "/api/rack"), "\"name\":\"Tower\""));
  // Taken names and the structural three are refused, not forced.
  KIMIA_REQUIRE(has(ask(editor, "/api/object/rename", {{"name", "Tower"}, {"to", "Cube"}}), "\"ok\":false"));
  KIMIA_REQUIRE(has(ask(editor, "/api/object/rename", {{"name", "Player"}, {"to", "Hero"}}), "\"ok\":false"));
}

KIMIA_TEST(studio_object_rotate_euler_scale) {
  WorldEditor editor;
  streetWorld(editor);
  ask(editor, "/api/object/create", {{"kind", "block"}});
  // A quarter turn reads back 90 degrees, in route and dossier alike.
  const std::string turned = ask(editor, "/api/object/rotate", {{"name", "Block_1"}, {"dyaw", "90"}});
  KIMIA_REQUIRE(has(turned, "\"ok\":true"));
  KIMIA_REQUIRE(has(turned, "90.000000"));
  KIMIA_REQUIRE(has(ask(editor, "/api/dossier", {{"name", "Block_1"}}), "90.000000"));
  KIMIA_REQUIRE(has(ask(editor, "/api/object/rotate", {{"name", "ghost"}, {"dyaw", "90"}}), "\"ok\":false"));
  // Writing degrees back turns the model the same way.
  KIMIA_REQUIRE(
      has(ask(editor, "/api/object/euler", {{"name", "Block_1"}, {"x", "10"}, {"y", "20"}, {"z", "30"}}),
          "\"ok\":true"));
  const std::string sheet = ask(editor, "/api/dossier", {{"name", "Block_1"}});
  KIMIA_REQUIRE(has(sheet, "10.000000"));
  KIMIA_REQUIRE(has(sheet, "20.000000"));
  KIMIA_REQUIRE(has(sheet, "30.000000"));
  // Scaling doubles and reports the new size; cups refuse, ghosts fail.
  const std::string grown = ask(editor, "/api/object/scale", {{"name", "Block_1"}, {"factor", "2"}});
  KIMIA_REQUIRE(has(grown, "2.000000"));
  ask(editor, "/api/object/create", {{"kind", "hole"}});
  KIMIA_REQUIRE(has(ask(editor, "/api/object/scale", {{"name", "Hole_1"}, {"factor", "2"}}), "\"ok\":false"));
  KIMIA_REQUIRE(has(ask(editor, "/api/object/scale", {{"name", "ghost"}, {"factor", "2"}}), "\"ok\":false"));
}

KIMIA_TEST(studio_numbers_that_are_not_numbers_never_reach_the_world) {
  // std::stod reads "inf" and "nan" without complaint, and one of them in a
  // rotation used to ride all the way into the dossier ("nan") and the saved
  // file ("rot -nan"), from which the loader then dropped the object. The
  // route's contract is that a malformed number falls back; inf and nan are
  // malformed. The setters refuse them too, for callers that skip the route.
  WorldEditor editor;
  streetWorld(editor);
  ask(editor, "/api/object/create", {{"kind", "block"}});
  KIMIA_REQUIRE(
      has(ask(editor, "/api/object/euler", {{"name", "Block_1"}, {"x", "10"}, {"y", "20"}, {"z", "30"}}),
          "\"ok\":true"));
  for (const char* junk : {"inf", "-inf", "nan", "NaN", "1e999"}) {
    ask(editor, "/api/object/euler", {{"name", "Block_1"}, {"x", junk}, {"y", junk}, {"z", junk}});
    ask(editor, "/api/object/rotate", {{"name", "Block_1"}, {"dyaw", junk}, {"dpitch", junk}});
    ask(editor, "/api/object/scale", {{"name", "Block_1"}, {"factor", junk}});
    ask(editor, "/api/drag",
        {{"name", "Block_1"}, {"fromx", junk}, {"fromy", "0"}, {"tox", junk}, {"toy", "0"}});
    ask(editor, "/api/paint", {{"name", "Block_1"}, {"r", junk}, {"g", junk}, {"b", junk}});
    const kimia::EntityData* block = editor.entity("Block_1");
    KIMIA_REQUIRE(block != nullptr);
    KIMIA_REQUIRE(kimia::isFinite(block->transform.position));
    KIMIA_REQUIRE(kimia::isFinite(block->transform.scale));
    KIMIA_REQUIRE(kimia::isFinite(block->transform.rotation));
    KIMIA_REQUIRE(kimia::isFinite(block->color));
    const std::string sheet = ask(editor, "/api/dossier", {{"name", "Block_1"}});
    KIMIA_REQUIRE(!has(sheet, "nan"));
    KIMIA_REQUIRE(!has(sheet, "inf"));
  }
  // The setters themselves say no and change nothing.
  const kimia::f64 nan = std::nan("");
  const kimia::f64 inf = HUGE_VAL;
  const kimia::Vec3 before = editor.entity("Block_1")->transform.position;
  KIMIA_REQUIRE(!editor.setEntityTransform("Block_1", Vec3{nan, 0.0, 0.0}, Vec3{1.0, 1.0, 1.0}));
  KIMIA_REQUIRE(!editor.setEntityTransform("Block_1", Vec3{0.0, 0.0, 0.0}, Vec3{1.0, inf, 1.0}));
  KIMIA_REQUIRE(!editor.setEntityColor("Block_1", Vec3{0.0, nan, 0.0}));
  KIMIA_REQUIRE(!editor.rotateEntity("Block_1", inf, 0.0));
  KIMIA_REQUIRE(!editor.scaleEntity("Block_1", inf));
  KIMIA_REQUIRE(!editor.scaleEntity("Block_1", nan));
  KIMIA_REQUIRE(!editor.setEntityRotation("Block_1", kimia::Quat{nan, 0.0, 0.0, 1.0}));
  KIMIA_REQUIRE(!editor.setEntityEulerDegrees("Block_1", Vec3{0.0, inf, 0.0}));
  KIMIA_REQUIRE(!editor.dragEntity("Block_1", 0.0, 0.0, nan, 0.0, 0.0));
  KIMIA_REQUIRE(near(editor.entity("Block_1")->transform.position.x, before.x));
  KIMIA_REQUIRE(
      editor.setEntityTransform("Block_1", Vec3{1.0, 2.0, 3.0}, Vec3{1.0, 1.0, 1.0}));  // still works
  // The saved file is clean, so what was built can be opened again.
  std::string text;
  KIMIA_REQUIRE(kimia::WorldIO::save(editor.world(), text));
  KIMIA_REQUIRE(!has(text, "nan"));
  KIMIA_REQUIRE(!has(text, "inf"));
}

KIMIA_TEST(studio_whole_number_params_are_clamped_before_the_cast) {
  // "index=1e30" used to be cast straight to usize, which is undefined
  // behaviour for a value that big. It now reads as "no such rule"; a count
  // the size of the universe becomes a count the machine can hold.
  WorldEditor editor;
  streetWorld(editor);
  ask(editor, "/api/add-rule", {{"rulename", "r"}, {"trigger", "start"}});
  for (const char* index : {"1e30", "-1e30", "inf", "nan", "-1", "99999999999"}) {
    KIMIA_REQUIRE(has(ask(editor, "/api/add-action", {{"index", index}, {"act", "add"}}), "\"ok\":false"));
    KIMIA_REQUIRE(
        has(ask(editor, "/api/add-condition", {{"index", index}, {"variable", "x"}}), "\"ok\":false"));
    KIMIA_REQUIRE(has(ask(editor, "/api/drop-rule", {{"index", index}}), "\"ok\":false"));
    KIMIA_REQUIRE(has(ask(editor, "/api/toggle-rule", {{"index", index}}), "\"ok\":false"));
    KIMIA_REQUIRE(has(ask(editor, "/api/move-rule", {{"index", index}, {"dir", "up"}}), "\"ok\":false"));
  }
  KIMIA_REQUIRE(editor.logic().rules.size() == 1U);  // the real rule is untouched
  KIMIA_REQUIRE(has(ask(editor, "/api/add-action", {{"index", "0"}, {"act", "add"}}), "\"ok\":true"));
  KIMIA_REQUIRE(has(ask(editor, "/api/set-effect", {{"effect", "boom"}, {"count", "1e30"}}), "\"ok\":true"));
  const kimia::Emitter* boom = editor.emitters().find("boom");
  KIMIA_REQUIRE(boom != nullptr);
  KIMIA_REQUIRE(boom->count == 100000U);
}

KIMIA_TEST(studio_object_clips_play_and_stop) {
  WorldEditor editor;
  streetWorld(editor);
  std::string error;
  const std::string name = editor.importModel("Tests/assets/skinned_bar.fbx", 1.0, error);
  KIMIA_REQUIRE(!name.empty());
  // The Inspector's Animation section: the file's own clips.
  const std::string clips = ask(editor, "/api/object/clips", {{"name", name}});
  KIMIA_REQUIRE(has(clips, "\"skeleton\":true"));
  KIMIA_REQUIRE(has(clips, "\"Bend\""));
  ask(editor, "/api/object/create", {{"kind", "cube"}});
  const std::string plain = ask(editor, "/api/object/clips", {{"name", "Cube"}});
  KIMIA_REQUIRE(has(plain, "\"skeleton\":false"));
  KIMIA_REQUIRE(has(plain, "\"clips\":[]"));
  // Playing shows up in the pulse; stopping clears it.
  KIMIA_REQUIRE(has(ask(editor, "/api/object/play-clip", {{"name", name}, {"clip", "Bend"}}), "\"ok\":true"));
  KIMIA_REQUIRE(has(ask(editor, "/api/pulse"), name + ":Bend"));
  KIMIA_REQUIRE(has(ask(editor, "/api/object/stop-clips", {{"name", name}}), "\"stopped\":true"));
  KIMIA_REQUIRE(has(ask(editor, "/api/object/stop-clips", {{"name", name}}), "\"stopped\":false"));
  // A prop with no model file has nothing to play.
  KIMIA_REQUIRE(
      has(ask(editor, "/api/object/play-clip", {{"name", "Cube"}, {"clip", "Bend"}}), "\"ok\":false"));
}

KIMIA_TEST(studio_transport_play_pause_step) {
  WorldEditor bare;
  KIMIA_REQUIRE(has(ask(bare, "/api/transport/play"), "\"ok\":false"));  // no world, no game
  WorldEditor editor;
  streetWorld(editor);
  KIMIA_REQUIRE(has(ask(editor, "/api/transport/play"), "\"playing\":true"));
  const std::string running = ask(editor, "/api/transport/state");
  KIMIA_REQUIRE(has(running, "\"playing\":true"));
  KIMIA_REQUIRE(has(running, "\"paused\":false"));
  KIMIA_REQUIRE(has(ask(editor, "/api/transport/pause", {{"paused", "1"}}), "\"paused\":true"));
  KIMIA_REQUIRE(has(ask(editor, "/api/pulse"), "\"paused\":true"));
  KIMIA_REQUIRE(has(ask(editor, "/api/transport/step"), "\"ok\":true"));
  KIMIA_REQUIRE(has(ask(editor, "/api/transport/pause", {{"paused", "0"}}), "\"paused\":false"));
}

KIMIA_TEST(studio_editor_page_uses_unity_layout) {
  // Hierarchy left, Inspector middle, Game right, transport on top,
  // Project and Console below — in Unity terms, all wired to /api/.
  const std::string page = kimia::studio::benchPage();
  KIMIA_REQUIRE(has(page, "Hierarchy"));
  KIMIA_REQUIRE(has(page, "Inspector"));
  KIMIA_REQUIRE(has(page, "Console"));
  KIMIA_REQUIRE(has(page, "Project"));
  KIMIA_REQUIRE(has(page, "object/create"));
  KIMIA_REQUIRE(has(page, "object/duplicate"));
  KIMIA_REQUIRE(has(page, "transport/play"));
  KIMIA_REQUIRE(has(page, "transport/pause"));
  KIMIA_REQUIRE(has(page, "transport/step"));
  KIMIA_REQUIRE(has(page, "setTool('rotate')"));
  KIMIA_REQUIRE(has(page, "setTool('scale')"));
}

KIMIA_TEST(studio_asset_rename_and_delete) {
  // The Project panel's file manager, fenced into a sandbox folder.
  namespace fs = std::filesystem;
  const fs::path sandbox = kimia::test::tmpPath("kimia_asset_files");
  fs::remove_all(sandbox);
  fs::create_directories(sandbox);
  {
    std::ofstream out(sandbox / "a.obj");
    out << "v 0 0 0\n";
  }
  {
    std::ofstream out(sandbox / "c.obj");
    out << "v 1 1 1\n";
  }

  WorldEditor editor;
  streetWorld(editor);
  editor.setImportDirectory(sandbox.string());

  KIMIA_REQUIRE(has(ask(editor, "/api/asset/rename", {{"file", "a.obj"}, {"to", "b.obj"}}), "\"ok\":true"));
  KIMIA_REQUIRE(!fs::exists(sandbox / "a.obj"));
  KIMIA_REQUIRE(fs::exists(sandbox / "b.obj"));
  KIMIA_REQUIRE(has(ask(editor, "/api/assets"), "b.obj"));
  // Refusals: taken names, missing files, and anything with a folder in it.
  KIMIA_REQUIRE(has(ask(editor, "/api/asset/rename", {{"file", "b.obj"}, {"to", "c.obj"}}), "\"ok\":false"));
  KIMIA_REQUIRE(
      has(ask(editor, "/api/asset/rename", {{"file", "ghost.obj"}, {"to", "x.obj"}}), "\"ok\":false"));
  KIMIA_REQUIRE(
      has(ask(editor, "/api/asset/rename", {{"file", "../a.obj"}, {"to", "x.obj"}}), "\"ok\":false"));
  KIMIA_REQUIRE(
      has(ask(editor, "/api/asset/rename", {{"file", "b.obj"}, {"to", "sub/x.obj"}}), "\"ok\":false"));
  KIMIA_REQUIRE(has(ask(editor, "/api/asset/rename", {{"file", "b.obj"}, {"to", ".."}}), "\"ok\":false"));

  KIMIA_REQUIRE(has(ask(editor, "/api/asset/delete", {{"file", "b.obj"}}), "\"ok\":true"));
  KIMIA_REQUIRE(!fs::exists(sandbox / "b.obj"));
  KIMIA_REQUIRE(has(ask(editor, "/api/asset/delete", {{"file", "b.obj"}}), "\"ok\":false"));
  KIMIA_REQUIRE(has(ask(editor, "/api/asset/delete", {{"file", "../c.obj"}}), "\"ok\":false"));
  KIMIA_REQUIRE(fs::exists(sandbox / "c.obj"));  // the traversal touched nothing
  fs::remove_all(sandbox);
}

KIMIA_TEST(studio_asset_upload_saves_bytes) {
  // What the Upload button posts: raw bytes and a bare name.
  namespace fs = std::filesystem;
  const fs::path sandbox = kimia::test::tmpPath("kimia_asset_upload");
  fs::remove_all(sandbox);
  fs::create_directories(sandbox);

  WorldEditor editor;
  streetWorld(editor);
  editor.setImportDirectory(sandbox.string());

  Params query;
  query["name"] = "up.obj";
  const std::string done = kimia::studio::saveAssetFile(editor, query, "v 1 2 3\n");
  KIMIA_REQUIRE(has(done, "\"file\":\"up.obj\""));
  std::string back;
  {
    std::ifstream in(sandbox / "up.obj");
    std::getline(in, back);
  }
  KIMIA_REQUIRE(back == "v 1 2 3");
  // Never overwrite, never escape the folder.
  KIMIA_REQUIRE(has(kimia::studio::saveAssetFile(editor, query, "other"), "\"ok\":false"));
  query["name"] = "sub/evil.obj";
  KIMIA_REQUIRE(has(kimia::studio::saveAssetFile(editor, query, "x"), "\"ok\":false"));
  query["name"] = "..";
  KIMIA_REQUIRE(has(kimia::studio::saveAssetFile(editor, query, "x"), "\"ok\":false"));
  query["name"] = "";
  KIMIA_REQUIRE(has(kimia::studio::saveAssetFile(editor, query, "x"), "\"ok\":false"));
  KIMIA_REQUIRE(!fs::exists(sandbox / "sub"));
  fs::remove_all(sandbox);
}

KIMIA_TEST(studio_project_panel_manages_files) {
  // Every file row opens, renames and deletes; the column uploads.
  const std::string page = kimia::studio::benchPage();
  KIMIA_REQUIRE(has(page, "asset/rename"));
  KIMIA_REQUIRE(has(page, "asset/delete"));
  KIMIA_REQUIRE(has(page, "asset/upload"));
  KIMIA_REQUIRE(has(page, "uploadAsset()"));
  KIMIA_REQUIRE(has(page, "renameAsset("));
  KIMIA_REQUIRE(has(page, "deleteAsset("));
}

KIMIA_TEST(studio_asset_scan_sees_subfolders) {
  // An animation pack arrives as actions/, dances/, ... — the scan must
  // see all of it, with names relative to the scanned root.
  namespace fs = std::filesystem;
  const fs::path sandbox = kimia::test::tmpPath("kimia_asset_tree");
  fs::remove_all(sandbox);
  fs::create_directories(sandbox / "actions");
  {
    std::ofstream out(sandbox / "actions" / "Kick.fbx");
    out << "fbx-ish\n";
  }
  {
    std::ofstream out(sandbox / "top.obj");
    out << "v 0 0 0\n";
  }

  WorldEditor editor;
  streetWorld(editor);
  editor.setImportDirectory(sandbox.string());
  const std::string listed = ask(editor, "/api/assets");
  KIMIA_REQUIRE(has(listed, "\"file\":\"actions/Kick.fbx\""));
  KIMIA_REQUIRE(has(listed, "\"file\":\"top.obj\""));

  // Rename inside the subfolder; `to` never moves between folders.
  KIMIA_REQUIRE(has(ask(editor, "/api/asset/rename", {{"file", "actions/Kick.fbx"}, {"to", "Pass.fbx"}}),
                    "\"ok\":true"));
  KIMIA_REQUIRE(fs::exists(sandbox / "actions" / "Pass.fbx"));
  KIMIA_REQUIRE(has(ask(editor, "/api/asset/rename", {{"file", "actions/Pass.fbx"}, {"to", "../top.obj"}}),
                    "\"ok\":false"));
  // And no ".." segment escapes, however deep it hides.
  KIMIA_REQUIRE(has(ask(editor, "/api/asset/delete", {{"file", "actions/../../top.obj"}}), "\"ok\":false"));
  KIMIA_REQUIRE(fs::exists(sandbox / "top.obj"));
  KIMIA_REQUIRE(has(ask(editor, "/api/asset/delete", {{"file", "actions/Pass.fbx"}}), "\"ok\":true"));
  KIMIA_REQUIRE(!fs::exists(sandbox / "actions" / "Pass.fbx"));
  fs::remove_all(sandbox);
}

KIMIA_TEST(studio_asset_scan_lists_the_animation_pack) {
  WorldEditor editor;
  streetWorld(editor);
  const std::string list =
      ask(editor, "/api/assets", {{"folder", "assets/animations/reactions"}, {"deep", "1"}});
  if (!has(list, "Victory.fbx")) {
    std::printf("SKIP: assets/animations not next to the test runner\n");
    return;
  }
  KIMIA_REQUIRE(has(list, "Defeated.fbx"));
  KIMIA_REQUIRE(has(list, "\"deep\":true"));
  KIMIA_REQUIRE(has(list, "\"clips\":[\"Victory\"]"));
  KIMIA_REQUIRE(has(list, "\"bones\":69"));
  KIMIA_REQUIRE(has(list, "\"skeleton\":true"));
}

KIMIA_TEST(studio_keeps_real_asset_paths_relative_and_plays_a_space_named_clip) {
  WorldEditor editor;
  streetWorld(editor);
  editor.setImportDirectory("assets");

  // This test exists to prove the space-named clip path end to end; without
  // the (removed) animation pack there is nothing to exercise, so it skips
  // like the other tracked-animation tests.
  std::string probe;
  if (!kimia::assets::loadFBXSkinned("assets/animations/pleyer move/walk.fbx", probe).has_value()) {
    std::printf("SKIP: assets/animations not next to the test runner\n");
    return;
  }

  const std::string listing = ask(editor, "/api/assets");
  KIMIA_REQUIRE(has(listing, "street/kids/kid_ali.obj"));
  KIMIA_REQUIRE(has(listing, "animations/pleyer move/walk.fbx"));
  KIMIA_REQUIRE(listing.find("\"path\":\"/") == std::string::npos);

  std::string error;
  const std::string prop = editor.importModel("street/kids/kid_ali.obj", 1.0, error);
  KIMIA_REQUIRE(!prop.empty());
  KIMIA_REQUIRE(error.empty());
  KIMIA_REQUIRE(editor.entity(prop)->meshFile == "street/kids/kid_ali.obj");
  KIMIA_REQUIRE(editor.assetPath(editor.entity(prop)->meshFile) == "assets/street/kids/kid_ali.obj");
  KIMIA_REQUIRE(editor.assetFor(editor.entity(prop)->meshFile) != nullptr);
  KIMIA_REQUIRE(has(ask(editor, "/api/dossier", {{"name", prop}}), "\"span\":"));

  const std::string animation = editor.importModel("animations/pleyer move/walk.fbx", 1.0, error);
  KIMIA_REQUIRE(!animation.empty());
  KIMIA_REQUIRE(error.empty());
  KIMIA_REQUIRE(editor.entity(animation)->meshFile == "animations/pleyer move/walk.fbx");
  KIMIA_REQUIRE(editor.hasSkeleton(animation));
  const std::vector<std::string> clips = editor.animationClips(animation);
  KIMIA_REQUIRE(clips.size() == 1U);
  KIMIA_REQUIRE(!clips[0].empty());
  editor.playClip(editor.entity(animation)->meshFile, clips[0]);
  KIMIA_REQUIRE(!editor.playingAnimations().empty());
  KIMIA_REQUIRE(editor.enterPlayMode());
  editor.update(1.0 / 60.0);
  kimia::MeshData stick;
  KIMIA_REQUIRE(editor.posedStickMesh(animation, stick));
  KIMIA_REQUIRE(stick.isValid());

  std::string saved;
  KIMIA_REQUIRE(kimia::WorldIO::save(editor.world(), saved));
  kimia::WorldData reloaded;
  KIMIA_REQUIRE(kimia::WorldIO::load(saved, reloaded, error));
  const kimia::EntityData* savedAnimation = reloaded.scene.get(reloaded.scene.find(animation));
  KIMIA_REQUIRE(savedAnimation != nullptr);
  KIMIA_REQUIRE(savedAnimation->meshFile == "animations/pleyer move/walk.fbx");
}

KIMIA_TEST(studio_control_targets_one_character_and_survives_serialization) {
  WorldEditor editor;
  streetWorld(editor);
  std::string error;
  const std::string first = editor.importModel("Tests/assets/skinned_bar.fbx", 1.0, error);
  const std::string second = editor.importModel("Tests/assets/skinned_bar.fbx", 1.0, error);
  KIMIA_REQUIRE(!first.empty() && !second.empty());

  const std::string saved = ask(editor, "/api/set-control",
                                {{"control", "kick"},
                                 {"key", "k"},
                                 {"clipfile", "Tests/assets/skinned_bar.fbx"},
                                 {"clip", "Bend"},
                                 {"target", second}});
  KIMIA_REQUIRE(has(saved, "\"ok\":true"));
  const std::string controls = ask(editor, "/api/controls");
  KIMIA_REQUIRE(has(controls, "\"target\":\"" + second + "\""));

  KIMIA_REQUIRE(has(ask(editor, "/api/do", {{"control", "kick"}}), "\"ok\":true"));
  KIMIA_REQUIRE(editor.playingAnimations().size() == 1U);
  kimia::MeshData posed;
  KIMIA_REQUIRE(editor.posedMesh(second, posed));
  KIMIA_REQUIRE(!editor.posedMesh(first, posed));

  std::string worldText;
  KIMIA_REQUIRE(kimia::WorldIO::save(editor.world(), worldText));
  kimia::WorldData reloaded;
  KIMIA_REQUIRE(kimia::WorldIO::load(worldText, reloaded, error));
  const kimia::Control* control = reloaded.input.find("kick");
  KIMIA_REQUIRE(control != nullptr);
  KIMIA_REQUIRE(control->target == second);
}

KIMIA_TEST(studio_ai_endpoint_shows_role_target_action_and_score) {
  // The debug view phase 6 asks for: every computer player with its role, the
  // point it is running to, the action it chose with the ball and the score it
  // won with. Without this, "the AI plays better" is unfalsifiable.
  WorldEditor editor;
  streetWorld(editor);
  for (kimia::usize i = 0; i < editor.profileCount(); ++i) {
    if (editor.profileAt(i).name != "street") continue;
    kimia::GameProfile profile = editor.profileAt(i);
    profile.aiSkill = 0.7;
    editor.createWorld(profile);
    break;
  }
  editor.setPlayerPosition(Vec3{0.0, 0.5, 0.0});
  editor.setMoveInput(0.0, 0.0);
  editor.update(1.0 / 60.0);  // one step so the squads really exist

  const std::string response = ask(editor, "/api/ai");
  KIMIA_REQUIRE(has(response, "\"players\":["));
  KIMIA_REQUIRE(has(response, "\"role\":\""));
  KIMIA_REQUIRE(has(response, "\"action\":\""));
  KIMIA_REQUIRE(has(response, "\"score\":"));
  KIMIA_REQUIRE(has(response, "\"shoot\":"));
  KIMIA_REQUIRE(has(response, "\"pass\":"));
  KIMIA_REQUIRE(has(response, "\"carry\":"));
  KIMIA_REQUIRE(has(response, "\"targetX\":"));
  // The pose fields travel with the rest (0.31): whatever gait a player is
  // reported in, the panel can say which clip is playing for it and how fast,
  // which is the same pair the frame poses the model with.
  KIMIA_REQUIRE(has(response, "\"gait\":"));
  KIMIA_REQUIRE(has(response, "\"gaitBlend\":"));
  KIMIA_REQUIRE(has(response, "\"clip\":"));
  KIMIA_REQUIRE(has(response, "\"clipSpeed\":"));
  // One entry per squad member, and the human is in there too (as IDLE): the
  // view shows the whole pitch, not a filtered subset.
  kimia::usize entries = 0U;
  kimia::usize at = 0U;
  while ((at = response.find("\"role\":", at)) != std::string::npos) {
    ++entries;
    at += 7U;
  }
  KIMIA_REQUIRE(entries == editor.squadCount());
}

KIMIA_TEST(studio_surface_endpoint_lists_and_sets_the_pitch_material) {
  // The material is content the editor has to be able to change at runtime —
  // a dropdown that cannot be set is a screenshot, not a feature.
  WorldEditor editor;
  streetWorld(editor);
  const std::string initial = ask(editor, "/api/surface");
  KIMIA_REQUIRE(has(initial, "\"surface\":\"grass\""));
  KIMIA_REQUIRE(has(initial, "\"grip\":1.000000"));
  // The list comes from the engine, so the page never hard-codes it.
  for (const char* name : {"grass", "asphalt", "concrete", "metal", "wood", "rubber", "sand"}) {
    KIMIA_REQUIRE(has(initial, std::string("\"") + name + "\""));
  }
  const std::string set = ask(editor, "/api/surface", {{"name", "asphalt"}});
  KIMIA_REQUIRE(has(set, "\"surface\":\"asphalt\""));
  KIMIA_REQUIRE(has(set, "\"grip\":0.620000"));
  KIMIA_REQUIRE(editor.profile().surface == kimia::SurfaceKind::Asphalt);
  // It reaches the physics without a restart: the world's ground material is
  // the one the profile names.
  KIMIA_REQUIRE(editor.physicsSurfaceMaterial().grip < 1.0);
  const std::string again = ask(editor, "/api/surface");
  KIMIA_REQUIRE(has(again, "\"surface\":\"asphalt\""));
  // A name that is not a material is refused, and changes nothing.
  const std::string bad = ask(editor, "/api/surface", {{"name", "lava"}});
  KIMIA_REQUIRE(has(bad, "\"error\""));
  KIMIA_REQUIRE(editor.profile().surface == kimia::SurfaceKind::Asphalt);
  // Back to the neutral material.
  ask(editor, "/api/surface", {{"name", "grass"}});
  KIMIA_REQUIRE(editor.physicsSurfaceMaterial().grip == 1.0);
}

KIMIA_TEST(studio_bone_endpoint_returns_local_and_world_xz) {
  WorldEditor editor;
  streetWorld(editor);
  std::string error;
  const std::string name = editor.importModel("Tests/assets/spider.obj", 1.0, error);
  KIMIA_REQUIRE(!name.empty());
  kimia::RigBone bone;
  bone.name = "muzzle";
  bone.from = Vec3{0.0, 1.0, 0.0};
  bone.to = Vec3{0.0, 2.0, 0.0};
  KIMIA_REQUIRE(editor.setEntityBone(name, bone));
  KIMIA_REQUIRE(editor.setEntityTransform(name, Vec3{2.0, 0.0, 3.0}, Vec3{1.0, 1.0, 1.0}));
  const std::string response = ask(editor, "/api/bones", {{"name", name}, {"bone", "muzzle"}});
  KIMIA_REQUIRE(has(response, "\"local\":[0.000000,1.500000,0.000000]"));
  KIMIA_REQUIRE(has(response, "\"world\":[2.000000,1.500000,3.000000]"));
  KIMIA_REQUIRE(has(response, "\"x\":2.000000"));
  KIMIA_REQUIRE(has(response, "\"z\":3.000000"));
}

KIMIA_TEST(studio_contact_endpoint_reports_and_switches_contact_play) {
  // Same shape as /api/surface: reading tells you what the world is doing, and
  // setting it takes effect without a restart.
  WorldEditor editor;
  streetWorld(editor);
  KIMIA_REQUIRE(has(ask(editor, "/api/contact"), "\"contact\":false"));
  KIMIA_REQUIRE(has(ask(editor, "/api/contact", {{"on", "1"}}), "\"contact\":true"));
  KIMIA_REQUIRE(editor.contactPlay());
  KIMIA_REQUIRE(editor.characterMotion(kimia::kPrimaryCharacter) == kimia::CharacterMotion::Physics);
  KIMIA_REQUIRE(has(ask(editor, "/api/contact", {{"on", "0"}}), "\"contact\":false"));
  KIMIA_REQUIRE(!editor.contactPlay());
  // A value that is not 0 or 1 is refused, not guessed at.
  KIMIA_REQUIRE(ask(editor, "/api/contact", {{"on", "sometimes"}}).find("\"error\"") != std::string::npos);
}

KIMIA_TEST(studio_density_fits_an_auto_mass_body_and_reports_its_metadata) {
  WorldEditor editor;
  streetWorld(editor);
  ask(editor, "/api/bring-in", {{"file", "Tests/assets/spider.obj"}, {"size", "1"}});
  KIMIA_REQUIRE(has(ask(editor, "/api/fit-body",
                        {{"name", "Model_1"}, {"kind", "dynamic"}, {"mass", "0"}, {"density", "600"}}),
                    "\"ok\":true"));
  KIMIA_REQUIRE(has(ask(editor, "/api/dossier", {{"name", "Model_1"}}), "\"density\":600"));
  KIMIA_REQUIRE(editor.crateMassKg("Model_1") > 0.0);
  const kimia::f64 mass = editor.crateMassKg("Model_1");
  for (const std::string& invalid : {std::string("-1"), std::string("nan"), std::string("inf"),
                                     std::string("600junk"), std::string("1000001")}) {
    KIMIA_REQUIRE(has(ask(editor, "/api/fit-body",
                          {{"name", "Model_1"}, {"kind", "dynamic"}, {"mass", "0"}, {"density", invalid}}),
                      "\"ok\":false"));
    KIMIA_REQUIRE(editor.crateMassKg("Model_1") == mass);
  }
}

KIMIA_TEST(studio_game_ai_mode_requires_model_and_refuses_network_play) {
  WorldEditor editor;
  streetWorld(editor);
  KIMIA_REQUIRE(has(ask(editor, "/api/game/ai"), "\"mode\":\"code\""));
  KIMIA_REQUIRE(has(ask(editor, "/api/game/ai"), "\"modelLoaded\":false"));
  KIMIA_REQUIRE(has(ask(editor, "/api/game/ai"), "\"positionModelLoaded\":false"));
  KIMIA_REQUIRE(has(ask(editor, "/api/game/ai/set", {{"mode", "neural"}}), "\"ok\":false"));
  KIMIA_REQUIRE(has(ask(editor, "/api/game/ai/set", {{"mode", "garbage"}}), "\"ok\":false"));
  kimia::NeuralPolicy policy;
  KIMIA_REQUIRE(editor.setNeuralPolicy(policy));
  KIMIA_REQUIRE(has(ask(editor, "/api/game/ai/set", {{"mode", "neural"}}), "\"mode\":\"neural\""));
  KIMIA_REQUIRE(has(ask(editor, "/api/ai"), "\"mode\":\"neural\""));
  KIMIA_REQUIRE(has(ask(editor, "/api/ai"), "\"probabilities\":["));
  KIMIA_REQUIRE(has(ask(editor, "/api/ai"), "\"positionNeural\":false"));
  KIMIA_REQUIRE(policy.setPositionWeights({}) && editor.setNeuralPolicy(policy));
  KIMIA_REQUIRE(has(ask(editor, "/api/game/ai"), "\"positionModelLoaded\":true"));
  KIMIA_REQUIRE(has(ask(editor, "/api/ai"), "\"positionProbabilities\":["));
  KIMIA_REQUIRE(has(kimia::studio::handleApi(editor, "/api/game/ai", {}, true), "\"network\":true"));
  KIMIA_REQUIRE(has(kimia::studio::handleApi(editor, "/api/game/ai/set", {{"mode", "neural"}}, true), "\"ok\":false"));
  editor.setNetSeat(0);
  KIMIA_REQUIRE(has(ask(editor, "/api/game/ai"), "\"network\":true"));
  KIMIA_REQUIRE(has(ask(editor, "/api/game/ai"), "\"mode\":\"code\""));
  KIMIA_REQUIRE(has(ask(editor, "/api/game/ai/set", {{"mode", "neural"}}), "\"ok\":false"));
}

KIMIA_TEST(studio_architecture_wall_creates_real_scene_geometry_and_rejects_bad_input) {
  WorldEditor editor; streetWorld(editor);
  const auto before = editor.entityNames().size();
  const std::string bad = ask(editor, "/api/architecture/wall", {{"x1","0"},{"z1","0"},{"x2","nan"},{"z2","4"},{"base","0"},{"height","3"},{"thickness","0.2"}});
  KIMIA_REQUIRE(has(bad,"\"ok\":false") && editor.entityNames().size()==before);
  const std::string zero = ask(editor, "/api/architecture/wall", {{"x1","0"},{"z1","0"},{"x2","0"},{"z2","0"},{"base","0"},{"height","3"},{"thickness","0.2"}});
  KIMIA_REQUIRE(has(zero,"\"ok\":false") && editor.entityNames().size()==before);
  const std::string made=ask(editor,"/api/architecture/wall",{{"x1","1"},{"z1","2"},{"x2","4"},{"z2","6"},{"base","-2"},{"height","3"},{"thickness","0.2"}});
  KIMIA_REQUIRE(has(made,"\"ok\":true") && has(made,"\"length\":5.000000"));
  KIMIA_REQUIRE(editor.entityNames().size()==before+1U);
  const auto* e=editor.entity(editor.selectedName());KIMIA_REQUIRE(e != nullptr);
  KIMIA_REQUIRE(near(e->transform.position.x,2.5,1e-12) && near(e->transform.position.y,-0.5,1e-12));
  KIMIA_REQUIRE(near(e->transform.scale.x,5.0,1e-12) && near(e->transform.scale.y,3.0,1e-12));
  const auto dir=e->transform.rotation.rotate({1,0,0});
  KIMIA_REQUIRE(near(dir.x,0.6,1e-12) && near(dir.z,0.8,1e-12));
}

KIMIA_TEST(studio_architecture_box_and_transform_validate_before_edit) {
  WorldEditor editor; streetWorld(editor);
  Params values{{"px","3"},{"py","1"},{"pz","-4"},{"sx","2"},{"sy","0.2"},{"sz","3"},
                {"rx","0"},{"ry","30"},{"rz","0"},{"r","0.2"},{"g","0.3"},{"b","0.4"}};
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/box",values),"\"ok\":true"));
  const std::string name=editor.selectedName();const auto* object=editor.entity(name);KIMIA_REQUIRE(object!=nullptr);
  KIMIA_REQUIRE(near(object->transform.position.x,3,1e-12) && near(object->transform.scale.y,0.2,1e-12));
  values["name"]=name;values["px"]="99";values["sy"]="0";
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/transform",values),"\"ok\":false"));
  KIMIA_REQUIRE(near(editor.entity(name)->transform.position.x,3,1e-12));
  values["sy"]="1";values["r"]="1.0junk";
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/transform",values),"\"ok\":false"));
  KIMIA_REQUIRE(near(editor.entity(name)->transform.position.x,3,1e-12));
  values["r"]="0.8";KIMIA_REQUIRE(has(ask(editor,"/api/architecture/transform",values),"\"ok\":true"));
  KIMIA_REQUIRE(near(editor.entity(name)->transform.position.x,99,1e-12));
}

KIMIA_TEST(studio_architecture_world_save_and_load) {
  WorldEditor editor; streetWorld(editor);
  const auto path=(std::filesystem::temp_directory_path()/"kimia-architecture-studio-test.kimia").string();
  std::filesystem::remove(path);editor.setWorldPath(path);
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/wall",{{"x1","0"},{"z1","0"},{"x2","2"},{"z2","0"},{"base","0"},{"height","3"},{"thickness","0.2"}}),"\"ok\":true"));
  const auto count=editor.entityNames().size();
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/save"),"\"ok\":true"));
  KIMIA_REQUIRE(editor.deleteEntity(editor.selectedName()));
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/load"),"\"ok\":true"));
  KIMIA_REQUIRE(editor.entityNames().size()==count);
  std::filesystem::remove(path);
}

KIMIA_TEST(studio_architecture_pixel_pick_and_export) {
  WorldEditor editor; streetWorld(editor);
  kimia::pick::Viewport view; view.width=800; view.height=600; view.eye={0,10,10};
  view.view=kimia::Mat4::lookAt(view.eye,{0,0,0},{0,1,0});
  view.projection=kimia::Mat4::perspective(1.0,800.0/600.0,0.1,100.0);
  editor.setViewport(view);
  const auto point=ask(editor,"/api/architecture/point",{{"x","400"},{"y","300"},{"elevation","0"},{"grid","0.25"}});
  KIMIA_REQUIRE(has(point,"\"ok\":true") && has(point,"\"point\":[0.000000,0.000000,0.000000]"));
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/point",{{"x","-2"},{"y","300"},{"elevation","0"},{"grid","0"}}),"\"ok\":false"));
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/point",{{"x","nan"},{"y","300"},{"elevation","0"},{"grid","0"}}),"\"ok\":false"));
  const auto exported=ask(editor,"/api/architecture/export");
  KIMIA_REQUIRE(has(exported,"\"ok\":true") && has(exported,"# KIMIA scene") && has(exported,"Ground"));
  KIMIA_REQUIRE(kimia::studio::architecturePage().find("/frame.jpg") != std::string::npos);
}

KIMIA_TEST(studio_architecture_wall_opening_builds_real_parts_atomically) {
  WorldEditor editor; streetWorld(editor);
  const usize before=editor.entityNames().size();
  Params p{{"x1","0"},{"z1","0"},{"x2","6"},{"z2","0"},{"base","0"},
           {"height","3"},{"thickness","0.2"},{"openingWidth","2"},{"openingHeight","1.5"},
           {"sill","1"},{"offset","3"}};
  Params invalid=p; invalid["openingWidth"]="8";
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/opening",invalid),"\"ok\":false"));
  KIMIA_REQUIRE(editor.entityNames().size()==before);
  const auto result=ask(editor,"/api/architecture/opening",p);
  KIMIA_REQUIRE(has(result,"\"ok\":true") && has(result,"\"names\":["));
  KIMIA_REQUIRE(editor.entityNames().size()==before+4U);
  const auto* left=editor.entity("Cube"); const auto* right=editor.entity("Cube_2");
  const auto* lower=editor.entity("Cube_3"); const auto* upper=editor.entity("Cube_4");
  KIMIA_REQUIRE(left && right && lower && upper);
  KIMIA_REQUIRE(near(left->transform.position.x,1,1e-9) && near(left->transform.scale.x,2,1e-9));
  KIMIA_REQUIRE(near(right->transform.position.x,5,1e-9) && near(right->transform.scale.x,2,1e-9));
  KIMIA_REQUIRE(near(lower->transform.position.y,.5,1e-9) && near(lower->transform.scale.y,1,1e-9));
  KIMIA_REQUIRE(near(upper->transform.position.y,2.75,1e-9) && near(upper->transform.scale.y,.5,1e-9));
  // Door touches the ground and has no bottom piece.
  p["sill"]="0"; p["openingHeight"]="2";
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/opening",p),"\"ok\":true"));
  KIMIA_REQUIRE(editor.entityNames().size()==before+7U);
}

KIMIA_TEST(studio_architecture_curve_is_a_validated_series_of_real_segments) {
  WorldEditor editor; streetWorld(editor); const usize n=editor.entityNames().size();
  Params p{{"x1","0"},{"z1","0"},{"x2","4"},{"z2","0"},{"cx","2"},{"cz","2"},
           {"base","1"},{"height","3"},{"thickness","0.2"},{"segments","4"}};
  Params invalid=p;invalid["segments"]="4.5";
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/curve",invalid),"\"ok\":false"));
  KIMIA_REQUIRE(editor.entityNames().size()==n);
  const auto result=ask(editor,"/api/architecture/curve",p);
  KIMIA_REQUIRE(has(result,"\"ok\":true") && editor.entityNames().size()==n+4U);
  const auto* first=editor.entity("Cube");const auto* last=editor.entity("Cube_4");
  KIMIA_REQUIRE(first && last);
  // Quadratic Bezier first chord: (0,0) to (1,0.75).
  KIMIA_REQUIRE(near(first->transform.position.x,.5,1e-9) && near(first->transform.position.z,.375,1e-9));
  KIMIA_REQUIRE(near(first->transform.scale.x,1.25,1e-9) && near(first->transform.position.y,2.5,1e-9));
  KIMIA_REQUIRE(near(last->transform.position.x,3.5,1e-9) && near(last->transform.position.z,.375,1e-9));
  const auto dir=first->transform.rotation.rotate({1,0,0});
  KIMIA_REQUIRE(near(dir.x,.8,1e-9) && near(dir.z,.6,1e-9));
}

KIMIA_TEST(studio_architecture_stairs_create_steps_and_reject_bad_counts) {
  WorldEditor editor; streetWorld(editor); const usize n=editor.entityNames().size();
  Params p{{"x1","0"},{"z1","0"},{"x2","4"},{"z2","0"},{"base","-1"},
           {"rise","2"},{"width","1.2"},{"steps","4"}};
  Params invalid=p;invalid["steps"]="129";
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/stairs",invalid),"\"ok\":false"));
  KIMIA_REQUIRE(editor.entityNames().size()==n);
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/stairs",p),"\"ok\":true"));
  KIMIA_REQUIRE(editor.entityNames().size()==n+4U);
  const auto* first=editor.entity("Cube");const auto* last=editor.entity("Cube_4");
  KIMIA_REQUIRE(first && last);
  KIMIA_REQUIRE(near(first->transform.position.x,.5,1e-9) && near(first->transform.scale.y,.5,1e-9));
  KIMIA_REQUIRE(near(first->transform.position.y,-.75,1e-9));
  KIMIA_REQUIRE(near(last->transform.position.x,3.5,1e-9) && near(last->transform.position.y,0,1e-9));
  KIMIA_REQUIRE(near(last->transform.scale.y,2,1e-9) && near(last->transform.scale.z,1.2,1e-9));
}

KIMIA_TEST(studio_architecture_material_validates_and_survives_save) {
  WorldEditor editor; streetWorld(editor);
  Params p{{"px","0"},{"py","1"},{"pz","0"},{"sx","1"},{"sy","2"},{"sz","1"},
           {"rx","0"},{"ry","0"},{"rz","0"},{"r","0.5"},{"g","0.6"},{"b","0.7"}};
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/box",p),"\"ok\":true"));
  const std::string name=editor.selectedName();
  p["name"]=name;p["roughness"]="0.25";p["metallic"]="0.8";p["px"]="3";
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/transform",p),"\"ok\":true"));
  KIMIA_REQUIRE(near(editor.entity(name)->roughness,.25,1e-9) && near(editor.entity(name)->metallic,.8,1e-9));
  const auto dossier=ask(editor,"/api/dossier",{{"name",name}});
  KIMIA_REQUIRE(has(dossier,"\"roughness\":0.250000") && has(dossier,"\"metallic\":0.800000"));
  p["metallic"]="2";p["px"]="20";
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/transform",p),"\"ok\":false"));
  KIMIA_REQUIRE(near(editor.entity(name)->transform.position.x,3,1e-9));
  std::string encoded, error; kimia::WorldData restored;
  KIMIA_REQUIRE(kimia::WorldIO::save(editor.world(),encoded));
  KIMIA_REQUIRE(kimia::WorldIO::load(encoded,restored,error));
  const auto* object=restored.scene.get(restored.scene.find(name));KIMIA_REQUIRE(object);
  KIMIA_REQUIRE(near(object->roughness,.25,1e-9) && near(object->metallic,.8,1e-9));
}

KIMIA_TEST(studio_architecture_material_reaches_real_render_scene) {
  WorldEditor editor;streetWorld(editor);
  const auto name=editor.createObject("cube",{0,0,0});KIMIA_REQUIRE(!name.empty());
  KIMIA_REQUIRE(editor.setEntityColor(name,{.123,.456,.789}));
  KIMIA_REQUIRE(editor.setEntityMaterial(name,.17,.82));
  KIMIA_REQUIRE(!editor.setEntityMaterial(name,-.1,.5));
  KIMIA_REQUIRE(!editor.setEntityMaterial(name,.1,1.01));
  kimia::RenderSceneBuilder builder(editor.assetManager());kimia::RenderScene scene;builder.build(editor,scene);
  bool found=false;
  for (const auto& object : scene.objects) {
    if (near(object.color.x,.123,1e-12) && near(object.color.y,.456,1e-12) && near(object.color.z,.789,1e-12)) {
      KIMIA_REQUIRE(near(object.roughness,.17,1e-12) && near(object.metallic,.82,1e-12));
      found=true;
    }
  }
  KIMIA_REQUIRE(found);
}

KIMIA_TEST(studio_architecture_assembly_group_moves_deletes_and_persists) {
  WorldEditor editor; streetWorld(editor); const usize before=editor.entityNames().size();
  Params p{{"x1","0"},{"z1","0"},{"x2","4"},{"z2","0"},{"base","0"},
           {"rise","2"},{"width","1"},{"steps","4"}};
  auto made=ask(editor,"/api/architecture/stairs",p);
  KIMIA_REQUIRE(has(made,"\"group\":\"architecture_group_"));
  const auto* first=editor.entity("Cube");KIMIA_REQUIRE(first && first->tags.size()==1U);
  const std::string group=first->tags[0];
  KIMIA_REQUIRE(editor.entity("Cube_4")->hasTag(group));
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/group",{{"group",group}}),"\"names\":["));
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/group-move",{{"group",group},{"dx","nan"},{"dy","0"},{"dz","0"}}),"\"ok\":false"));
  KIMIA_REQUIRE(near(editor.entity("Cube")->transform.position.x,.5,1e-9));
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/group-move",{{"group",group},{"dx","3"},{"dy","-1"},{"dz","2"}}),"\"ok\":true"));
  KIMIA_REQUIRE(near(editor.entity("Cube")->transform.position.x,3.5,1e-9));
  KIMIA_REQUIRE(near(editor.entity("Cube_4")->transform.position.z,2,1e-9));
  std::string text,error;kimia::WorldData data;
  KIMIA_REQUIRE(kimia::WorldIO::save(editor.world(),text) && kimia::WorldIO::load(text,data,error));
  KIMIA_REQUIRE(data.scene.get(data.scene.find("Cube"))->hasTag(group));
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/group-delete",{{"group",group}}),"\"ok\":true"));
  KIMIA_REQUIRE(editor.entityNames().size()==before);
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/group-delete",{{"group",group}}),"\"ok\":false"));
}

KIMIA_TEST(studio_architecture_groups_do_not_merge_after_first_member_is_deleted) {
  WorldEditor editor;streetWorld(editor);
  const Params p{{"x1","0"},{"z1","0"},{"x2","2"},{"z2","0"},{"base","0"},{"rise","1"},{"width","1"},{"steps","2"}};
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/stairs",p),"\"ok\":true"));
  const auto firstGroup=editor.entity("Cube")->tags[0];
  KIMIA_REQUIRE(editor.deleteEntity("Cube"));
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/stairs",p),"\"ok\":true"));
  const auto secondGroup=editor.entity("Cube")->tags[0];
  KIMIA_REQUIRE(firstGroup != secondGroup);
  KIMIA_REQUIRE(editor.addEntityTag("Ground",secondGroup));
  const usize count=editor.entityNames().size();
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/group-delete",{{"group",secondGroup}}),"\"ok\":false"));
  KIMIA_REQUIRE(editor.entityNames().size()==count && editor.entity("Ground") != nullptr);
}

KIMIA_TEST(architecture_engine_plans_and_creates_without_studio_or_http) {
  kimia::architecture::CurveSpec spec;
  spec.start={0,0,0}; spec.end={4,0,0}; spec.control={2,0,2};
  spec.base=1;spec.height=3;spec.thickness=.2;spec.segments=4;
  std::vector<kimia::architecture::Part> parts;std::string error;
  KIMIA_REQUIRE(kimia::architecture::planCurve(spec,parts,error));
  KIMIA_REQUIRE(parts.size()==4U && near(parts.front().position.z,.375,1e-9));
  WorldEditor editor;streetWorld(editor);kimia::architecture::Assembly made;
  KIMIA_REQUIRE(kimia::architecture::createAssembly(editor,parts,made,error));
  KIMIA_REQUIRE(made.names.size()==4U && editor.entity(made.names.front())->hasTag(made.group));
  spec.segments=129;KIMIA_REQUIRE(!kimia::architecture::planCurve(spec,parts,error));
  KIMIA_REQUIRE(parts.empty());
}

KIMIA_TEST(editor_scene_history_undo_redo_creation_deletion_and_conflict) {
  WorldEditor editor;streetWorld(editor);const usize count=editor.entityNames().size();
  auto first=editor.beginSceneEdit();const auto name=editor.createObject("cube",{0,0,0});
  const auto firstId=editor.world().scene.find(name);KIMIA_REQUIRE(editor.commitSceneEdit(std::move(first)));
  KIMIA_REQUIRE(editor.canUndoSceneEdit());std::string error;
  KIMIA_REQUIRE(editor.undoSceneEdit(error) && editor.entityNames().size()==count);
  KIMIA_REQUIRE(editor.redoSceneEdit(error) && editor.entityNames().size()==count+1U);
  KIMIA_REQUIRE(editor.world().scene.find(name)==firstId);
  auto deleted=editor.beginSceneEdit();KIMIA_REQUIRE(editor.deleteEntity(name));
  KIMIA_REQUIRE(editor.commitSceneEdit(std::move(deleted)));
  KIMIA_REQUIRE(editor.undoSceneEdit(error) && editor.entity(name));
  KIMIA_REQUIRE(editor.undoSceneEdit(error) && editor.entity(name)==nullptr);
  auto branched=editor.beginSceneEdit();const auto newName=editor.createObject("cube",{0,0,0});
  KIMIA_REQUIRE(editor.world().scene.find(newName)>firstId);
  KIMIA_REQUIRE(editor.commitSceneEdit(std::move(branched)) && !editor.canRedoSceneEdit());
  KIMIA_REQUIRE(editor.setEntityColor(newName,{.11,.22,.33})); // outside the transaction
  KIMIA_REQUIRE(!editor.undoSceneEdit(error)); // do not overwrite an out-of-band edit
  KIMIA_REQUIRE(editor.entity(newName)->color.x==.11);
}

KIMIA_TEST(studio_history_tracks_architecture_and_group_as_single_operations) {
  WorldEditor editor;streetWorld(editor);const usize count=editor.entityNames().size();
  Params p{{"x1","0"},{"z1","0"},{"x2","2"},{"z2","0"},{"base","0"},{"rise","1"},{"width","1"},{"steps","4"}};
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/stairs",p),"\"ok\":true"));
  KIMIA_REQUIRE(editor.entityNames().size()==count+4U);
  KIMIA_REQUIRE(has(ask(editor,"/api/history/undo"),"\"ok\":true"));KIMIA_REQUIRE(editor.entityNames().size()==count);
  KIMIA_REQUIRE(has(ask(editor,"/api/history/redo"),"\"ok\":true"));KIMIA_REQUIRE(editor.entityNames().size()==count+4U);
  const std::string group=editor.entity("Cube")->tags[0];
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/group-delete",{{"group",group}}),"\"ok\":true"));
  KIMIA_REQUIRE(editor.entityNames().size()==count);
  KIMIA_REQUIRE(has(ask(editor,"/api/history/undo"),"\"ok\":true"));
  KIMIA_REQUIRE(editor.entityNames().size()==count+4U && editor.entity("Cube")->hasTag(group));
}

KIMIA_TEST(scene_history_bounds_depth_preserves_noop_and_rejects_precise_external_changes) {
  WorldEditor editor;streetWorld(editor);const auto name=editor.createObject("cube",{0,0,0});
  for (int i=0;i<35;++i) {
    auto tx=editor.beginSceneEdit();
    KIMIA_REQUIRE(editor.setEntityTransform(name,{static_cast<kimia::f64>(i+1),1,0},{1,1,1}));
    KIMIA_REQUIRE(editor.commitSceneEdit(std::move(tx)));
  }
  std::string error;int undos=0;while(editor.undoSceneEdit(error)) ++undos;
  KIMIA_REQUIRE(undos==32 && editor.entity(name)->transform.position.x==3);
  KIMIA_REQUIRE(editor.canRedoSceneEdit());
  auto noop=editor.beginSceneEdit();KIMIA_REQUIRE(!editor.commitSceneEdit(std::move(noop)));
  KIMIA_REQUIRE(editor.canRedoSceneEdit());
  KIMIA_REQUIRE(editor.redoSceneEdit(error));
  const auto pos=editor.entity(name)->transform.position;
  KIMIA_REQUIRE(editor.setEntityTransform(name,{pos.x+1e-12,pos.y,pos.z},{1,1,1}));
  KIMIA_REQUIRE(!editor.undoSceneEdit(error));
  KIMIA_REQUIRE(near(editor.entity(name)->transform.position.x,pos.x+1e-12,1e-15));
}

KIMIA_TEST(studio_history_failed_edits_preserve_redo_and_loading_clears_history) {
  WorldEditor editor;streetWorld(editor);const auto path=(std::filesystem::temp_directory_path()/"kimia-history-studio-test.kimia").string();
  std::filesystem::remove(path);editor.setWorldPath(path);
  const Params wall{{"x1","0"},{"z1","0"},{"x2","2"},{"z2","0"},{"base","0"},{"height","3"},{"thickness","0.2"}};
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/save"),"\"ok\":true"));
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/wall",wall),"\"ok\":true"));
  KIMIA_REQUIRE(has(ask(editor,"/api/history/undo"),"\"ok\":true"));
  auto bad=wall;bad["height"]="nan";KIMIA_REQUIRE(has(ask(editor,"/api/architecture/wall",bad),"\"ok\":false"));
  KIMIA_REQUIRE(has(ask(editor,"/api/history/state"),"\"redo\":true"));
  KIMIA_REQUIRE(has(ask(editor,"/api/history/redo"),"\"ok\":true"));
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/load"),"\"ok\":true"));
  KIMIA_REQUIRE(has(ask(editor,"/api/history/state"),"\"undo\":false,\"redo\":false"));
  std::filesystem::remove(path);
}

KIMIA_TEST(architecture_group_existing_entities_is_atomic_and_undoable) {
  WorldEditor editor;streetWorld(editor);
  const auto a=editor.createObject("cube",{0,0,0}),b=editor.createObject("cube",{2,0,0});
  Params invalid{{"count","2"},{"name0",a},{"name1","missing"}};
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/group-create",invalid),"\"ok\":false"));
  KIMIA_REQUIRE(editor.entity(a)->tags.empty());
  Params values{{"count","2"},{"name0",a},{"name1",b}};
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/group-create",values),"\"ok\":true"));
  KIMIA_REQUIRE(editor.entity(a)->tags.size()==1U && editor.entity(b)->hasTag(editor.entity(a)->tags[0]));
  const std::string group=editor.entity(a)->tags[0];
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/group-create",values),"\"ok\":false"));
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/group-ungroup",{{"group",group}}),"\"ok\":true"));
  KIMIA_REQUIRE(!editor.entity(a)->hasTag(group) && !editor.entity(b)->hasTag(group));
  KIMIA_REQUIRE(has(ask(editor,"/api/history/undo"),"\"ok\":true"));
  KIMIA_REQUIRE(editor.entity(a)->hasTag(group) && editor.entity(b)->hasTag(group));
  KIMIA_REQUIRE(has(ask(editor,"/api/history/undo"),"\"ok\":true"));
  KIMIA_REQUIRE(editor.entity(a)->tags.empty() && editor.entity(b)->tags.empty());
}

KIMIA_TEST(architecture_cuts_existing_plain_wall_without_losing_material_and_is_undoable) {
  WorldEditor editor;streetWorld(editor);
  const auto name=editor.createObject("cube",{0,0,0});
  KIMIA_REQUIRE(editor.setEntityTransform(name,{4,2,3},{6,3,.2}));
  KIMIA_REQUIRE(editor.setEntityEulerDegrees(name,{0,90,0}));
  KIMIA_REQUIRE(editor.setEntityColor(name,{.2,.4,.6}));KIMIA_REQUIRE(editor.setEntityMaterial(name,.25,.8));
  Params values{{"name",name},{"openingWidth","2"},{"openingHeight","1.5"},{"sill","1"},{"offset","3"}};
  auto bad=values;bad["openingWidth"]="9";
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/cut-opening",bad),"\"ok\":false") && editor.entity(name));
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/cut-opening",values),"\"ok\":true"));
  KIMIA_REQUIRE(editor.entity(name)==nullptr);
  const auto made=editor.selectedName();const auto* part=editor.entity(made);KIMIA_REQUIRE(part);
  KIMIA_REQUIRE(near(part->color.x,.2,1e-9) && near(part->roughness,.25,1e-9) && near(part->metallic,.8,1e-9));
  KIMIA_REQUIRE(part->tags.size()==1U);
  KIMIA_REQUIRE(has(ask(editor,"/api/history/undo"),"\"ok\":true"));
  KIMIA_REQUIRE(editor.entity(name) && near(editor.entity(name)->transform.scale.x,6,1e-9));
  KIMIA_REQUIRE(has(ask(editor,"/api/history/redo"),"\"ok\":true") && !editor.entity(name));
}

KIMIA_TEST(architecture_cut_opening_refuses_tilted_or_component_bearing_objects) {
  WorldEditor editor;streetWorld(editor);const auto name=editor.createObject("cube",{0,0,0});
  KIMIA_REQUIRE(editor.setEntityTransform(name,{0,1,0},{4,3,.2}));
  Params p{{"name",name},{"openingWidth","1"},{"openingHeight","2"},{"sill","0"},{"offset","2"}};
  const usize count=editor.entityNames().size();
  KIMIA_REQUIRE(editor.setEntityEulerDegrees(name,{10,0,0}));
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/cut-opening",p),"\"ok\":false"));
  KIMIA_REQUIRE(editor.entityNames().size()==count && editor.entity(name));
  KIMIA_REQUIRE(editor.setEntityEulerDegrees(name,{0,0,0}));KIMIA_REQUIRE(editor.addEntityTag(name,"cover"));
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/cut-opening",p),"\"ok\":false"));
  KIMIA_REQUIRE(editor.entityNames().size()==count && editor.entity(name)->hasTag("cover"));
}

KIMIA_TEST(scene_history_skips_oversized_snapshots_without_blocking_the_edit) {
  kimia::Scene scene;kimia::EntityData data;data.name="large";data.tags.push_back(std::string(9U*1024U*1024U,'x'));
  const auto id=scene.create(data);kimia::SceneHistory history;
  auto edit=history.begin(scene);scene.get(id)->color={.1,.2,.3};
  KIMIA_REQUIRE(!history.commit(std::move(edit),scene));
  KIMIA_REQUIRE(history.limited() && !history.canUndo(scene));
  KIMIA_REQUIRE(near(scene.get(id)->color.x,.1,1e-12));
}

KIMIA_TEST(studio_import_world_text_preserves_current_on_bad_input_and_keeps_path) {
  WorldEditor editor;streetWorld(editor);editor.setWorldPath("my-existing-project.kimia");
  const auto name=editor.createObject("cube",{0,0,0});
  std::string snapshot;KIMIA_REQUIRE(kimia::WorldIO::save(editor.world(),snapshot));
  KIMIA_REQUIRE(editor.deleteEntity(name));
  KIMIA_REQUIRE(has(kimia::studio::importWorldText(editor,"garbage"),"\"ok\":false"));
  KIMIA_REQUIRE(!editor.entity(name) && editor.worldPath()=="my-existing-project.kimia");
  KIMIA_REQUIRE(has(kimia::studio::importWorldText(editor,"# KIMIA scene v999\ne \"Bad\" mesh cube\n"),"\"ok\":false"));
  KIMIA_REQUIRE(!editor.entity(name));
  KIMIA_REQUIRE(has(kimia::studio::importWorldText(editor,snapshot),"\"ok\":true"));
  KIMIA_REQUIRE(editor.entity(name) && editor.worldPath()=="my-existing-project.kimia");
  KIMIA_REQUIRE(!editor.canUndoSceneEdit() && !editor.canRedoSceneEdit());
}

KIMIA_TEST(architecture_levels_persist_assign_and_preserve_geometry) {
  WorldEditor editor;streetWorld(editor);
  std::string level,error,below;
  KIMIA_REQUIRE(editor.createArchitectureLevel("طبقه همکف",.4,level,error));
  KIMIA_REQUIRE(editor.createArchitectureLevel("زیر زمین",-3.25,below,error));
  KIMIA_REQUIRE(level!=below && editor.architectureLevels().size()==2U);
  const auto a=editor.createObject("cube",{0,0,0}),b=editor.createObject("cube",{1,0,0});
  KIMIA_REQUIRE(editor.assignArchitectureLevel(level,{a,b},error));
  KIMIA_REQUIRE(editor.entity(a)->hasTag("architecture_level_"+level));
  KIMIA_REQUIRE(!editor.assignArchitectureLevel(below,{a,"missing"},error));
  KIMIA_REQUIRE(editor.entity(a)->hasTag("architecture_level_"+level));
  KIMIA_REQUIRE(editor.assignArchitectureLevel(below,{a},error));
  KIMIA_REQUIRE(!editor.entity(a)->hasTag("architecture_level_"+level));
  KIMIA_REQUIRE(editor.entity(a)->hasTag("architecture_level_"+below));
  std::string text;KIMIA_REQUIRE(kimia::WorldIO::save(editor.world(),text));kimia::WorldData loaded;
  KIMIA_REQUIRE(kimia::WorldIO::load(text,loaded,error));
  KIMIA_REQUIRE(loaded.architectureLevels.size()==2U && loaded.architectureLevels[1].name=="زیر زمین");
  KIMIA_REQUIRE(near(loaded.architectureLevels[1].elevation,-3.25,1e-12));
  KIMIA_REQUIRE(loaded.scene.get(loaded.scene.find(a))->hasTag("architecture_level_"+below));
  KIMIA_REQUIRE(editor.deleteArchitectureLevel(below,error));
  KIMIA_REQUIRE(editor.entity(a) && !editor.entity(a)->hasTag("architecture_level_"+below));
}

KIMIA_TEST(architecture_levels_api_batches_and_history_safely) {
  WorldEditor editor;streetWorld(editor);const auto a=editor.createObject("cube",{0,0,0});
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/level/create",{{"name","Ground floor"},{"elevation","0.4"}}),"\"ok\":true"));
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/levels"),"\"name\":\"Ground floor\""));
  const auto id=editor.architectureLevels()[0].id;
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/level/assign",{{"id",id},{"count","1"},{"name0",a}}),"\"ok\":true"));
  KIMIA_REQUIRE(editor.entity(a)->hasTag("architecture_level_"+id));
  KIMIA_REQUIRE(has(ask(editor,"/api/history/undo"),"\"ok\":true"));
  KIMIA_REQUIRE(!editor.entity(a)->hasTag("architecture_level_"+id));
  KIMIA_REQUIRE(has(ask(editor,"/api/history/redo"),"\"ok\":true"));
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/level/delete",{{"id",id}}),"\"ok\":true"));
  KIMIA_REQUIRE(editor.entity(a) && !editor.entity(a)->hasTag("architecture_level_"+id));
  KIMIA_REQUIRE(!editor.canUndoSceneEdit());
}

KIMIA_TEST(architecture_levels_validate_roundtrip_precision_and_malformed_files) {
  WorldEditor editor;streetWorld(editor);std::string id,error,text;
  KIMIA_REQUIRE(!editor.createArchitectureLevel("  ",0,id,error));
  KIMIA_REQUIRE(!editor.createArchitectureLevel("bad\nname",0,id,error));
  KIMIA_REQUIRE(!editor.createArchitectureLevel("one",std::numeric_limits<kimia::f64>::infinity(),id,error));
  const kimia::f64 elevation=1.000000000001;
  KIMIA_REQUIRE(editor.createArchitectureLevel("طبقه \\ شمال -",elevation,id,error));
  KIMIA_REQUIRE(kimia::WorldIO::save(editor.world(),text));kimia::WorldData loaded;
  KIMIA_REQUIRE(kimia::WorldIO::load(text,loaded,error));
  KIMIA_REQUIRE(loaded.architectureLevels.size()==1U && loaded.architectureLevels[0].name=="طبقه \\ شمال -");
  KIMIA_REQUIRE(loaded.architectureLevels[0].elevation==elevation);
  KIMIA_REQUIRE(!kimia::WorldIO::load(text+"\n# architecture-level "+id+" 2 duplicate\n",loaded,error));
  KIMIA_REQUIRE(!kimia::WorldIO::load("# KIMIA scene v1\n# architecture-level a nan bad\n",loaded,error));
  KIMIA_REQUIRE(!kimia::WorldIO::load("# KIMIA scene v1\n# architecture-level a 1 bad\\nname\n",loaded,error));
}

KIMIA_TEST(architecture_cut_opening_retains_level_membership) {
  WorldEditor editor;streetWorld(editor);std::string id,error;
  KIMIA_REQUIRE(editor.createArchitectureLevel("Floor",0,id,error));
  const auto wall=editor.createObject("cube",{0,0,0});
  KIMIA_REQUIRE(editor.setEntityTransform(wall,{0,1.5,0},{4,3,.2}));
  KIMIA_REQUIRE(editor.assignArchitectureLevel(id,{wall},error));
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/cut-opening",{{"name",wall},{"openingWidth","1"},
                    {"openingHeight","2"},{"sill","0"},{"offset","2"}}),"\"ok\":true"));
  const std::string tag="architecture_level_"+id;usize pieces=0;
  editor.world().scene.forEach([&](kimia::EntityHandle,const kimia::EntityData& entity){if(entity.hasTag(tag))++pieces;});
  KIMIA_REQUIRE(pieces==3U);
  KIMIA_REQUIRE(has(ask(editor,"/api/history/undo"),"\"ok\":true"));
  KIMIA_REQUIRE(editor.entity(wall) && editor.entity(wall)->hasTag(tag));
}

KIMIA_TEST(architecture_created_parts_join_selected_level_in_one_undoable_action) {
  WorldEditor editor;streetWorld(editor);std::string id,error;
  KIMIA_REQUIRE(editor.createArchitectureLevel("First",3,id,error));
  const usize before=editor.entityNames().size();
  Params wall{{"x1","0"},{"z1","0"},{"x2","4"},{"z2","0"},{"base","3"},{"height","3"},{"thickness","0.2"},{"level",id}};
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/wall",wall),"\"ok\":true"));
  KIMIA_REQUIRE(editor.entity(editor.selectedName())->hasTag("architecture_level_"+id));
  KIMIA_REQUIRE(has(ask(editor,"/api/history/undo"),"\"ok\":true") && editor.entityNames().size()==before);
  KIMIA_REQUIRE(has(ask(editor,"/api/history/redo"),"\"ok\":true"));
  Params curve{{"x1","0"},{"z1","0"},{"x2","4"},{"z2","0"},{"cx","2"},{"cz","2"},
               {"base","3"},{"height","3"},{"thickness","0.2"},{"segments","4"},{"level",id}};
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/curve",curve),"\"ok\":true"));
  usize inLevel=0;editor.world().scene.forEach([&](kimia::EntityHandle,const kimia::EntityData& e) {
    if(e.hasTag("architecture_level_"+id))++inLevel;
  });
  KIMIA_REQUIRE(inLevel==5U);
  curve["level"]="missing";const usize count=editor.entityNames().size();
  KIMIA_REQUIRE(has(ask(editor,"/api/architecture/curve",curve),"\"ok\":false"));
  KIMIA_REQUIRE(editor.entityNames().size()==count);
}

KIMIA_TEST(architecture_level_limits_and_import_failure_do_not_replace_world) {
  WorldEditor editor;streetWorld(editor);std::string id,error,text;
  KIMIA_REQUIRE(!editor.createArchitectureLevel("too high",1000001,id,error));
  KIMIA_REQUIRE(editor.createArchitectureLevel("safe",0,id,error));
  KIMIA_REQUIRE(kimia::WorldIO::save(editor.world(),text));
  const auto count=editor.entityNames().size();
  KIMIA_REQUIRE(!editor.loadWorldText(text+"\n# architecture-level "+id+" 2 duplicate\n",error));
  KIMIA_REQUIRE(editor.entityNames().size()==count && editor.architectureLevels().size()==1U);
  for (usize i=1;i<kimia::architecture::kMaxLevels;++i)
    KIMIA_REQUIRE(editor.createArchitectureLevel("floor",static_cast<kimia::f64>(i),id,error));
  KIMIA_REQUIRE(!editor.createArchitectureLevel("overflow",0,id,error));
  KIMIA_REQUIRE(kimia::WorldIO::save(editor.world(),text));kimia::WorldData loaded;
  KIMIA_REQUIRE(kimia::WorldIO::load(text,loaded,error) && loaded.architectureLevels.size()==kimia::architecture::kMaxLevels);
  KIMIA_REQUIRE(!kimia::WorldIO::load(text+"\n# architecture-level overflow 0 too many\n",loaded,error));
}
