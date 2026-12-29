#include <kimia/KngRecipe.h>

#include <kimia/TextFormat.h>

#include <algorithm>
#include <cstring>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace kimia::kng {
namespace {

constexpr usize kMaxRecipeBytes = 64U * 1024U;
constexpr usize kMaxLineBytes = 4096U;

void report(std::vector<Diagnostic>& diagnostics, const std::string& source, usize line, usize column,
            const std::string& message) {
  Diagnostic diagnostic;
  diagnostic.source = source;
  diagnostic.line = line;
  diagnostic.column = column;
  diagnostic.message = message;
  diagnostics.push_back(diagnostic);
}

bool isRepeatable(const std::string& key) {
  return key == "source" || key == "include" || key == "define" || key == "flag" || key == "asset" ||
         key == "shader" || key == "note" || key == "link";
}

// An archive or an object file, recognised by its suffix. The point of the
// suffix test is not tidiness: `link` is the one key whose value goes to the
// linker as a *word*, so a value that starts with `-` would be an option in a
// costume, and options are exactly what `flag` is allowlisted for.
bool isLinkInput(const std::string& text) {
  if (text.empty() || text[0] == '-') return false;
  static const char* const suffixes[] = {".a", ".o", ".obj", ".lib", ".so", ".dylib"};
  for (const char* suffix : suffixes) {
    const usize length = std::strlen(suffix);
    if (text.size() > length && text.compare(text.size() - length, length, suffix) == 0) return true;
  }
  return false;
}

bool isSingle(const std::string& key) {
  static const char* const names[] = {"name", "title", "language", "target", "project", "root", "opt", "lto",
                                      "static", "strip", "emit_ir"};
  for (const char* name : names) {
    if (key == name) return true;
  }
  return false;
}

}  // namespace

bool flagAllowed(const std::string& flag, std::string& reason) {
  // An allowlist, not a blocklist: a recipe that can hand any string to the
  // compiler can pick a linker that is not installed, an -march that only this
  // one CPU understands, or an -ffast-math that quietly breaks the promise this
  // engine is built on — the same frame must come out bit-identical on every
  // target (see Documentation/Assets.md and the parity tests). Anything that
  // changes floating-point semantics, the instruction set, the ABI or the
  // linker is refused here and the message says why.
  static const char* const allowed[] = {
      "-fno-exceptions", "-fno-rtti", "-fno-plt", "-fno-asynchronous-unwind-tables", "-fno-unroll-loops",
      "-fno-ident", "-fvisibility=hidden", "-fno-omit-frame-pointer", "-g0", "-g1",
  };
  for (const char* option : allowed) {
    if (flag == option) return true;
  }
  if (flag.size() > 2U && flag.compare(0, 2U, "-O") == 0) {
    reason = "use 'opt = 0|1|2|3' instead of a raw -O flag, so the package records one optimization level";
    return false;
  }
  if (flag == "-ffast-math" || flag == "-Ofast" || flag == "-funsafe-math-optimizations" ||
      flag == "-ffp-contract=fast") {
    reason = "refused: it changes floating-point results, and a KNG frame must be bit-identical to a native one";
    return false;
  }
  if ((flag.size() > 7U && flag.compare(0, 7U, "-march=") == 0) ||
      (flag.size() > 6U && flag.compare(0, 6U, "-mtune=") == 0) || flag == "-mnative") {
    reason = "refused: -march/-mtune pins the build to one CPU; a KNG names its target, not its host";
    return false;
  }
  if (flag.size() > 11U || flag == "-fuse-ld" || flag.compare(0, 10U, "-fuse-ld=") == 0 ||
      flag.compare(0, 7U, "-L\"") == 0 || flag == "-shared" || flag == "-rdynamic") {
    reason = "refused: the link line belongs to the pipeline, not to a recipe";
    return false;
  }
  reason = "not on the allowlist; the recipe may only add flags that cannot change what 'native' means";
  return false;
}

bool parseBoolToken(const std::string& text, bool& out) {
  const std::string lowered = asciiLowered(trimmed(text));
  if (lowered == "yes" || lowered == "on" || lowered == "true" || lowered == "1") {
    out = true;
    return true;
  }
  if (lowered == "no" || lowered == "off" || lowered == "false" || lowered == "0") {
    out = false;
    return true;
  }
  return false;
}

