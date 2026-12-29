// KGL's web profile: the bundler that turns (manifest + wasm module) into one
// page. These tests never launch a browser, and they do not claim to: what they
// lock is that the page is well-formed, that its payload survived, and that the
// glue calls only the ABI. Whether a phone renders the frame is a different
// question, answered by Tools/kwg_wasm.sh + a device, and Documentation/Assets.md
// keeps those two facts apart on purpose.
#include <kimia/KGL.h>
#include <kimia/KwgBundle.h>
#include <kimia_test.h>

#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

using kimia::i32;
using kimia::u32;
using kimia::kgl::BundleOptions;
using kimia::kgl::BundleResult;
using kimia::kgl::Diagnostic;
using kimia::kgl::GameProject;
using kimia::kgl::KwgExport;
using kimia::u8;
using kimia::usize;
using kimia::kgl::base64Decode;
using kimia::kgl::base64Encode;
using kimia::kgl::escapeHtml;
using kimia::kgl::missingKwgExports;
using kimia::kgl::readWasmExports;
using kimia::kgl::verifyBundle;

std::vector<u8> bytes(const std::string& text) {
  return std::vector<u8>(text.begin(), text.end());
}

void putLeb(std::vector<u8>& out, u32 value) {
  do {
    u8 byte = static_cast<u8>(value & 0x7FU);
    value >>= 7U;
    if (value != 0U) byte = static_cast<u8>(byte | 0x80U);
    out.push_back(byte);
  } while (value != 0U);
}

// A module that parses: header, then one Export section listing `names` as
// functions. Nothing else is needed — the bundler reads that section and stops.
std::vector<u8> makeModule(const std::vector<std::string>& names) {
  std::vector<u8> body;
  putLeb(body, static_cast<u32>(names.size()));
  for (usize i = 0; i < names.size(); ++i) {
    const std::string& name = names[i];
    putLeb(body, static_cast<u32>(name.size()));
    body.insert(body.end(), name.begin(), name.end());
    // A real linker exports memory as kind 2, and the bundler prints the kind, so
    // the fixture has to carry one. (The first version of this helper wrote 0 for
    // everything and then asserted 2 — a test that agreed with its own mistake
    // until a real module disagreed with it.)
    body.push_back(name == "memory" ? 2U : 0U);
    putLeb(body, static_cast<u32>(i));
  }
  std::vector<u8> out = {0x00U, 'a', 's', 'm', 0x01U, 0x00U, 0x00U, 0x00U};
  out.push_back(7U);  // Export section
  putLeb(out, static_cast<u32>(body.size()));
  out.insert(out.end(), body.begin(), body.end());
  return out;
}

std::vector<u8> completeModule() {
  return makeModule({"kwg_init", "kwg_step", "kwg_frame", "kwg_frame_width", "kwg_frame_height", "kwg_event",
                     "memory"});
}

GameProject webProject() {
  GameProject project;
  project.id = "putting-green";
  project.title = "گرین putt";
  project.world = "Worlds/street_iran.kimia";
  project.target = "web";
  return project;
}

// The smallest shell that uses every token the bundler knows. The real
// Web/kwg-shell.html is checked separately, so a template here cannot drift into
// testing itself.
constexpr const char* kShell =
    "<title>@KWG.TITLE@</title>"
    "<div data-game=\"@KWG.GAME@\" data-world=\"@KWG.WORLD@\"></div>"
    "<script id=\"kwg-module\" type=\"text/plain\">@KWG.WASM_B64@</script>"
    "<script>var view=[@KWG.VIEW@],url='@KWG.WASM_URL@';"
    "exports.kwg_init(1,1);exports.kwg_step(1);exports.kwg_frame();"
    "exports.kwg_frame_width();exports.kwg_frame_height();exports.kwg_event(0,0,0,0);</script>";

BundleResult bundleOf(const GameProject& project, const std::vector<u8>& module, const BundleOptions& options = {}) {
  BundleResult result;
  kimia::kgl::bundleProject(project, "test.kwg", kShell, module, options, result);
  return result;
}

std::string readFile(const std::string& path, bool& ok) {
  std::ifstream stream(path, std::ios::binary);
  std::ostringstream buffer;
  buffer << stream.rdbuf();
  ok = stream.good() || !buffer.str().empty();
  return buffer.str();
}

}  // namespace

