#pragma once

// The helpers every World suite shares (Tests/src/World*Tests.cpp): walking
// the editor into a world, placing catalogue objects at a ghost position, and
// the stock situations the match, skill-move and AI tests start from. Each
// one drives the editor only through its public API, so a helper is exactly
// the key presses a player would make.

#include <kimia_test.h>
#include <kimia/World.h>

#include <cstdio>
#include <string>

namespace kimia::test::world {

inline bool fileExists(const std::string& path) {
  std::FILE* probe = std::fopen(path.c_str(), "rb");
  if (probe == nullptr) return false;
  std::fclose(probe);
  return true;
}

// Walks the editor into the builder with a fresh empty SANDBOX world (the
// 20 x 20 floor and the golf-tuned ball every test below was written for).
// The reference games are hidden from the menu now, so the empty project is
// the only built-in offered — its menu index is 0.
inline WorldEditor editorWithWorld() {
  WorldEditor editor;
  editor.choose(0);  // Main -> «کدام بازی؟»
  editor.choose(0);  // زمین آزاد -> Builder
  return editor;
}

// Creates a world straight from the profile of that name. The reference
// games stay in the engine (profileAt sees them) but are hidden from the
// menu, so tests reach them directly instead of walking the menu.
inline void createWorldFor(WorldEditor& editor, const char* profileName) {
  for (kimia::usize i = 0; i < editor.profileCount(); ++i) {
    if (editor.profileAt(i).name == profileName) {
      editor.createWorld(editor.profileAt(i));
      return;
    }
  }
}

inline void exitPlace(WorldEditor& editor) { editor.choose(1); }  // «بازگشت» from Place

// Builder(0) -> Catalog(2) -> block size -> Place at the ghost -> placed.
inline void addBlock(WorldEditor& editor, i32 sizeOption, const Vec3& ghost) {
  editor.choose(0);  // catalog
  editor.choose(2);  // block
  editor.choose(sizeOption);
  editor.setGhostPosition(ghost);
  editor.choose(0);  // place
}

inline void addGoal(WorldEditor& editor, i32 widthOption, const Vec3& ghost) {
  editor.choose(0);  // catalog
  editor.choose(4);  // goal
  editor.choose(widthOption);
  editor.setGhostPosition(ghost);
  editor.choose(0);  // place
}

inline void addCrate(WorldEditor& editor, const Vec3& ghost) {
  editor.choose(0);  // catalog
  editor.choose(5);  // جعبه (no size question: fixed 1x1x1)
  editor.setGhostPosition(ghost);
  editor.choose(0);  // place
}

inline void addPlayer(WorldEditor& editor, i32 speedOption, const Vec3& ghost) {
  editor.choose(0);  // catalog
  editor.choose(0);  // player
  editor.choose(speedOption);
  editor.setGhostPosition(ghost);
  editor.choose(0);  // place
}

inline void addBall(WorldEditor& editor, i32 typeOption, const Vec3& ghost) {
  editor.choose(0);  // catalog
  editor.choose(1);  // ball
  editor.choose(typeOption);
  editor.setGhostPosition(ghost);
  editor.choose(0);  // place
}

inline void enterManage(WorldEditor& editor) {
  editor.choose(1);  // builder -> manage
}

// --- Golf («golf» profile) ---

// Builder(0) -> Catalog(7) «سوراخ» -> Place at the ghost -> placed (no question).
inline void addHole(WorldEditor& editor, const Vec3& ghost) {
  editor.choose(0);  // catalog
  editor.choose(7);  // سوراخ
  editor.setGhostPosition(ghost);
  editor.choose(0);  // place
}

// The catalog «توپ» entry places the ball without a question in golf.
inline void addGolfBall(WorldEditor& editor, const Vec3& ghost) {
  editor.choose(0);  // catalog
  editor.choose(1);  // توپ -> straight to Place (choice off)
  editor.setGhostPosition(ghost);
  editor.choose(0);  // place
}

// Hold «شوت» for `seconds`, then release: power = seconds * kWorldChargeRate.
inline void chargeAndShoot(WorldEditor& editor, f64 seconds) {
  editor.setShootHeld(true);
  const f64 step = 1.0 / 120.0;
  f64 held = 0.0;
  while (held + step <= seconds + 1e-12) {
    editor.update(step);
    held += step;
  }
  editor.setShootHeld(false);
  editor.update(step);  // the release frame fires the shot
}

// --- Stock match situations ---

// Street with a ball at the player's feet, already in PLAY.
inline void streetAtTheFeet(WorldEditor& editor) {
  createWorldFor(editor, "street");
  editor.choose(0);  // catalog
  editor.choose(1);  // ball
  editor.setGhostPosition(Vec3{0.0, 0.0, 0.0});
  editor.choose(0);
  exitPlace(editor);
  editor.choose(3);  // PLAY
  editor.setPlayerPosition(Vec3{0.0, 0.5, 0.0});
  editor.setBallPosition(Vec3{0.3, editor.world().ball.radius, 0.0});
}

// Grass, in PLAY, with a ball and the computer players switched off so
// each test builds exactly the situation it is checking.
inline void grassInPlay(WorldEditor& editor) {
  createWorldFor(editor, "grass");
  editor.choose(0);  // catalog
  editor.choose(1);  // ball
  editor.setGhostPosition(Vec3{0.0, 0.0, 0.0});
  editor.choose(0);
  exitPlace(editor);
  editor.choose(3);  // PLAY
  editor.setAiSkill(0.0);
}

}  // namespace kimia::test::world
