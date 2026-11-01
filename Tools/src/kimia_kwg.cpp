// kimia_kwg — the KIMIA Web Game bundler.
//
//   kimia_kwg bundle  --project game.kwg --wasm game.wasm --out game.html
//   kimia_kwg inspect --wasm game.wasm
//   kimia_kwg verify  --page game.html --wasm game.wasm
//
// `bundle` reads a KGL v1 manifest (the same parser the desktop and Android
// paths use — a `.kwg` file is a KGL manifest whose `target` is `web`), checks the
// module exports the KWG ABI, and writes a page. By default the module is inlined
// as base64 so the result is ONE file that opens from a memory card: a phone
// browser refuses to fetch a sibling of a file:// document, and "copy one file to
// the phone and tap it" is the whole delivery model here.
//
// This tool does not compile anything. Turning KGL source into a wasm module needs
// a wasm toolchain, which is the Emscripten target in CMakeLists.txt (and the zig
// fallback in Tools/kwg_wasm.sh); the bundler is what turns its output into
// something a browser can open, and that split is why `bundle` is testable with no
// toolchain and no browser present.
#include <kimia/KGL.h>
#include <kimia/KwgBundle.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

using kimia::usize;
using kimia::kgl::BundleOptions;
using kimia::kgl::BundleResult;
using kimia::kgl::Diagnostic;
using kimia::kgl::GameProject;
using kimia::kgl::KwgExport;

void usage(const char* executable) {
  std::cerr
      << "KIMIA Web Game (KWG) bundler — KGL's `target web` profile\n"
      << "  " << executable << " bundle  --project FILE.kwg [--root DIR] --wasm FILE [--out FILE]\n"
      << "                      [--shell FILE.html] [--external] [--view WxH] [--verify]\n"
      << "  " << executable << " inspect --wasm FILE\n"
      << "  " << executable << " verify  --page FILE --wasm FILE\n"
      << "\n"
      << "A .kwg file is a KGL v1 manifest with `target web`. Nothing is recompiled\n"
      << "here: the wasm module is produced by the engine's web build (see\n"
      << "Documentation/KWG.md) and this tool only wraps it in a page.\n";
}

void printDiagnostics(const std::vector<Diagnostic>& diagnostics) {
  for (const Diagnostic& diagnostic : diagnostics) {
    std::cerr << diagnostic.source;
    if (diagnostic.line != 0U) {
      std::cerr << ':' << diagnostic.line;
      if (diagnostic.column != 0U) std::cerr << ':' << diagnostic.column;
    }
    std::cerr << ": error: " << diagnostic.message << '\n';
  }
}

bool readFile(const std::filesystem::path& path, std::vector<kimia::u8>& out, std::string& error) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    error = "cannot open " + path.string();
    return false;
  }
  std::ostringstream buffer;
  buffer << stream.rdbuf();
  const std::string text = buffer.str();
  out.assign(text.begin(), text.end());
  return true;
}

bool readText(const std::filesystem::path& path, std::string& out, std::string& error) {
  std::vector<kimia::u8> bytes;
  if (!readFile(path, bytes, error)) return false;
  out.assign(bytes.begin(), bytes.end());
  return true;
}

// `--view 480x270`, so a test can pin the resolution instead of inheriting the
// window size of whoever ran it.
bool parseView(const std::string& text, BundleOptions& options, std::string& error) {
  const usize separator = text.find('x');
  if (separator == std::string::npos) {
    error = "expected WIDTHxHEIGHT, got \"" + text + "\"";
    return false;
  }
  try {
    options.viewWidth = std::stoi(text.substr(0, separator));
    options.viewHeight = std::stoi(text.substr(separator + 1U));
  } catch (const std::exception&) {
    error = "expected WIDTHxHEIGHT, got \"" + text + "\"";
    return false;
  }
  if (options.viewWidth <= 0 || options.viewHeight <= 0) {
    error = "view size must be positive";
    return false;
  }
  return true;
}