bool parseRecipe(std::string_view text, const std::string& sourceName, Recipe& out,
                 std::vector<Diagnostic>& diagnostics) {
  diagnostics.clear();
  if (text.size() > kMaxRecipeBytes) {
    report(diagnostics, sourceName, 1U, 1U, "recipe exceeds the 64 KiB limit");
    return false;
  }
  std::istringstream input{std::string(text)};
  std::string line;
  usize lineNumber = 0U;
  std::vector<std::string> seenSingles;
  while (std::getline(input, line)) {
    ++lineNumber;
    if (line.size() > kMaxLineBytes) {
      report(diagnostics, sourceName, lineNumber, kMaxLineBytes + 1U, "line exceeds the 4096 byte limit");
      continue;
    }
    const std::string body = trimmed(line);
    if (body.empty() || body[0] == '#') continue;
    const usize equals = body.find('=');
    if (equals == std::string::npos) {
      report(diagnostics, sourceName, lineNumber, 1U, "expected 'key = value'");
      continue;
    }
    const std::string key = trimmed(body.substr(0, equals));
    const std::string value = trimmed(body.substr(equals + 1U));
    if (key.empty()) {
      report(diagnostics, sourceName, lineNumber, 1U, "empty key");
      continue;
    }
    const usize valueColumn = static_cast<usize>(equals) + 1U + (body.size() - equals - 1U - value.size());
    if (value.empty()) {
      report(diagnostics, sourceName, lineNumber, valueColumn, "'" + key + "' has no value");
      continue;
    }
    if (!isRepeatable(key) && !isSingle(key)) {
      report(diagnostics, sourceName, lineNumber, 1U, "unknown key '" + key + "'");
      continue;
    }
    if (isSingle(key)) {
      if (std::find(seenSingles.begin(), seenSingles.end(), key) != seenSingles.end()) {
        report(diagnostics, sourceName, lineNumber, 1U, "duplicate key '" + key + "'");
        continue;
      }
      seenSingles.push_back(key);
    }
    if (key == "name") {
      out.name = value;
      continue;
    }
    if (key == "title") {
      out.title = value;
      continue;
    }
    if (key == "language") {
      if (value != "cxx" && value != "kgl" && value != "csharp") {
        report(diagnostics, sourceName, lineNumber, valueColumn,
               "language must be cxx, kgl or csharp (a frontend has to exist for it)");
        continue;
      }
      out.language = value;
      continue;
    }
    if (key == "target") {
      if (value != "auto") {
        Target ignored = Target::Unknown;
        if (!targetFromName(value, ignored)) {
          report(diagnostics, sourceName, lineNumber, valueColumn, "unknown target '" + value + "'");
          continue;
        }
      }
      out.target = value;
      continue;
    }
    if (key == "project") {
      out.project = value;
      continue;
    }
    if (key == "root") {
      out.rootText = value;  // resolved by loadRecipe — parsing does not touch the filesystem
      continue;
    }
    if (key == "source") {
      out.sources.push_back(value);
      continue;
    }
    if (key == "include") {
      out.includes.push_back(value);
      continue;
    }
    if (key == "define") {
      for (const char c : value) {
        if (c == '=' || c == '_' || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) continue;
        if (c >= 'a' && c <= 'z') continue;
        report(diagnostics, sourceName, lineNumber, valueColumn, "a define is a C identifier plus an optional =value");
        break;
      }
      out.defines.push_back(value);
      continue;
    }
    if (key == "flag") {
      std::string reason;
      if (!flagAllowed(value, reason)) {
        report(diagnostics, sourceName, lineNumber, valueColumn, "flag '" + value + "' refused: " + reason);
        continue;
      }
      out.flags.push_back(value);
      continue;
    }
    if (key == "link") {
      if (!isLinkInput(value)) {
        report(diagnostics, sourceName, lineNumber, valueColumn,
               "link = wants a .a/.o/.lib/.so file (a prebuilt archive or object), not '" + value + "'");
        continue;
      }
      out.links.push_back(value);
      continue;
    }
    if (key == "asset" || key == "shader") {
      (key == "asset" ? out.assets : out.shaders).push_back(value);
      continue;
    }
    if (key == "note") {
      const usize split = value.find('=');
      if (split == std::string::npos) {
        report(diagnostics, sourceName, lineNumber, valueColumn, "a note is 'key=value'");
        continue;
      }
      out.notes.emplace_back(value.substr(0, split), value.substr(split + 1U));
      continue;
    }
    if (key == "opt") {
      if (value != "0" && value != "1" && value != "2" && value != "3") {
        report(diagnostics, sourceName, lineNumber, valueColumn, "opt is 0, 1, 2 or 3");
        continue;
      }
      out.opt = value;
      continue;
    }
    bool flag = false;
    if (!parseBoolToken(value, flag)) {
      report(diagnostics, sourceName, lineNumber, valueColumn, "expected yes/no/on/off/1/0");
      continue;
    }
    if (key == "lto") out.lto = flag;
    if (key == "static") out.linkStatic = flag;
    if (key == "strip") out.strip = flag;
    if (key == "emit_ir") out.emitIr = flag;
  }

  if (out.name.empty()) {
    report(diagnostics, sourceName, 0U, 0U, "a recipe needs a 'name'");
  }
  if (out.sources.empty()) {
    report(diagnostics, sourceName, 0U, 0U, "a recipe needs at least one 'source'");
  }
  if (out.title.empty()) out.title = out.name;
  return diagnostics.empty();
}

bool loadRecipe(const std::filesystem::path& path, Recipe& out, std::vector<Diagnostic>& diagnostics) {
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    report(diagnostics, path.string(), 0U, 0U, "cannot open the recipe");
    return false;
  }
  std::ostringstream text;
  text << input.rdbuf();
  if (input.bad()) {
    report(diagnostics, path.string(), 0U, 0U, "read error");
    return false;
  }
  out = Recipe{};
  out.root = std::filesystem::absolute(path).parent_path();
  if (!parseRecipe(text.str(), path.string(), out, diagnostics)) return false;
  if (!out.rootText.empty()) {
    // The recipe's own directory is the base and `root` moves it; the result
    // stays absolute, so a build from any cwd packages the same files.
    out.root = (out.root / out.rootText).lexically_normal();
  }
  return true;
}

}  // namespace kimia::kng
