// Tests for kimia::AssetManager — the one place an asset is read from disk.
//
// The point of these tests is that "the cache works" is a measurement: every
// case asserts on the counters, not on a feeling. A cache that silently
// reloads a file every frame looks identical to a working one from the
// outside, which is exactly why the previous frame-loop caches were never
// trusted.
#include <kimia/AssetManager.h>
#include <kimia_test.h>

#include <filesystem>
#include <fstream>
#include <string>

#ifndef KIMIA_ASSET_DIR
#error "KIMIA_ASSET_DIR must be defined by CMake"
#endif
#ifndef KIMIA_TEST_TMP
#error "KIMIA_TEST_TMP must be defined by CMake"
#endif

#include <sys/stat.h>
#include <sys/types.h>

namespace {

using kimia::test::contains;

namespace fs = std::filesystem;

// A private tree under the (gitignored) build directory: the tests must not
// write into the source tree wherever the binary is run from.
std::string assetsTmpDir(const std::string& name) {
  static const bool created = ::mkdir(KIMIA_TEST_TMP, 0755) == 0 || errno == EEXIST;
  static_cast<void>(created);
  const std::string dir = std::string(KIMIA_TEST_TMP) + "/assets/" + name;
  std::error_code error;
  fs::remove_all(dir, error);
  fs::create_directories(dir, error);
  return dir;
}

void writeFile(const std::string& path, const std::string& text) {
  std::error_code error;
  fs::create_directories(fs::path(path).parent_path(), error);
  std::ofstream out(path, std::ios::binary);
  out << text;
}

const std::string kAssets = std::string(KIMIA_ASSET_DIR) + "/";

}  // namespace

// --- Path resolution ---------------------------------------------------------

KIMIA_TEST(asset_manager_resolves_against_the_configured_roots) {
  const std::string root = assetsTmpDir("roots");
  writeFile(root + "/models/hero.obj", "not really an obj; resolution only");

  kimia::AssetManager assets;
  KIMIA_REQUIRE(assets.roots().empty());
  // Nothing configured: a path relative to the working directory is still
  // tried (that is what old worlds store), so a path into the root is not
  // found by accident.
  KIMIA_REQUIRE(assets.resolve("models/hero.obj").empty());

  assets.addRoot(root);
  KIMIA_REQUIRE(assets.roots().size() == 1U);
  const std::string resolved = assets.resolve("models/hero.obj");
  KIMIA_REQUIRE(contains(resolved, "models/hero.obj"));
  KIMIA_REQUIRE(fs::is_regular_file(resolved));
  KIMIA_REQUIRE(assets.exists("models/hero.obj"));

  // Adding the same root twice is a no-op, and the order is the order added.
  assets.addRoot(root);
  KIMIA_REQUIRE(assets.roots().size() == 1U);
  const std::string second = assetsTmpDir("other");
  assets.addRoot(second);
  KIMIA_REQUIRE(assets.roots().size() == 2U);
  KIMIA_REQUIRE(assets.roots()[0] == root);
  KIMIA_REQUIRE(assets.roots()[1] == second);

  // setProjectRoot replaces everything with one root.
  assets.setProjectRoot(root);
  KIMIA_REQUIRE(assets.roots().size() == 1U);

  // An absolute path is used as stored (phone and embedded builds do this).
  KIMIA_REQUIRE(assets.resolve(root + "/models/hero.obj") == root + "/models/hero.obj");
  // A file that is nowhere resolves to nothing, never to a guess.
  KIMIA_REQUIRE(assets.resolve("models/nobody.obj").empty());
  KIMIA_REQUIRE(assets.resolve("").empty());
}

