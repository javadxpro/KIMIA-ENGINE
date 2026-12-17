#pragma once

#include <kimia/Vec.h>
#include <string>
#include <vector>

namespace kimia {
class WorldEditor;
namespace architecture {

// Reusable, UI-independent plans. The path is horizontal (X/Z); base is the
// absolute Y elevation. Dimensions and resulting geometry must be finite.
struct Part {
  Vec3 position;
  Vec3 scale;
  f64 yawDegrees = 0;
  Vec3 color;
};
struct CurveSpec {
  Vec3 start, end, control;
  f64 base = 0, height = 3, thickness = 0.2;
  int segments = 12;
};
struct StairsSpec {
  Vec3 start, end;
  f64 base = 0, rise = 3, width = 1.2;
  int steps = 15;
};
struct OpeningSpec {
  Vec3 start, end;
  f64 base = 0, height = 3, thickness = 0.2;
  f64 width = 1, openingHeight = 2, sill = 0, offset = 0;
};
struct Assembly { std::vector<std::string> names; std::string group; };
// A named construction plane. Membership is stored as entity tags; changing
// its elevation does not move members or create physical floors automatically.
struct Level { std::string id; std::string name; f64 elevation = 0; };
constexpr usize kMaxLevels = 256U;
bool validLevel(const Level& level);

// On failure, plans are empty and error explains why. A bounded per-command
// part count prevents accidental long synchronous requests, not total world size.
bool planCurve(const CurveSpec& spec, std::vector<Part>& parts, std::string& error);
bool planStairs(const StairsSpec& spec, std::vector<Part>& parts, std::string& error);
bool planOpening(const OpeningSpec& spec, std::vector<Part>& parts, std::string& error);
// Creates real WorldEditor entities and persistent group tags; removes every
// newly created part if an operation fails. Must be called under the editor lock.
bool createAssembly(WorldEditor& editor, const std::vector<Part>& parts, Assembly& result, std::string& error);
// Add/remove an architecture group tag without changing unrelated labels.
// Existing group members and protected/ambiguous entities are refused.
bool groupEntities(WorldEditor& editor, const std::vector<std::string>& names, std::string& group, std::string& error);
bool ungroupEntities(WorldEditor& editor, const std::string& group, std::vector<std::string>& names, std::string& error);
// Replace a plain, upright cuboid with an opening assembly. Components,
// tags, textures and gameplay entities are refused to avoid silently losing
// their data. The original name is removed; the caller must warn the user.
bool cutOpening(WorldEditor& editor, const std::string& name, f64 width, f64 openingHeight,
                f64 sill, f64 offset, Assembly& result, std::string& error);

}  // namespace architecture
}  // namespace kimia