// The shell lives with the engine, not with the game: a project that ships its own
// template overrides it with --shell, and the fallback walks up from the project
// root so a build run from any directory finds it.
std::filesystem::path findShell(const std::filesystem::path& root) {
  for (std::filesystem::path candidate = root;; candidate = candidate.parent_path()) {
    const std::filesystem::path shell = candidate / "Web" / "kwg-shell.html";
    if (std::filesystem::exists(shell)) return shell;
    if (candidate == candidate.parent_path()) return {};
  }
}

int commandBundle(int argc, char** argv) {
  std::filesystem::path projectPath;
  std::filesystem::path root;
  std::filesystem::path wasmPath;
  std::filesystem::path outPath;
  std::filesystem::path shellPath;
  std::string viewText;
  BundleOptions options;  // defaults to the single-file (inlined) page
  bool rootSeen = false;
  bool verifyRequested = false;

  for (int index = 1; index < argc; ++index) {
    const std::string argument(argv[index]);
    auto takePath = [&](std::filesystem::path& target) {
      if (index + 1 >= argc) return false;
      target = argv[++index];
      return true;
    };
    if (argument == "--project") {
      if (!takePath(projectPath)) return 2;
    } else if (argument == "--root") {
      if (!takePath(root)) return 2;
      rootSeen = true;
    } else if (argument == "--wasm") {
      if (!takePath(wasmPath)) return 2;
    } else if (argument == "--out") {
      if (!takePath(outPath)) return 2;
    } else if (argument == "--shell") {
      if (!takePath(shellPath)) return 2;
    } else if (argument == "--view") {
      if (index + 1 >= argc) return 2;
      viewText = argv[++index];
    } else if (argument == "--external") {
      options.inlineModule = false;  // reference the .wasm beside the page instead of inlining it
    } else if (argument == "--verify") {
      verifyRequested = true;
    } else {
      std::cerr << "unknown argument: " << argument << '\n';
      return 2;
    }
  }
  if (projectPath.empty() || wasmPath.empty()) {
    usage(argv[0]);
    return 2;
  }
  if (!rootSeen) root = std::filesystem::current_path();

  std::string error;
  // The sibling name is decided BEFORE bundling: the shell's @KWG.WASM_URL@ token
  // and the file the bundler writes next to the page have to agree, and reading
  // outPath after the substitution produced a page pointing at nothing.
  options.moduleUrl = outPath.empty() ? std::string("game.wasm") : (outPath.stem().string() + ".wasm");
  if (!viewText.empty() && !parseView(viewText, options, error)) {
    std::cerr << "error: --view " << error << '\n';
    return 2;
  }

  std::vector<Diagnostic> diagnostics;
  GameProject project;
  usize checkedAssets = 0U;
  if (!kimia::kgl::loadProject(projectPath, root, project, diagnostics, &checkedAssets)) {
    printDiagnostics(diagnostics);
    return 1;
  }

  std::vector<kimia::u8> moduleBytes;
  if (!readFile(wasmPath, moduleBytes, error)) {
    std::cerr << "error: " << error << '\n';
    return 1;
  }

  if (shellPath.empty()) shellPath = findShell(root);
  std::string shell;
  if (shellPath.empty() || !readText(shellPath, shell, error)) {
    std::cerr << "error: no shell template: pass --shell Web/kwg-shell.html (looked up Web/kwg-shell.html above "
              << root.string() << ")\n";
    return 1;
  }

  BundleResult result;
  if (!kimia::kgl::bundleProject(project, projectPath.string(), shell, moduleBytes, options, result)) {
    printDiagnostics(result.diagnostics);
    for (const std::string& name : result.missingExports) std::cerr << "missing export: " << name << '\n';
    return 1;
  }
  if (!options.inlineModule) {
    std::ofstream sibling(std::filesystem::path(outPath).parent_path() / options.moduleUrl, std::ios::binary);
    sibling.write(reinterpret_cast<const char*>(moduleBytes.data()), static_cast<std::streamsize>(moduleBytes.size()));
  }

  if (outPath.empty()) {
    std::cout << result.html;
  } else {
    std::ofstream stream(outPath, std::ios::binary);
    if (!stream) {
      std::cerr << "error: cannot write " << outPath.string() << '\n';
      return 1;
    }
    stream.write(result.html.data(), static_cast<std::streamsize>(result.html.size()));
  }

  if (verifyRequested) {
    std::vector<Diagnostic> verifyErrors;
    if (!kimia::kgl::verifyBundle(result.html, moduleBytes, verifyErrors)) {
      printDiagnostics(verifyErrors);
      return 1;
    }
  }

  std::cout << "KWG bundle ok: " << project.title << " (" << project.id << ")\n"
            << "  module " << result.moduleBytes << " bytes inlined " << (options.inlineModule ? "yes" : "no")
            << ", page " << result.pageBytes << " bytes, assets checked " << checkedAssets << '\n';
  if (!options.inlineModule) std::cout << "  sibling module: " << options.moduleUrl << '\n';
  return 0;
}