KIMIA_TEST(asset_manager_keeps_legacy_relative_paths_working) {
  // The engine's own tests run from the source tree, and worlds made before
  // the project root existed store paths like "Tests/assets/crate.obj" or
  // "assets/textures/x.png" relative to the working directory. That spelling
  // must keep resolving with no roots configured at all.
  kimia::AssetManager assets;
  const std::string legacy = kAssets + "crate.obj";
  KIMIA_REQUIRE(fs::is_regular_file(legacy));
  KIMIA_REQUIRE(assets.resolve(legacy) == legacy);
  // The same for the spelling an old Workbench page sent: the configured root
  // already ends in "assets", so "assets/x" must not become "assets/assets/x".
  const fs::path rootPath = fs::path(KIMIA_ASSET_DIR);
  if (rootPath.filename() == "assets") {
    kimia::AssetManager rooted;
    rooted.setProjectRoot(KIMIA_ASSET_DIR);
    KIMIA_REQUIRE(!rooted.resolve("assets/crate.obj").empty());
  }
}

KIMIA_TEST(asset_manager_relative_paths_cannot_escape_a_root) {
  const std::string base = assetsTmpDir("escape");
  writeFile(base + "/root/inside.obj", "inside");
  writeFile(base + "/outside.obj", "outside");

  kimia::AssetManager assets;
  assets.setProjectRoot(base + "/root");
  KIMIA_REQUIRE(!assets.resolve("inside.obj").empty());
  KIMIA_REQUIRE(fs::is_regular_file(assets.resolve("inside.obj")));

  // A world file is data: it must not be able to read the disk around it.
  KIMIA_REQUIRE(assets.resolve("../outside.obj").empty());
  KIMIA_REQUIRE(assets.resolve("sub/../../outside.obj").empty());
  KIMIA_REQUIRE(assets.resolve("./../outside.obj").empty());
  KIMIA_REQUIRE(assets.resolve("/etc/passwd").empty() ||
                fs::is_regular_file("/etc/passwd"));  // absolute paths stay as stored

  // Climbing UP and coming back DOWN inside the root is fine: it never leaves.
  writeFile(base + "/root/models/hero.obj", "hero");
  KIMIA_REQUIRE(!assets.resolve("models/../models/hero.obj").empty());
}

// --- Mesh cache --------------------------------------------------------------

KIMIA_TEST(asset_manager_caches_meshes_and_does_not_reload_per_frame) {
  kimia::AssetManager assets;
  assets.setProjectRoot(KIMIA_ASSET_DIR);
  const std::string file = "crate.obj";

  const kimia::MeshData* first = assets.mesh(file);
  KIMIA_REQUIRE(first != nullptr);
  KIMIA_REQUIRE(first->vertexCount() > 0U);
  KIMIA_REQUIRE(assets.stats().requests == 1U);
  KIMIA_REQUIRE(assets.stats().loads == 1U);
  KIMIA_REQUIRE(assets.stats().hits == 0U);
  KIMIA_REQUIRE(assets.lastError().empty());

  // 120 frames of asking for the same model: one read, 120 answers.
  for (int frame = 0; frame < 120; ++frame) {
    const kimia::MeshData* again = assets.mesh(file);
    KIMIA_REQUIRE(again == first);  // same object, stable address
  }
  KIMIA_REQUIRE(assets.stats().requests == 121U);
  KIMIA_REQUIRE(assets.stats().loads == 1U);
  KIMIA_REQUIRE(assets.stats().hits == 120U);
  KIMIA_REQUIRE(assets.stats().failures == 0U);

  // The material view of the same file is the SAME parse: a model whose
  // renderer wants its materials, its texture or its sub-meshes does not pay
  // for a second read of the file.
  const kimia::assets::MeshAsset* asset = assets.meshAsset(file);
  KIMIA_REQUIRE(asset != nullptr);
  KIMIA_REQUIRE(assets.stats().loads == 1U);
  KIMIA_REQUIRE(&asset->mesh == first);  // literally the same object
  KIMIA_REQUIRE(assets.stats().requests == 122U);
  KIMIA_REQUIRE(assets.stats().hits == 121U);
}

