// The host of a KNG built *from* a KGL project. It is the smallest honest
// answer to "what does a native package of a KGL game carry": the game's own
// manifest and world, and a payload that runs KGL's real parser on them —
// `kimia::kgl::loadProject`, the same function the desktop and Android builds
// use, not a re-implementation and not a text scan.
//
// What this is NOT: it does not boot LogicRuntime, so the game's rules are not
// executing here. KNG packages what a build produced and records that fact in
// its notes; a KGL program still runs interpreted until an AOT backend exists
// (Documentation/KNG.md §۱۰). A host that only read two strings from a file
// would have been a fake, so it validates the whole project instead — the
// model, texture and clip files have to be inside the package for this to
// reach zero, and that is the part worth proving.
#include <kimia/KGL.h>

#include <cstdlib>
#include <filesystem>
#include <iostream>

int main() {
  const char* fromLauncher = std::getenv("KNG_ROOT");
  const std::filesystem::path root = (fromLauncher != nullptr && fromLauncher[0] != '\0')
                                         ? std::filesystem::path(fromLauncher)
                                         : std::filesystem::current_path();

  kimia::kgl::GameProject project;
  std::vector<kimia::kgl::Diagnostic> diagnostics;
  kimia::usize checked = 0U;
  if (!kimia::kgl::loadProject(root / "Games" / "street_iran.kgame", root, project, diagnostics, &checked)) {
    for (const kimia::kgl::Diagnostic& diagnostic : diagnostics) {
      std::cerr << "XX " << diagnostic.source;
      if (diagnostic.line != 0U) std::cerr << ':' << diagnostic.line << ':' << diagnostic.column;
      std::cerr << ": " << diagnostic.message << '\n';
    }
    std::cerr << "KNG-HOST the packaged KGL project did not validate\n";
    return 1;
  }
  std::cout << "KNG-HOST native payload ran KGL's own parser\n";
  std::cout << "KNG-HOST game=" << project.id << " title=" << project.title << " world=" << project.world
            << " target=" << project.target << " assets_checked=" << checked << '\n';
  return 0;
}