// --- base64: the payload's only round trip --------------------------------

KIMIA_TEST(kwg_base64_matches_the_rfc_4648_vectors) {
  KIMIA_REQUIRE(base64Encode({}) == "");
  KIMIA_REQUIRE(base64Encode(bytes("f")) == "Zg==");
  KIMIA_REQUIRE(base64Encode(bytes("fo")) == "Zm8=");
  KIMIA_REQUIRE(base64Encode(bytes("foo")) == "Zm9v");
  KIMIA_REQUIRE(base64Encode(bytes("foobar")) == "Zm9vYmFy");

  // Every byte value, so the 1-, 2- and 3-remainder paths are all covered by
  // content and not just by length.
  std::vector<u8> all;
  for (int value = 0; value < 256; ++value) all.push_back(static_cast<u8>(value));
  std::vector<u8> back;
  Diagnostic error;
  KIMIA_REQUIRE(base64Decode(base64Encode(all), back, error));
  KIMIA_REQUIRE(back == all);
}

KIMIA_TEST(kwg_base64_decode_rejects_what_a_corrupt_embed_looks_like) {
  std::vector<u8> out;
  Diagnostic error;
  KIMIA_REQUIRE(!base64Decode("Zm9v!", out, error));          // outside the alphabet
  KIMIA_REQUIRE(!base64Decode("Zm9=v", out, error));          // data after padding
  KIMIA_REQUIRE(!base64Decode("Zm9v====", out, error));       // padding run too long
  KIMIA_REQUIRE(error.message.find("padding") != std::string::npos);
  // Newlines are legal: a wrapped payload is still one payload, and a page that
  // base64's 2 MB module across lines is the normal case, not the exception.
  KIMIA_REQUIRE(base64Decode("Zm9v\n YmFy", out, error));
  const std::string text(out.begin(), out.end());
  KIMIA_REQUIRE(text == "foobar");
}

KIMIA_TEST(kwg_escapes_the_title_the_author_wrote) {
  // The manifest is authored text and the page trusts it. A title carrying a tag
  // would otherwise close the element it sits in.
  KIMIA_REQUIRE(escapeHtml("<b onclick=\"x\">&'</b>") == "&lt;b onclick=&quot;x&quot;&gt;&amp;&#39;&lt;/b&gt;");
}

// --- the wasm reader: a diagnostic that names the byte, not a crash --------

KIMIA_TEST(kwg_reader_walks_the_export_section) {
  std::vector<KwgExport> exports;
  Diagnostic error;
  const std::vector<u8> module = completeModule();
  KIMIA_REQUIRE(readWasmExports(module, exports, error));
  KIMIA_REQUIRE(exports.size() == 7U);
  KIMIA_REQUIRE(exports[0].name == "kwg_init");
  KIMIA_REQUIRE(exports[6].name == "memory");
  KIMIA_REQUIRE(exports[6].kind == 2U);  // memory, not a function
}

KIMIA_TEST(kwg_reader_refuses_malformed_modules) {
  std::vector<KwgExport> exports;
  Diagnostic error;
  KIMIA_REQUIRE(!readWasmExports({0x00U, 'a', 's'}, exports, error));       // short header
  KIMIA_REQUIRE(error.message.find("header") != std::string::npos);
  KIMIA_REQUIRE(!readWasmExports(bytes("\x00wasm\x01\x00\x00\x00"), exports, error));  // wrong magic
  std::vector<u8> newer = completeModule();
  newer[4] = 2U;
  KIMIA_REQUIRE(!readWasmExports(newer, exports, error));                   // unknown version
  KIMIA_REQUIRE(error.message.find("version") != std::string::npos);

  // A section whose size runs past the end is the classic truncated download.
  std::vector<u8> truncated = completeModule();
  truncated.resize(truncated.size() - 3U);
  KIMIA_REQUIRE(!readWasmExports(truncated, exports, error));
  KIMIA_REQUIRE(!error.message.empty());

  // No Export section at all: nothing to call, which the page would discover as
  // a blank canvas and nobody would connect back to the linker.
  const std::vector<u8> bare = {0x00U, 'a', 's', 'm', 0x01U, 0x00U, 0x00U, 0x00U};
  KIMIA_REQUIRE(!readWasmExports(bare, exports, error));
  KIMIA_REQUIRE(error.message.find("Export") != std::string::npos);
}

