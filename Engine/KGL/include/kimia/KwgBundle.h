#pragma once

#include <kimia/KGL.h>
#include <kimia/Types.h>

#include <string>
#include <string_view>
#include <vector>

namespace kimia::kgl {

// --- KWG: KIMIA's web profile of KGL ---------------------------------------
//
// KWG is not a second language. It is what KGL's `target web` becomes once a
// project is turned into something a browser can open: the manifest is parsed by
// the same parser (`KGL.h`), the fields are the same fields, and a `.kwg` file is
// a KGL v1 manifest that names a wasm module. Everything here is the profile's
// extra half — the contract a module must satisfy and the page that hosts it.
//
// Why a profile and not a fork: KGL's quoting rule used to exist twice, once in
// the manifest reader and once in the test-suite reader, and the two disagreed
// about a column number (see KGLLex.h). A separate grammar with its own lexer and
// parser would multiply that by a whole language, and the one property that makes
// a browser build trustworthy — the wasm frame and the native frame being
// bit-identical, so a replay recorded on a phone replays on a desktop — would
// live in two heads instead of one.
//
// The bundler is a pure function of (manifest, shell template, module bytes) to
// text, and the page it writes is checked here rather than in a browser: a
// headless check is not proof the game rendered, but it is proof the page is
// well-formed and that the glue calls nothing the module does not export.

// The ABI is the whole interface between generated page and engine module.
// `kwg_frame` answers with a byte offset into linear memory — 0 is a valid
// answer, because wasm memory begins at 0. A module with nothing to draw fails
// `kwg_init` instead of smuggling a sentinel through the frame pointer. The
// page owns no rules: it instantiates, ticks a fixed timestep, paints the pixel
// buffer the module hands back, and forwards raw input events. Anything the game
// can do must be reachable through these names, or it does not belong in a KWG
// build. `kwg_event` is optional so a static demo module can omit it, but a
// module without it cannot be played, and `inspect` says so.
inline constexpr const char* const kKwgRequiredExports[] = {"kwg_init", "kwg_step", "kwg_frame",
                                                            "kwg_frame_width", "kwg_frame_height"};
inline constexpr const char* const kKwgOptionalExports[] = {"kwg_frame_bytes", "kwg_event", "kwg_reset"};

// `kwg_event(kind, a, b, c)` — kind is one of these. The numbers are stable
// because a recorded replay file stores them; renumbering one breaks every
// capture made before it, exactly like a world-format change.
enum class KwgEventKind : i32 {
  KeyDown = 1,
  KeyUp = 2,
  PointerDown = 3,
  PointerMove = 4,
  PointerUp = 5,
  Wheel = 6,
};

// One wasm export name plus its kind byte (the section's encoding).
struct KwgExport {
  std::string name;
  u32 kind = 0U;  // 0 function, 1 table, 2 memory, 3 global
};

// Options that change the emitted page, never the game.
struct BundleOptions {
  // Inline the module as base64 (one file, opens from a memory card or a
  // file:// link) or reference it as a sibling. A phone browser refuses to fetch
  // a sibling of a file:// document, so single-file is the default: the whole
  // point is that the owner can open the build without a server.
  bool inlineModule = true;
  std::string moduleUrl = "game.wasm";  // used when !inlineModule
  i32 viewWidth = 0;                    // 0 = let the page fit the window
  i32 viewHeight = 0;
};

struct BundleResult {
  std::string html;
  std::vector<Diagnostic> diagnostics;
  usize moduleBytes = 0U;   // size of the wasm the page carries
  usize pageBytes = 0U;     // size of the page itself
  std::vector<std::string> missingExports;

  bool ok() const { return diagnostics.empty() && missingExports.empty(); }
};

// --- base64 ----------------------------------------------------------------
//
// The page embeds the module as base64, so both directions live here: `encode`
// writes the payload, and `decode` is what `verify` uses to prove the payload
// that came back out of the page is byte-for-byte the module that went in. A
// bundler that only encodes cannot notice it just truncated a 2 MB module at a
// `</script>` boundary.
std::string base64Encode(const std::vector<u8>& bytes);
bool base64Decode(std::string_view text, std::vector<u8>& out, Diagnostic& error);

// Escapes text for an HTML data context (`<div>` body or a double-quoted
// attribute). The manifest's `title` is author-supplied and lands in the page;
// quoting it is not optional just because the author is the same person who
// builds the engine.
std::string escapeHtml(std::string_view text);

// --- module inspection ------------------------------------------------------
//
// Reads the wasm module's Export section (id 7) and nothing else. Malformed,
// truncated or oversized encodings are reported, not walked off: this runs on
// bytes a human dropped into a build directory, and the fix for a bad module is
// a diagnostic that names the byte offset.
bool readWasmExports(const std::vector<u8>& bytes, std::vector<KwgExport>& out, Diagnostic& error);

// Which required names a module does not export, in the order the ABI lists
// them. An empty vector means the module can be booted by the generated page.
std::vector<std::string> missingKwgExports(const std::vector<KwgExport>& exports);

// --- bundling ---------------------------------------------------------------
//
// `shellTemplate` is the page skeleton (Web/kwg-shell.html) with these tokens:
//   @KWG.TITLE@ @KWG.GAME@ @KWG.WORLD@ @KWG.WASM_B64@ @KWG.WASM_URL@ @KWG.VIEW@
// `sourceName` only appears in diagnostics.
bool bundleProject(const GameProject& project, std::string_view sourceName, std::string_view shellTemplate,
                   const std::vector<u8>& moduleBytes, const BundleOptions& options, BundleResult& out);

// Re-reads a page the bundler wrote and proves two things: the embedded module
// decodes to `moduleBytes` exactly, and every `kwg_*` name the glue calls is a
// name the ABI defines. The second half is what keeps the loader from quietly
// growing game logic — a call to a symbol nobody specified is a bug in the
// generator, and it should fail a test rather than a play session.
bool verifyBundle(std::string_view page, const std::vector<u8>& moduleBytes, std::vector<Diagnostic>& diagnostics);

}  // namespace kimia::kgl
