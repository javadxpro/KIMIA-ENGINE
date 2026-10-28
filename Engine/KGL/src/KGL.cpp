#include <kimia/KGL.h>

#include <kimia/WorldIO.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>

namespace kimia::kgl {
namespace {

constexpr usize kMaxManifestBytes = 64U * 1024U;
constexpr usize kMaxLineBytes = 4096U;
constexpr usize kMaxTitleBytes = 512U;
constexpr std::string_view kSupportedWorld = "Worlds/street_iran.kimia";
constexpr std::string_view kSupportedTarget = "web";

struct Token {
  std::string value;
  usize column = 1U;
};

struct FieldLocation {
  usize line = 0U;
  usize column = 0U;
};

bool isSpace(char value) { return std::isspace(static_cast<unsigned char>(value)) != 0; }

void addDiagnostic(std::vector<Diagnostic>& diagnostics, const std::string& source, usize line, usize column,
                   std::string message) {
  diagnostics.push_back(Diagnostic{source, line, column, std::move(message)});
}

bool tokenizeLine(std::string_view line, std::vector<Token>& tokens, std::string& error, usize& errorColumn) {
  usize i = 0U;
  while (i < line.size()) {
    while (i < line.size() && isSpace(line[i])) ++i;
    if (i == line.size() || line[i] == '#') return true;

    const usize start = i;
    std::string value;
    if (line[i] == '"') {
      ++i;
      bool closed = false;
      while (i < line.size()) {
        const char current = line[i++];
        if (current == '"') {
          closed = true;
          break;
        }
        if (current != '\\') {
          value.push_back(current);
          continue;
        }
        if (i == line.size()) {
          error = "unfinished escape in quoted value";
          errorColumn = i;
          return false;
        }
        const char escaped = line[i++];
        if (escaped != '"' && escaped != '\\') {
          error = "unsupported escape in quoted value";
          errorColumn = i;
          return false;
        }
        value.push_back(escaped);
      }
      if (!closed) {
        error = "unterminated quoted value";
        errorColumn = start + 1U;
        return false;
      }
      if (i < line.size() && !isSpace(line[i]) && line[i] != '#') {
        error = "expected whitespace or comment after quoted value";
        errorColumn = i + 1U;
        return false;
      }
    } else {
      while (i < line.size() && !isSpace(line[i]) && line[i] != '#') {
        if (line[i] == '"' || line[i] == '\\') {
          error = "quote and escape characters are only valid inside a quoted value";
          errorColumn = i + 1U;
          return false;
        }
        value.push_back(line[i++]);
      }
    }
    tokens.push_back(Token{std::move(value), start + 1U});
    if (i < line.size() && line[i] == '#') return true;
  }
  return true;
}

bool validGameId(std::string_view id) {
  if (id.size() < 2U || id.size() > 48U || id.front() < 'a' || id.front() > 'z') return false;
  return std::all_of(id.begin() + 1, id.end(), [](char character) {
    return (character >= 'a' && character <= 'z') || (character >= '0' && character <= '9') || character == '-';
  });
}

std::string trim(std::string value) {
  const auto first = std::find_if_not(value.begin(), value.end(), isSpace);
  const auto last = std::find_if_not(value.rbegin(), value.rend(), isSpace).base();
  if (first >= last) return {};
  return std::string(first, last);
}

bool safeRelativePath(const std::string& value, std::filesystem::path& out) {
  if (value.empty()) return false;
  std::string normalized = value;
  std::replace(normalized.begin(), normalized.end(), '\\', '/');
  const std::filesystem::path path(normalized);
  if (path.is_absolute() || path.has_root_name() || path.has_root_directory()) return false;
  for (const std::filesystem::path& component : path) {
    if (component == ".." || component == ".") return false;
  }
  out = path;
  return true;
}

bool isWithin(const std::filesystem::path& path, const std::filesystem::path& root) {
  const std::filesystem::path relative = path.lexically_relative(root);
  if (relative.empty()) return path == root;
  const auto first = relative.begin();
  return first == relative.end() || *first != "..";
}

bool resolveInside(const std::filesystem::path& root, const std::string& reference,
                   std::filesystem::path& resolved) {
  std::filesystem::path relative;
  if (!safeRelativePath(reference, relative)) return false;
  std::error_code error;
  resolved = std::filesystem::weakly_canonical(root / relative, error);
  return !error && isWithin(resolved, root);
}

void checkAssetPath(const std::filesystem::path& root, const std::string& source, const std::string& entityName,
                    const std::string& reference, std::vector<Diagnostic>& diagnostics, usize& count) {
  if (reference.empty() || reference == "-") return;
  std::filesystem::path relative;
  if (!safeRelativePath(reference, relative)) {
    addDiagnostic(diagnostics, source, 0U, 0U,
                  "entity '" + entityName + "' has an unsafe asset path: " + reference);
    return;
  }
  std::filesystem::path resolved;
  if (!resolveInside(root, reference, resolved)) {
    addDiagnostic(diagnostics, source, 0U, 0U,
                  "entity '" + entityName + "' has an asset path that escapes the project root: " + reference);
    return;
  }
  ++count;
  std::error_code error;
  if (!std::filesystem::is_regular_file(resolved, error) || error) {
    addDiagnostic(diagnostics, source, 0U, 0U,
                  "entity '" + entityName + "' references missing asset: " + reference);
  }
}

}  // namespace

bool parseProject(std::string_view sourceText, const std::string& sourceName, GameProject& out,
                  std::vector<Diagnostic>& diagnostics) {
  diagnostics.clear();
  if (sourceText.size() > kMaxManifestBytes) {
    addDiagnostic(diagnostics, sourceName, 1U, 1U, "manifest exceeds the 64 KiB size limit");
    return false;
  }

  std::map<std::string, std::string> values;
  std::map<std::string, FieldLocation> locations;
  std::istringstream input{std::string(sourceText)};
  std::string line;
  usize lineNumber = 0U;
  bool headerSeen = false;

  while (std::getline(input, line)) {
    ++lineNumber;
    if (line.size() > kMaxLineBytes) {
      addDiagnostic(diagnostics, sourceName, lineNumber, kMaxLineBytes + 1U, "line exceeds the 4096 byte limit");
      continue;
    }
    std::vector<Token> tokens;
    std::string lexError;
    usize errorColumn = 1U;
    if (!tokenizeLine(line, tokens, lexError, errorColumn)) {
      addDiagnostic(diagnostics, sourceName, lineNumber, errorColumn, std::move(lexError));
      continue;
    }
    if (tokens.empty()) continue;

    if (!headerSeen) {
      headerSeen = true;
      if (tokens.size() != 2U || tokens[0].value != "KIMIA_GAME" || tokens[1].value != "1") {
        addDiagnostic(diagnostics, sourceName, lineNumber, tokens[0].column, "expected 'KIMIA_GAME 1' header");
      }
      continue;
    }

    if (tokens.size() != 2U) {
      addDiagnostic(diagnostics, sourceName, lineNumber, tokens[0].column, "expected '<field> <value>'");
      continue;
    }
    const std::string& field = tokens[0].value;
    static const std::set<std::string> allowedFields{"game", "title", "world", "target"};
    if (allowedFields.find(field) == allowedFields.end()) {
      addDiagnostic(diagnostics, sourceName, lineNumber, tokens[0].column, "unknown field '" + field + "'");
      continue;
    }
    if (values.find(field) != values.end()) {
      addDiagnostic(diagnostics, sourceName, lineNumber, tokens[0].column, "duplicate field '" + field + "'");
      continue;
    }
    values.emplace(field, tokens[1].value);
    locations.emplace(field, FieldLocation{lineNumber, tokens[1].column});
  }

  if (!headerSeen) addDiagnostic(diagnostics, sourceName, 1U, 1U, "missing 'KIMIA_GAME 1' header");
  for (const std::string field : {"game", "title", "world", "target"}) {
    if (values.find(field) == values.end()) {
      addDiagnostic(diagnostics, sourceName, 0U, 0U, "missing required field '" + field + "'");
    }
  }
  if (!diagnostics.empty()) return false;

  const auto locationOf = [&locations](const std::string& field) { return locations.at(field); };
  if (!validGameId(values.at("game"))) {
    const FieldLocation location = locationOf("game");
    addDiagnostic(diagnostics, sourceName, location.line, location.column,
                  "game id must be 2-48 lowercase letters, digits, or hyphens, starting with a letter");
  }
  values["title"] = trim(values["title"]);
  if (values["title"].empty()) {
    const FieldLocation location = locationOf("title");
    addDiagnostic(diagnostics, sourceName, location.line, location.column, "title cannot be empty");
  } else if (values["title"].size() > kMaxTitleBytes) {
    const FieldLocation location = locationOf("title");
    addDiagnostic(diagnostics, sourceName, location.line, location.column, "title exceeds the 512 byte limit");
  }
  if (values["target"] != kSupportedTarget) {
    const FieldLocation location = locationOf("target");
    addDiagnostic(diagnostics, sourceName, location.line, location.column,
                  "KGL v1 supports target 'web' only");
  }
  if (values["world"] != kSupportedWorld) {
    const FieldLocation location = locationOf("world");
    addDiagnostic(diagnostics, sourceName, location.line, location.column,
                  "target 'web' currently supports world 'Worlds/street_iran.kimia' only");
  }
  if (!diagnostics.empty()) return false;

  out = GameProject{values.at("game"), values.at("title"), values.at("world"), values.at("target")};
  return true;
}

bool validateProject(const GameProject& project, const std::filesystem::path& projectRoot,
                     std::vector<Diagnostic>& diagnostics, usize* checkedAssets) {
  diagnostics.clear();
  usize assetCount = 0U;
  std::error_code error;
  const std::filesystem::path root = std::filesystem::canonical(projectRoot, error);
  if (error || !std::filesystem::is_directory(root)) {
    addDiagnostic(diagnostics, projectRoot.string(), 0U, 0U, "project root is not an accessible directory");
    if (checkedAssets != nullptr) *checkedAssets = 0U;
    return false;
  }

  if (project.target != kSupportedTarget || project.world != kSupportedWorld) {
    addDiagnostic(diagnostics, project.world, 0U, 0U, "unsupported target/world combination");
    if (checkedAssets != nullptr) *checkedAssets = 0U;
    return false;
  }

  std::filesystem::path worldPath;
  if (!resolveInside(root, project.world, worldPath)) {
    addDiagnostic(diagnostics, project.world, 0U, 0U, "world path is unsafe or escapes the project root");
    if (checkedAssets != nullptr) *checkedAssets = 0U;
    return false;
  }
  if (!std::filesystem::is_regular_file(worldPath, error) || error) {
    addDiagnostic(diagnostics, project.world, 0U, 0U, "world file does not exist");
    if (checkedAssets != nullptr) *checkedAssets = 0U;
    return false;
  }

  WorldData world;
  std::string worldError;
  if (!WorldIO::loadFromFile(worldPath.string(), world, worldError)) {
    addDiagnostic(diagnostics, project.world, 0U, 0U, "world parse failed: " + worldError);
    if (checkedAssets != nullptr) *checkedAssets = 0U;
    return false;
  }

  world.scene.forEach([&](EntityHandle, const EntityData& entity) {
    checkAssetPath(root, project.world, entity.name, entity.meshFile, diagnostics, assetCount);
    checkAssetPath(root, project.world, entity.name, entity.texture, diagnostics, assetCount);
    for (const AnimationComponent& animation : entity.animations) {
      checkAssetPath(root, project.world, entity.name, animation.clipFile, diagnostics, assetCount);
    }
  });
  if (checkedAssets != nullptr) *checkedAssets = assetCount;
  return diagnostics.empty();
}

bool loadProject(const std::filesystem::path& manifest, const std::filesystem::path& projectRoot, GameProject& out,
                 std::vector<Diagnostic>& diagnostics, usize* checkedAssets) {
  std::error_code error;
  const std::filesystem::path root = std::filesystem::canonical(projectRoot, error);
  if (error || !std::filesystem::is_directory(root)) {
    diagnostics.clear();
    addDiagnostic(diagnostics, projectRoot.string(), 0U, 0U, "project root is not an accessible directory");
    if (checkedAssets != nullptr) *checkedAssets = 0U;
    return false;
  }
  const std::filesystem::path requestedManifest = manifest.is_absolute() ? manifest : root / manifest;
  const std::filesystem::path resolvedManifest = std::filesystem::weakly_canonical(requestedManifest, error);
  if (error || !isWithin(resolvedManifest, root)) {
    diagnostics.clear();
    addDiagnostic(diagnostics, manifest.string(), 0U, 0U, "manifest path is unsafe or outside the project root");
    if (checkedAssets != nullptr) *checkedAssets = 0U;
    return false;
  }
  const std::uintmax_t manifestSize = std::filesystem::file_size(resolvedManifest, error);
  if (error) {
    diagnostics.clear();
    addDiagnostic(diagnostics, resolvedManifest.string(), 0U, 0U, "cannot read manifest file");
    if (checkedAssets != nullptr) *checkedAssets = 0U;
    return false;
  }
  if (manifestSize > static_cast<std::uintmax_t>(kMaxManifestBytes)) {
    diagnostics.clear();
    addDiagnostic(diagnostics, resolvedManifest.string(), 1U, 1U, "manifest exceeds the 64 KiB size limit");
    if (checkedAssets != nullptr) *checkedAssets = 0U;
    return false;
  }
  std::ifstream file(resolvedManifest, std::ios::binary);
  if (!file) {
    diagnostics.clear();
    addDiagnostic(diagnostics, resolvedManifest.string(), 0U, 0U, "cannot open manifest file");
    if (checkedAssets != nullptr) *checkedAssets = 0U;
    return false;
  }
  const std::string sourceText{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  GameProject parsed;
  if (!parseProject(sourceText, resolvedManifest.string(), parsed, diagnostics)) {
    if (checkedAssets != nullptr) *checkedAssets = 0U;
    return false;
  }
  out = std::move(parsed);
  return validateProject(out, projectRoot, diagnostics, checkedAssets);
}

}  // namespace kimia::kgl