KIMIA_TEST(kwg_abi_check_names_everything_that_is_missing) {
  std::vector<KwgExport> exports;
  Diagnostic error;
  KIMIA_REQUIRE(readWasmExports(makeModule({"kwg_init"}), exports, error));
  const std::vector<std::string> missing = missingKwgExports(exports);
  // Reported in ABI order, so the message reads as a checklist rather than as
  // whatever hash order the module happened to use.
  KIMIA_REQUIRE(missing.size() == 4U);
  KIMIA_REQUIRE(missing[0] == "kwg_step");
  KIMIA_REQUIRE(missing[3] == "kwg_frame_height");
  KIMIA_REQUIRE(missingKwgExports([&] {
    std::vector<KwgExport> full;
    Diagnostic unused;
    readWasmExports(completeModule(), full, unused);
    return full;
  }())
                    .empty());
}

// --- bundling -------------------------------------------------------------

KIMIA_TEST(kwg_bundle_writes_one_self_opening_page) {
  const std::vector<u8> module = completeModule();
  const BundleResult result = bundleOf(webProject(), module);
  KIMIA_REQUIRE(result.ok());
  KIMIA_REQUIRE(result.diagnostics.empty());
  KIMIA_REQUIRE(result.moduleBytes == module.size());
  KIMIA_REQUIRE(result.pageBytes == result.html.size());

  // No token may survive: a page whose script reads the literal text
  // "@KWG.WASM_B64@" as its module is a blank screen and a confusing one.
  KIMIA_REQUIRE(result.html.find("@KWG.") == std::string::npos);
  KIMIA_REQUIRE(result.html.find(base64Encode(module)) != std::string::npos);
  KIMIA_REQUIRE(result.html.find("گرین putt") != std::string::npos);
  KIMIA_REQUIRE(result.html.find("putting-green") != std::string::npos);

  std::vector<Diagnostic> verifyErrors;
  KIMIA_REQUIRE(verifyBundle(result.html, module, verifyErrors));
  KIMIA_REQUIRE(verifyErrors.empty());
}

KIMIA_TEST(kwg_bundle_can_point_at_a_sibling_module_instead) {
  BundleOptions options;
  options.inlineModule = false;
  options.moduleUrl = "putting.wasm";
  const BundleResult result = bundleOf(webProject(), completeModule(), options);
  KIMIA_REQUIRE(result.ok());
  KIMIA_REQUIRE(result.html.find("putting.wasm") != std::string::npos);
  // The inline element stays in the page but empty, so the loader takes its
  // fetch branch instead of decoding nothing as a module.
  KIMIA_REQUIRE(result.html.find("<script id=\"kwg-module\" type=\"text/plain\"></script>") != std::string::npos);
}

KIMIA_TEST(kwg_bundle_pins_the_view_when_a_test_asks) {
  BundleOptions options;
  options.viewWidth = 480;
  options.viewHeight = 270;
  const BundleResult result = bundleOf(webProject(), completeModule(), options);
  KIMIA_REQUIRE(result.ok());
  KIMIA_REQUIRE(result.html.find("var view=[480, 270]") != std::string::npos);
  // Zero means "fit the window", which the loader reads as an empty array.
  const BundleResult autoResult = bundleOf(webProject(), completeModule());
  KIMIA_REQUIRE(autoResult.html.find("var view=[]") != std::string::npos);
}

KIMIA_TEST(kwg_bundle_refuses_a_project_that_is_not_for_the_web) {
  GameProject desktop = webProject();
  desktop.target = "pc";
  const BundleResult result = bundleOf(desktop, completeModule());
  KIMIA_REQUIRE(!result.ok());
  KIMIA_REQUIRE(result.html.empty());
  KIMIA_REQUIRE(result.diagnostics.size() == 1U);
  KIMIA_REQUIRE(result.diagnostics[0].message.find("target web") != std::string::npos);
  KIMIA_REQUIRE(result.diagnostics[0].source == "test.kwg");
}