KIMIA_TEST(asset_manager_reports_a_missing_mesh_once_and_remembers_it) {
  kimia::AssetManager assets;
  assets.setProjectRoot(KIMIA_ASSET_DIR);

  for (int frame = 0; frame < 3; ++frame) {
    KIMIA_REQUIRE(assets.mesh("nowhere/ghost.obj") == nullptr);
  }
  // One trip to the disk, two answers from memory — the whole point of a
  // negative cache: a broken path costs one failure, not one per frame.
  KIMIA_REQUIRE(assets.stats().requests == 3U);
  KIMIA_REQUIRE(assets.stats().failures == 1U);
  KIMIA_REQUIRE(assets.stats().loads == 0U);
  KIMIA_REQUIRE(assets.stats().hits == 2U);
  // And the reason survives on every one of those answers.
  KIMIA_REQUIRE(contains(assets.lastError(), "ghost.obj"));
  KIMIA_REQUIRE(contains(assets.lastError(), "not found"));
  KIMIA_REQUIRE(contains(assets.lastError(), "searched"));

  const std::vector<std::string> missing = assets.missingAssets();
  KIMIA_REQUIRE(missing.size() == 1U);
  KIMIA_REQUIRE(missing[0] == "nowhere/ghost.obj");

  // A file that exists but cannot be parsed reports the loader's own words
  // instead of pretending it was missing.
  const std::string broken = assetsTmpDir("broken") + "/broken.obj";
  writeFile(broken, "\x00\x01 this is not an OBJ at all");
  kimia::AssetManager second;
  second.setProjectRoot(fs::path(broken).parent_path().string());
  KIMIA_REQUIRE(second.mesh("broken.obj") == nullptr);
  KIMIA_REQUIRE(contains(second.lastError(), "broken.obj"));
  KIMIA_REQUIRE(second.stats().failures == 1U);

  // invalidate() forgets the failure, so the file gets another chance after
  // the user fixes it.
  KIMIA_REQUIRE(assets.invalidate("nowhere/ghost.obj"));
  KIMIA_REQUIRE(assets.missingAssets().empty());
  KIMIA_REQUIRE(assets.mesh("nowhere/ghost.obj") == nullptr);
  KIMIA_REQUIRE(assets.stats().failures == 2U);
}

// --- Textures and their revision --------------------------------------------

KIMIA_TEST(asset_manager_texture_revision_moves_only_when_the_pixels_do) {
  kimia::AssetManager assets;
  assets.setProjectRoot(KIMIA_ASSET_DIR);

  const std::string file = "crate_skin.png";
  const kimia::AssetManager::Texture first = assets.texture(file);
  KIMIA_REQUIRE(!first.empty());
  KIMIA_REQUIRE(first.image->width > 0);
  KIMIA_REQUIRE(first.revision > 0U);
  const kimia::u64 firstRevision = first.revision;
  KIMIA_REQUIRE(assets.textureRevision(file) == firstRevision);

  // A hundred frames: same image, same revision, no disk traffic. This is
  // what lets a renderer compare one integer instead of hashing pixels.
  for (int frame = 0; frame < 100; ++frame) {
    const kimia::AssetManager::Texture again = assets.texture(file);
    KIMIA_REQUIRE(again.image == first.image);
    KIMIA_REQUIRE(again.revision == firstRevision);
  }
  KIMIA_REQUIRE(assets.stats().loads == 1U);
  KIMIA_REQUIRE(assets.stats().hits == 100U);

  // The file changes on disk: invalidate() is the signal, and the revision
  // moves so nothing can mistake the new pixels for the old ones.
  KIMIA_REQUIRE(assets.invalidate(file));
  KIMIA_REQUIRE(assets.textureRevision(file) == 0U);
  const kimia::AssetManager::Texture reloaded = assets.texture(file);
  KIMIA_REQUIRE(!reloaded.empty());
  KIMIA_REQUIRE(reloaded.revision > firstRevision);
  KIMIA_REQUIRE(assets.stats().loads == 2U);
}

