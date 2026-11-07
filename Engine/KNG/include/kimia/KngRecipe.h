#pragma once

#include <kimia/KGL.h>      // for Diagnostic — see the note below
#include <kimia/KngFormat.h>

#include <filesystem>
#include <string>
#include <vector>

namespace kimia::kng {

// One shape for "a file, a line, a column, a sentence" in this repo. KGL owns
// it because KGL was there first, and KNG reports through it instead of
// keeping a second copy that could drift (the same reason KGL has one manifest
// reader and not two).
using kimia::kgl::Diagnostic;

// A build recipe (`*.kngproj`): what to compile, for which target, with which
// files to carry along. Deliberately flat — `key = value`, repeatable keys,
// `#` comments, no expressions, no includes, no conditionals.
//
// This is not a second language and must not grow into one. It parses a build
// description, nothing else; the moment a recipe needs *semantics* it belongs
// in the KGL manifest (Engine/KGL), which is parsed by exactly one reader in
// this repo, and this struct should gain a call to it, not a grammar of its
// own. The note at the top of Engine/KGL/include/kimia/KGLLex.h explains what
// a second copy of that logic has already cost once.
struct Recipe {
  std::string name;                        // `name = kng-smoke`  → file stem of the package
  std::string title;                       // `title = …`        → display text
  std::string language = "cxx";            // `language = cxx|kgl|csharp`
  std::string target;                      // `target = auto|windows-x64|…`
  std::vector<std::string> sources;        // `source = path`
  std::vector<std::string> includes;       // `include = dir`
  std::vector<std::string> defines;        // `define = KIMIA_TRACE`
  std::vector<std::string> flags;          // `flag = -fno-exceptions` (allowlisted)
  std::vector<std::string> assets;         // `asset = dir` or `asset = dir=sub/path`
  std::vector<std::string> shaders;        // `shader = dir[=sub]`
  std::vector<std::string> links;          // `link = build/libkimia_kgl.a` — archives and objects, files only
  std::string project;                     // `project = Games/x.kgame` (KGL manifest)
  std::string rootText;                    // `root = ../..` — the raw value; `root` below is what it resolves to
  std::string opt = "2";                   // `opt = 0|1|2|3`
  bool lto = false;                        // `lto = yes`
  bool linkStatic = false;                 // `static = yes` (musl / /MT — nothing to install)
  bool strip = true;                       // `strip = no` keeps symbols
  bool emitIr = false;                     // `emit_ir = yes` (clang/zig only)
  std::vector<std::pair<std::string, std::string>> notes;  // `note = key=value`

  // Every path in a recipe is relative to `root` (the recipe's own directory
  // when `root` is absent). A project that lives in Examples/ can then name
  // `Engine/Physics/src/Physics.cpp` the way the rest of the repo does,
  // instead of writing `../../` five times.
  std::filesystem::path root;
};

// The flags a recipe may add. Anything that changes what "native" means
// (-flto, -fuse-ld, -static, a different -target, -shared) or that turns the
// security checks off is refused: a recipe that can pick the linker can pick a
// linker that is not there, and the package would still look fine.
bool flagAllowed(const std::string& flag, std::string& reason);

// "yes"/"no"/"on"/"off"/"1"/"0" — the same set of spellings the engine's other
// text formats accept. Anything else is a diagnostic, not a silent false.
bool parseBoolToken(const std::string& text, bool& out);

bool parseRecipe(std::string_view text, const std::string& sourceName, Recipe& out,
                 std::vector<Diagnostic>& diagnostics);
bool loadRecipe(const std::filesystem::path& path, Recipe& out, std::vector<Diagnostic>& diagnostics);

}  // namespace kimia::kng
