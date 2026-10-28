#include <kimia/KGL.h>
#include <kimia/KGLTest.h>
#include <kimia/WorldIO.h>
#include <kimia_test.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;
using kimia::kgl::Diagnostic;
using kimia::kgl::GameProject;
using kimia::kgl::TestCase;
using kimia::kgl::TestRunOptions;
using kimia::usize;

void writeText(const fs::path& path, const std::string& content) {
  fs::create_directories(path.parent_path());
  std::ofstream file(path, std::ios::binary);
  file << content;
}

bool hasDiagnostic(const std::vector<Diagnostic>& diagnostics, const std::string& substring) {
  for (const Diagnostic& item : diagnostics) {
    if (item.message.find(substring) != std::string::npos) return true;
  }
  return false;
}

std::string validManifest() {
  return "# comments are ignored\n"
         "KIMIA_GAME 1\n"
         "game test-game\n"
         "title \"A \\\"quoted\\\" title فارسی\" # trailing comment\n"
         "world \"Worlds/street_iran.kimia\"\n"
         "target web\n";
}

}  // namespace

KIMIA_TEST(kgl_manifest_parser_supports_comments_quoted_utf8_and_escapes) {
  GameProject project;
  std::vector<Diagnostic> diagnostics;
  KIMIA_REQUIRE(kimia::kgl::parseProject(validManifest(), "valid.kgame", project, diagnostics));
  KIMIA_REQUIRE(diagnostics.empty());
  KIMIA_REQUIRE(project.id == "test-game");
  KIMIA_REQUIRE(project.title == "A \"quoted\" title فارسی");
  KIMIA_REQUIRE(project.world == "Worlds/street_iran.kimia");
  KIMIA_REQUIRE(project.target == "web");
}

KIMIA_TEST(kgl_manifest_parser_reports_source_locations_and_unknown_fields) {
  const std::string malformed =
      "KIMIA_GAME 1\n"
      "game valid-game\n"
      "title \"unterminated\n"
      "world \"Worlds/street_iran.kimia\"\n"
      "target web\n"
      "mystery value\n";
  GameProject project;
  std::vector<Diagnostic> diagnostics;
  KIMIA_REQUIRE(!kimia::kgl::parseProject(malformed, "bad.kgame", project, diagnostics));
  KIMIA_REQUIRE(hasDiagnostic(diagnostics, "unterminated quoted value"));
  KIMIA_REQUIRE(hasDiagnostic(diagnostics, "unknown field 'mystery'"));
  bool hasPreciseLocation = false;
  for (const Diagnostic& item : diagnostics) {
    if (item.message.find("unterminated quoted value") != std::string::npos) {
      hasPreciseLocation = item.source == "bad.kgame" && item.line == 3U && item.column == 7U;
    }
  }
  KIMIA_REQUIRE(hasPreciseLocation);
}

KIMIA_TEST(kgl_manifest_parser_rejects_duplicate_missing_and_unsupported_fields) {
  const std::string duplicate =
      "KIMIA_GAME 1\n"
      "game first-game\n"
      "game second-game\n"
      "title Demo\n"
      "world \"Worlds/street_iran.kimia\"\n"
      "target web\n";
  GameProject project;
  std::vector<Diagnostic> diagnostics;
  KIMIA_REQUIRE(!kimia::kgl::parseProject(duplicate, "duplicate.kgame", project, diagnostics));
  KIMIA_REQUIRE(hasDiagnostic(diagnostics, "duplicate field 'game'"));

  const std::string unsupported =
      "KIMIA_GAME 1\n"
      "game valid-game\n"
      "title Demo\n"
      "world \"Worlds/other.kimia\"\n"
      "target native\n";
  KIMIA_REQUIRE(!kimia::kgl::parseProject(unsupported, "unsupported.kgame", project, diagnostics));
  KIMIA_REQUIRE(hasDiagnostic(diagnostics, "supports target 'web' only"));
  KIMIA_REQUIRE(hasDiagnostic(diagnostics, "Worlds/street_iran.kimia"));

  KIMIA_REQUIRE(!kimia::kgl::parseProject("KIMIA_GAME 1\ngame x\n", "missing.kgame", project, diagnostics));
  KIMIA_REQUIRE(hasDiagnostic(diagnostics, "missing required field 'title'"));
}

KIMIA_TEST(kgl_manifest_parser_rejects_size_limits_and_noncanonical_ids) {
  GameProject project;
  std::vector<Diagnostic> diagnostics;
  std::string invalidId = validManifest();
  const std::string oldId = "game test-game";
  invalidId.replace(invalidId.find(oldId), oldId.size(), "game Bad-ID");
  KIMIA_REQUIRE(!kimia::kgl::parseProject(invalidId, "bad-id.kgame", project, diagnostics));
  KIMIA_REQUIRE(hasDiagnostic(diagnostics, "game id must be"));
  KIMIA_REQUIRE(!kimia::kgl::parseProject(std::string(65U * 1024U, 'x'), "large.kgame", project, diagnostics));
  KIMIA_REQUIRE(hasDiagnostic(diagnostics, "64 KiB size limit"));
}