KIMIA_TEST(kwg_bundle_refuses_a_module_the_page_cannot_boot) {
  // A module missing kwg_frame would produce a page that loads, sits black, and
  // says nothing — the exact failure a bundler exists to turn into a message.
  const BundleResult result = bundleOf(webProject(), makeModule({"kwg_init", "kwg_step"}));
  KIMIA_REQUIRE(!result.ok());
  KIMIA_REQUIRE(result.missingExports.size() == 3U);
  KIMIA_REQUIRE(result.diagnostics[0].message.find("kwg_frame") != std::string::npos);
}

KIMIA_TEST(kwg_verify_notices_a_payload_that_did_not_survive) {
  const std::vector<u8> module = completeModule();
  BundleResult result = bundleOf(webProject(), module);
  KIMIA_REQUIRE(result.ok());

  // One flipped character inside the payload: the page still parses and the
  // module still instantiates nothing useful. Only a round-trip check catches it.
  const usize marker = result.html.find(base64Encode(module));
  KIMIA_REQUIRE(marker != std::string::npos);
  result.html[marker + 8U] = result.html[marker + 8U] == 'A' ? 'B' : 'A';

  std::vector<Diagnostic> diagnostics;
  KIMIA_REQUIRE(!verifyBundle(result.html, module, diagnostics));
  KIMIA_REQUIRE(diagnostics[0].message.find("round trip") != std::string::npos);
}

KIMIA_TEST(kwg_verify_rejects_glue_that_calls_beyond_the_abi) {
  // The rule that keeps this a profile instead of a JS game: if the page reaches
  // for a symbol the ABI does not define, the generator invented an interface.
  const std::string page =
      std::string("<script id=\"kwg-module\" type=\"text/plain\">") + base64Encode(completeModule()) +
      "</script><script>exports.kwg_teleport_ball(0);</script>";
  std::vector<Diagnostic> diagnostics;
  KIMIA_REQUIRE(!verifyBundle(page, completeModule(), diagnostics));
  KIMIA_REQUIRE(diagnostics[0].message.find("kwg_teleport_ball") != std::string::npos);
}

// --- the real shell: the contract between two files that never meet --------

KIMIA_TEST(kwg_shipped_shell_uses_only_tokens_the_bundler_fills) {
#ifndef KIMIA_SOURCE_DIR
  KIMIA_REQUIRE(false);  // the build must define it, or this test proves nothing
#else
  bool ok = false;
  const std::string shell = readFile(std::string(KIMIA_SOURCE_DIR) + "/Web/kwg-shell.html", ok);
  KIMIA_REQUIRE(ok);
  KIMIA_REQUIRE(!shell.empty());

  usize cursor = 0U;
  usize tokens = 0U;
  while (true) {
    const usize found = shell.find("@KWG.", cursor);
    if (found == std::string::npos) break;
    const usize end = shell.find('@', found + 5U);
    KIMIA_REQUIRE(end != std::string::npos);
    const std::string token = shell.substr(found, end - found + 1U);
    // Every one of these is replaced in bundleProject(); a token outside the
    // list means someone edited the shell and the bundler never heard about it.
    KIMIA_REQUIRE(token == "@KWG.TITLE@" || token == "@KWG.GAME@" || token == "@KWG.WORLD@" ||
                  token == "@KWG.WASM_B64@" || token == "@KWG.WASM_URL@" || token == "@KWG.VIEW@");
    ++tokens;
    cursor = end + 1U;
  }
  KIMIA_REQUIRE(tokens >= 6U);

  // And it bundles: feeding the real template through the bundler is the only
  // way to notice the shell grew a token the substituter does not know.
  BundleResult result;
  kimia::kgl::bundleProject(webProject(), "kwg-shell.html", shell, completeModule(), BundleOptions{}, result);
  KIMIA_REQUIRE(result.ok());
  KIMIA_REQUIRE(result.html.find("@KWG.") == std::string::npos);

  // The payload element must be readable by the loader's lookup: both sides
  // spell the id, and a rename on one side is a silent black canvas.
  KIMIA_REQUIRE(shell.find("id=\"kwg-module\"") != std::string::npos);
  KIMIA_REQUIRE(shell.find("getElementById('kwg-module')") != std::string::npos ||
                shell.find("getElementById(\"kwg-module\")") != std::string::npos);
#endif
}