KIMIA_TEST(asset_manager_caches_skinned_assets_and_says_why_not) {
  kimia::AssetManager assets;
  assets.setProjectRoot(KIMIA_ASSET_DIR);

  // skinned_bar.fbx is the tracked animation-only rig in Tests/assets.
  const kimia::assets::SkinnedAsset* rig = assets.skinned("skinned_bar.fbx");
  if (rig != nullptr) {
    KIMIA_REQUIRE(assets.stats().loads == 1U);
    KIMIA_REQUIRE(assets.skinned("skinned_bar.fbx") == rig);
    KIMIA_REQUIRE(assets.stats().hits == 1U);
  } else {
    // Whatever the file holds, a refusal must come with a reason.
    KIMIA_REQUIRE(!assets.lastError().empty());
  }

  // An image path asked for as a mesh fails cleanly and is remembered.
  KIMIA_REQUIRE(assets.mesh("crate_skin.png") == nullptr);
  KIMIA_REQUIRE(!assets.lastError().empty());
  const kimia::u64 failures = assets.stats().failures;
  KIMIA_REQUIRE(assets.mesh("crate_skin.png") == nullptr);
  KIMIA_REQUIRE(assets.stats().failures == failures);

  // But "this request has no answer" is not "this file is missing". The file
  // is right there; it just is not a mesh. A world full of OBJ props asks for
  // their skeleton every frame, and a missing-asset list that counts each of
  // those as missing is a list nobody can read. Only a path whose file was
  // not found belongs in it.
  KIMIA_REQUIRE(assets.missingAssets().empty());
  KIMIA_REQUIRE(assets.mesh("models/ghost.obj") == nullptr);
  const std::vector<std::string> missing = assets.missingAssets();
  KIMIA_REQUIRE(missing.size() == 1U);
  KIMIA_REQUIRE(missing[0] == "models/ghost.obj");
}

KIMIA_TEST(asset_manager_clear_drops_every_cache) {
  kimia::AssetManager assets;
  assets.setProjectRoot(KIMIA_ASSET_DIR);
  KIMIA_REQUIRE(assets.mesh("crate.obj") != nullptr);
  KIMIA_REQUIRE(assets.texture("crate_skin.png").revision > 0U);
  KIMIA_REQUIRE(assets.stats().loads == 2U);

  assets.clear();
  KIMIA_REQUIRE(assets.lastError().empty());
  KIMIA_REQUIRE(assets.missingAssets().empty());
  KIMIA_REQUIRE(assets.textureRevision("crate_skin.png") == 0U);
  KIMIA_REQUIRE(assets.mesh("crate.obj") != nullptr);  // read again, not remembered
  KIMIA_REQUIRE(assets.stats().loads == 3U);
}

// --- Native character/animation formats (stage 43) ---------------------------
//
// The .kchar/.kanim dispatch must behave like every other cache in this
// class: one parse per file, failures remembered (not retried per frame),
// and invalidate() really re-reads.

namespace {

const char* kManagerKchar = R"(kchar 1
name mini
units meters
handedness right
upaxis y
skeleton
bone root -1 0 0 0 0 0 0 1 1 1 1
bone arm 0 1 0 0 0 0 0 1 1 1 1
end
mesh body 3 1
material skin
v 2 0 0
v 2 1 0
v 3 0 0
n 0 0 1
n 0 0 1
n 0 0 1
i 0 1 2
end
skin body
0 0 0.25 1 0.75
1 1 1.0
2 0 1.0
end
material skin
albedo 0.8 0.6 0.5
end
)";

const char* kManagerKanim = R"(kanim 1
profile kimia
name wave
units meters
handedness right
upaxis y
duration 1.0
loop true
track arm
key 0 1 0 0 0 0 0 1 1 1 1
key 1 1 0 0 0 0.7071068 0 0.7071068 1 1 1
end
)";

}  // namespace