KIMIA_TEST(kgl_project_validation_loads_world_and_checks_real_asset_files) {
  const fs::path root(KIMIA_SOURCE_DIR);
  const fs::path manifest = root / "Games/street_iran.kgame";
  GameProject project;
  std::vector<Diagnostic> diagnostics;
  usize checkedAssets = 0U;
  KIMIA_REQUIRE(kimia::kgl::loadProject(manifest, root, project, diagnostics, &checkedAssets));
  KIMIA_REQUIRE(project.id == "street-iran");
  KIMIA_REQUIRE(checkedAssets >= 20U);
  KIMIA_REQUIRE(diagnostics.empty());
}

KIMIA_TEST(kgl_project_validation_rejects_missing_and_escaping_assets) {
  const fs::path root = fs::path(KIMIA_TEST_TMP) / "kgl-invalid-world";
  const fs::path worldPath = root / "Worlds/street_iran.kimia";
  const std::string world =
      "# KIMIA scene v1\n"
      "e \"Ground\" mesh plane pos 0 0 0 scale 20 1 20 color 0.2 0.4 0.2 rough 0.9\n"
      "e \"Prop\" mesh cube pos 0 0 0 scale 1 1 1 meshfile \"assets/missing.obj\" rough 0.5\n";
  writeText(worldPath, world);
  GameProject project{"bad-assets", "Bad assets", "Worlds/street_iran.kimia", "web"};
  std::vector<Diagnostic> diagnostics;
  usize checkedAssets = 0U;
  KIMIA_REQUIRE(!kimia::kgl::validateProject(project, root, diagnostics, &checkedAssets));
  KIMIA_REQUIRE(checkedAssets == 1U);
  KIMIA_REQUIRE(hasDiagnostic(diagnostics, "missing asset: assets/missing.obj"));

  const std::string escapingWorld =
      "# KIMIA scene v1\n"
      "e \"Prop\" mesh cube pos 0 0 0 scale 1 1 1 meshfile \"../outside.obj\" rough 0.5\n";
  writeText(worldPath, escapingWorld);
  KIMIA_REQUIRE(!kimia::kgl::validateProject(project, root, diagnostics, &checkedAssets));
  KIMIA_REQUIRE(hasDiagnostic(diagnostics, "unsafe asset path"));
}

KIMIA_TEST(kgl_test_language_parses_engine_suite_and_checks_directives) {
  const std::string suite =
      "KIMIA_TESTS 1\n"
      "test \"quoted name and argv\" {\n"
      "  requires node\n"
      "  exec \"{node}\" \"Tests/file with spaces.cjs\"\n"
      "  expect-exit 0\n"
      "}\n";
  std::vector<TestCase> tests;
  std::vector<Diagnostic> diagnostics;
  KIMIA_REQUIRE(kimia::kgl::parseTestSuite(suite, "test.kgltest", tests, diagnostics));
  KIMIA_REQUIRE(tests.size() == 1U);
  KIMIA_REQUIRE(tests[0].name == "quoted name and argv");
  KIMIA_REQUIRE(tests[0].requirements.size() == 1U && tests[0].requirements[0] == "node");
  KIMIA_REQUIRE(tests[0].command.size() == 2U);
  KIMIA_REQUIRE(tests[0].command[1] == "Tests/file with spaces.cjs");
}

KIMIA_TEST(kgl_test_language_rejects_missing_exec_duplicate_exec_and_unclosed_block) {
  const std::string suite =
      "KIMIA_TESTS 1\n"
      "test \"no command\" {\n"
      "}\n"
      "test \"duplicate command\" {\n"
      "  exec \"echo\" first\n"
      "  exec \"echo\" second\n"
      "}\n"
      "test \"unclosed\" {\n"
      "  exec \"echo\" end\n";
  std::vector<TestCase> tests;
  std::vector<Diagnostic> diagnostics;
  KIMIA_REQUIRE(!kimia::kgl::parseTestSuite(suite, "invalid.kgltest", tests, diagnostics));
  KIMIA_REQUIRE(hasDiagnostic(diagnostics, "requires one exec statement"));
  KIMIA_REQUIRE(hasDiagnostic(diagnostics, "duplicate exec statement"));
  KIMIA_REQUIRE(hasDiagnostic(diagnostics, "unterminated test block"));
}

KIMIA_TEST(kgl_test_runner_executes_native_kgl_cli_and_reports_results) {
  const fs::path root(KIMIA_SOURCE_DIR);
  const fs::path build = fs::path(KIMIA_TEST_TMP).parent_path();
  const fs::path suitePath = fs::path(KIMIA_TEST_TMP) / "kgl-runner-self-test.kgltest";
  const std::string suite =
      "KIMIA_TESTS 1\n"
      "test \"run native manifest validator\" {\n"
      "  exec \"{build}/bin/kimia_kgl\" validate Games/street_iran.kgame --root \"{root}\"\n"
      "}\n"
      "test \"expected validation failure\" {\n"
      "  exec \"{build}/bin/kimia_kgl\" validate Tests/Fixtures/kgl_unsupported_target.kgame --root \"{root}\"\n"
      "  expect-exit 1\n"
      "}\n";
  writeText(suitePath, suite);
  TestRunOptions options;
  options.projectRoot = root;
  options.buildDirectory = build;
  std::ostringstream output;
  std::ostringstream error;
  KIMIA_REQUIRE(kimia::kgl::runTestSuite(suitePath, options, output, error));
  KIMIA_REQUIRE(error.str().empty());
  KIMIA_REQUIRE(output.str().find("[PASS] run native manifest validator") != std::string::npos);
  KIMIA_REQUIRE(output.str().find("2 passed, 0 failed") != std::string::npos);
}