int commandWasm(const char* executable, int argc, char** argv, bool verifyPage) {
  std::filesystem::path wasmPath;
  std::filesystem::path pagePath;
  for (int index = 1; index < argc; ++index) {
    const std::string argument(argv[index]);
    if (argument == "--wasm") {
      if (index + 1 >= argc) return 2;
      wasmPath = argv[++index];
    } else if (argument == "--page") {
      if (index + 1 >= argc) return 2;
      pagePath = argv[++index];
    } else {
      std::cerr << "unknown argument: " << argument << '\n';
      return 2;
    }
  }
  if (wasmPath.empty() || (verifyPage && pagePath.empty())) {
    usage(executable);
    return 2;
  }

  std::string error;
  std::vector<kimia::u8> moduleBytes;
  if (!readFile(wasmPath, moduleBytes, error)) {
    std::cerr << "error: " << error << '\n';
    return 1;
  }

  std::vector<KwgExport> exports;
  Diagnostic parseError;
  if (!kimia::kgl::readWasmExports(moduleBytes, exports, parseError)) {
    printDiagnostics({parseError});
    return 1;
  }

  const std::vector<std::string> missing = kimia::kgl::missingKwgExports(exports);
  std::cout << "exports (" << exports.size() << "):";
  for (const KwgExport& entry : exports) std::cout << ' ' << entry.name;
  std::cout << '\n';
  if (!missing.empty()) {
    std::cout << "KWG ABI: incomplete\n";
    for (const std::string& name : missing) std::cout << "  missing: " << name << '\n';
  } else {
    std::cout << "KWG ABI: complete";
    const bool canReceiveInput =
        std::any_of(exports.begin(), exports.end(), [](const KwgExport& entry) { return entry.name == "kwg_event"; });
    std::cout << (canReceiveInput ? " (input wired)" : " (read-only: no kwg_event, so the page can show but not play)")
              << '\n';
  }

  if (verifyPage) {
    std::string page;
    if (!readText(pagePath, page, error)) {
      std::cerr << "error: " << error << '\n';
      return 1;
    }
    std::vector<Diagnostic> diagnostics;
    if (!kimia::kgl::verifyBundle(page, moduleBytes, diagnostics)) {
      printDiagnostics(diagnostics);
      return 1;
    }
    std::cout << "page check ok: " << pagePath.string() << " carries this module byte for byte\n";
  }
  return missing.empty() ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    usage(argv[0]);
    return 2;
  }
  const std::string command(argv[1]);
  if (command == "bundle") return commandBundle(argc - 1, argv + 1);
  if (command == "inspect") return commandWasm(argv[0], argc - 1, argv + 1, false);
  if (command == "verify") return commandWasm(argv[0], argc - 1, argv + 1, true);
  std::cerr << "unknown command: " << command << '\n';
  usage(argv[0]);
  return 2;
}
