#pragma once

#include <kimia/Types.h>

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace kimia::kgl {

struct GameProject {
  std::string id;
  std::string title;
  std::string world;
  std::string target;
};

struct Diagnostic {
  std::string source;
  usize line = 0U;
  usize column = 0U;
  std::string message;
};

// Parse the current KGL manifest syntax:
//   KIMIA_GAME 1
//   game street-iran
//   title "A quoted title"
//   world "Worlds/street_iran.kimia"
//   target web
// Unknown, duplicate, malformed, or missing fields are diagnostics, not
// silently ignored values. The parser does not access the filesystem.
bool parseProject(std::string_view sourceText, const std::string& sourceName, GameProject& out,
                  std::vector<Diagnostic>& diagnostics);

// Load and validate the referenced KIMIA world and its model/texture/clip
// files. `projectRoot` is the only filesystem root; absolute paths, traversal,
// and symlinks that escape it are rejected. The current MVP accepts one world
// and one target, but the API is structured to expand without Python tooling.
bool validateProject(const GameProject& project, const std::filesystem::path& projectRoot,
                     std::vector<Diagnostic>& diagnostics, usize* checkedAssets = nullptr);

bool loadProject(const std::filesystem::path& manifest, const std::filesystem::path& projectRoot,
                 GameProject& out, std::vector<Diagnostic>& diagnostics, usize* checkedAssets = nullptr);

}  // namespace kimia::kgl