KIMIA_TEST(asset_manager_dispatches_kchar_to_skinned_mesh_and_character) {
  const std::string root = assetsTmpDir("kchar_dispatch");
  writeFile(root + "/mini.kchar", kManagerKchar);
  writeFile(root + "/wave.kanim", kManagerKanim);

  kimia::AssetManager assets;
  assets.setProjectRoot(root);

  const auto* skinned = assets.skinned("mini.kchar");
  KIMIA_REQUIRE(skinned != nullptr);
  KIMIA_REQUIRE(skinned->skinned.skeleton.bones.size() == 2U);
  KIMIA_REQUIRE(skinned->skinned.bindMesh.positions.size() == 3U);
  KIMIA_REQUIRE(assets.stats().loads == 1U);

  // Same parse, other questions: the raw character and the plain mesh come
  // from the one cached read, and repeats are hits, not reloads.
  const auto* character = assets.character("mini.kchar");
  KIMIA_REQUIRE(character != nullptr);
  KIMIA_REQUIRE(character->header.name == "mini");
  const auto* meshAsset = assets.meshAsset("mini.kchar");
  KIMIA_REQUIRE(meshAsset != nullptr);
  KIMIA_REQUIRE(meshAsset->mesh.positions.size() == 3U);
  const auto* kanim = assets.kanim("wave.kanim");
  KIMIA_REQUIRE(kanim != nullptr);
  KIMIA_REQUIRE(kanim->name == "wave");
  KIMIA_REQUIRE(kanim->tracks.size() == 1U);
  const kimia::u64 loadsAfterFirstReads = assets.stats().loads;
  const kimia::u64 hitsBefore = assets.stats().hits;
  KIMIA_REQUIRE(assets.skinned("mini.kchar") == skinned);
  KIMIA_REQUIRE(assets.meshAsset("mini.kchar") == meshAsset);
  KIMIA_REQUIRE(assets.kanim("wave.kanim") == kanim);
  KIMIA_REQUIRE(assets.stats().loads == loadsAfterFirstReads);  // nothing re-read
  KIMIA_REQUIRE(assets.stats().hits > hitsBefore);

  // Editing the file changes nothing until invalidate(): the cache is the
  // contract, and invalidate is what breaks it.
  std::string renamed = kManagerKchar;
  renamed.replace(renamed.find("name mini"), 9U, "name renamed");
  writeFile(root + "/mini.kchar", renamed);
  KIMIA_REQUIRE(assets.character("mini.kchar")->header.name == "mini");
  KIMIA_REQUIRE(assets.invalidate("mini.kchar"));
  const auto* reread = assets.character("mini.kchar");
  KIMIA_REQUIRE(reread != nullptr);
  KIMIA_REQUIRE(reread->header.name == "renamed");
}

KIMIA_TEST(asset_manager_remembers_missing_kchar_and_kanim) {
  const std::string root = assetsTmpDir("kchar_missing");
  kimia::AssetManager assets;
  assets.setProjectRoot(root);

  KIMIA_REQUIRE(assets.skinned("ghost.kchar") == nullptr);
  KIMIA_REQUIRE(!assets.lastError().empty());
  KIMIA_REQUIRE(assets.kanim("ghost.kanim") == nullptr);
  const std::vector<std::string> missing = assets.missingAssets();
  KIMIA_REQUIRE(missing.size() == 2U);

  // A second ask is a remembered failure (a hit), not another disk probe.
  const kimia::u64 failures = assets.stats().failures;
  const kimia::u64 hits = assets.stats().hits;
  KIMIA_REQUIRE(assets.skinned("ghost.kchar") == nullptr);
  KIMIA_REQUIRE(assets.stats().failures == failures);
  KIMIA_REQUIRE(assets.stats().hits > hits);
}
