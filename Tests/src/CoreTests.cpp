#include <kimia/Log.h>
#include <kimia/Profiler.h>
#include <kimia/TextFormat.h>
#include <kimia/Time.h>
#include <kimia/Version.h>
#include <kimia_test.h>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <limits>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

KIMIA_TEST(types_are_stable) {
  KIMIA_REQUIRE(sizeof(kimia::i32) == 4U);
  KIMIA_REQUIRE(sizeof(kimia::f32) == 4U);
}

KIMIA_TEST(fixed_step_caps_work) {
  kimia::FixedTimeStep clock(0.1, 5U);
  kimia::u32 steps = clock.advance(2.0, [](kimia::f64) {});
  KIMIA_REQUIRE(steps == 5U);
  KIMIA_REQUIRE(std::abs(clock.interpolation()) < 0.000001);
}

KIMIA_TEST(fixed_step_accumulates_fraction) {
  kimia::FixedTimeStep clock(0.1);
  kimia::u32 total = 0U;
  total += clock.advance(0.06, [](kimia::f64) {});
  total += clock.advance(0.06, [](kimia::f64) {});
  KIMIA_REQUIRE(total == 1U);
  KIMIA_REQUIRE(clock.interpolation() > 0.1 && clock.interpolation() < 0.3);
}

KIMIA_TEST(logger_sink_receives_message) {
  bool received = false;
  kimia::Logger::instance().setSink([&received](kimia::LogLevel level, const std::string& message) {
    received = level == kimia::LogLevel::Info && message == "hello";
  });
  kimia::log(kimia::LogLevel::Info, "hello");
  kimia::Logger::instance().setSink({});
  KIMIA_REQUIRE(received);
}

KIMIA_TEST(profiler_records_scope) {
  kimia::Profiler::instance().clear();
  {
    kimia::ScopedProfile sample("core");
  }
  const auto samples = kimia::Profiler::instance().samples();
  KIMIA_REQUIRE(samples.size() == 1U);
  KIMIA_REQUIRE(samples.front().name == "core");
  KIMIA_REQUIRE(samples.front().milliseconds >= 0.0);
}

KIMIA_TEST(engine_version_is_semantic_and_written_down) {
  // Version.h and CMakeLists.txt carry the same literal.
  KIMIA_REQUIRE(std::string(kimia::kEngineVersion) == KIMIA_CMAKE_VERSION);
  // MAJOR.MINOR.PATCH, and the numeric fields spell exactly the same string.
  char rebuilt[32];
  std::snprintf(rebuilt, sizeof(rebuilt), "%u.%u.%u", kimia::kEngineVersionMajor, kimia::kEngineVersionMinor,
                kimia::kEngineVersionPatch);
  KIMIA_REQUIRE(std::string(kimia::kEngineVersion) == rebuilt);
  KIMIA_REQUIRE(std::string(kimia::kEngineVersionString) == std::string("KIMIA ") + kimia::kEngineVersion);
  // Every release is written down: the NEWEST entry of CHANGELOG.md (the first
  // «## نسخهٔ» heading) is this version — a bump without its notebook entry fails.
  std::FILE* file = std::fopen(KIMIA_SOURCE_DIR "/CHANGELOG.md", "rb");
  KIMIA_REQUIRE(file != nullptr);
  std::string text;
  char chunk[4096];
  for (;;) {
    const std::size_t got = std::fread(chunk, 1U, sizeof(chunk), file);
    text.append(chunk, got);
    if (got < sizeof(chunk)) break;
  }
  std::fclose(file);
  const std::string heading = "## نسخهٔ ";
  const std::size_t first = text.find(heading);
  KIMIA_REQUIRE(first != std::string::npos);
  const std::string version = kimia::kEngineVersion;
  KIMIA_REQUIRE(text.compare(first + heading.size(), version.size(), version) == 0);
  const char after = text[first + heading.size() + version.size()];
  KIMIA_REQUIRE(after == ' ' || after == '\n');  // "0.1.0 —", not "0.1.01"
}

KIMIA_TEST(text_format_number_parse_refuses_what_is_not_a_number) {
  // std::stod reads "inf" and "nan". A NaN passes every clamp (each
  // comparison with it is false) and poisons what it touches, so the shared
  // strict parse used by the profile and world readers refuses them like
  // any other junk, and keeps accepting every real number.
  kimia::f64 value = 0.0;
  KIMIA_REQUIRE(kimia::parseF64Token("1.5", value) && value == 1.5);
  KIMIA_REQUIRE(kimia::parseF64Token("-2e3", value) && value == -2000.0);
  KIMIA_REQUIRE(kimia::parseF64Token("0", value) && value == 0.0);
  for (const char* junk : {"inf", "-inf", "nan", "NaN", "1e999", "1.5x", "", "x"}) {
    KIMIA_REQUIRE(!kimia::parseF64Token(junk, value));
  }
}

KIMIA_TEST(text_format_string_helpers_are_the_one_copy_every_loader_uses) {
  // These used to exist as private copies in the OBJ, MTL, scene, world,
  // golf, studio and web-server code (and two of the number parsers had
  // drifted: no NaN check). One definition each, pinned here.
  KIMIA_REQUIRE(kimia::trimmed("  a b\t\r") == "a b");
  KIMIA_REQUIRE(kimia::trimmed("\t") == "");
  KIMIA_REQUIRE(kimia::trimmed("x") == "x");

  KIMIA_REQUIRE(kimia::asciiLowered("Hero.FBX") == "hero.fbx");
  KIMIA_REQUIRE(kimia::asciiLowered("کیمیا") == "کیمیا");  // non-ASCII bytes are left alone

  KIMIA_REQUIRE(kimia::trailingNumber("Wall_12", "Wall_") == 12U);
  KIMIA_REQUIRE(kimia::trailingNumber("Wall_", "Wall_") == 0U);
  KIMIA_REQUIRE(kimia::trailingNumber("Wall_1a", "Wall_") == 0U);
  KIMIA_REQUIRE(kimia::trailingNumber("Crate_7", "Wall_") == 0U);

  // JSON string bodies: quotes and backslashes escaped, the whitespace
  // escapes by name, any other control character as \u00XX, UTF-8 untouched.
  KIMIA_REQUIRE(kimia::escapeJsonString("a\"b\\c") == "a\\\"b\\\\c");
  KIMIA_REQUIRE(kimia::escapeJsonString("x\n\r\ty") == "x\\n\\r\\ty");
  KIMIA_REQUIRE(kimia::escapeJsonString(std::string("\x01")) == "\\u0001");
  KIMIA_REQUIRE(kimia::escapeJsonString("توپ") == "توپ");
}

KIMIA_TEST(fixed_step_rejects_nonfinite_and_ignores_bad_frames_regression) {
  for (double value : {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()}) {
    bool rejected = false;
    try { kimia::FixedTimeStep clock(value); } catch (const std::invalid_argument&) { rejected = true; }
    KIMIA_REQUIRE(rejected);
  }
  kimia::FixedTimeStep clock(0.1);
  for (double value : {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity(), -1.0}) {
    KIMIA_REQUIRE(clock.advance(value, [](double) {}) == 0U);
  }
  KIMIA_REQUIRE(clock.advance(0.1, [](double) {}) == 1U);
}

KIMIA_TEST(logger_sink_can_reenter_logger_regression) {
  unsigned calls = 0U;
  kimia::Logger::instance().setSink([&calls](kimia::LogLevel, const std::string&) {
    ++calls;
    if (calls == 1U) kimia::log(kimia::LogLevel::Info, "nested");
  });
  kimia::log(kimia::LogLevel::Info, "outer");
  kimia::Logger::instance().setSink({});
  KIMIA_REQUIRE(calls == 2U);
}

KIMIA_TEST(fixed_step_checked_retry_preserves_failed_time_and_caps_recovery) {
  kimia::FixedTimeStep clock(0.125, 2U);
  kimia::u32 calls = 0U;
  const auto stopAfterOne = [&calls](kimia::f64) { ++calls; return calls == 1U; };
  KIMIA_REQUIRE(clock.advanceWhile(0.25, stopAfterOne) == 1U);
  KIMIA_REQUIRE(calls == 2U && std::abs(clock.interpolation() - 1.0) < 1e-12);
  KIMIA_REQUIRE(clock.advanceWhile(0.0, [](kimia::f64) { return false; }) == 0U);
  KIMIA_REQUIRE(std::abs(clock.interpolation() - 1.0) < 1e-12);
  KIMIA_REQUIRE(clock.advanceWhile(0.0, [](kimia::f64) { return true; }) == 1U);
  KIMIA_REQUIRE(std::abs(clock.interpolation()) < 1e-12);
  KIMIA_REQUIRE(clock.advanceWhile(0.5, [](kimia::f64) { return true; }) == 2U);
  KIMIA_REQUIRE(std::abs(clock.discardedSeconds() - 0.25) < 1e-12);
  KIMIA_REQUIRE(std::abs(clock.interpolation()) < 1e-12);
  KIMIA_REQUIRE(clock.advanceWhile(std::numeric_limits<kimia::f64>::quiet_NaN(), [](kimia::f64) { return true; }) == 0U);
  KIMIA_REQUIRE(clock.advanceWhile(-1.0, [](kimia::f64) { return true; }) == 0U);
}

KIMIA_TEST(profiler_concurrent_adds_are_safe_bounded_and_chronological) {
  // Stage 56: the sample store used to be a bare vector — concurrent
  // addSample from worker threads was a data race (ThreadSanitizer caught
  // it in the audit bench) and growth was unbounded. It is now a
  // mutex-guarded bounded ring with chronological snapshots.
  auto& profiler = kimia::Profiler::instance();
  profiler.clear();
  std::vector<std::thread> workers;
  for (int t = 0; t < 4; ++t) {
    workers.emplace_back([] {
      for (int i = 0; i < 5000; ++i) kimia::Profiler::instance().addSample("worker", 0.25);
    });
  }
  for (auto& worker : workers) worker.join();
  KIMIA_REQUIRE(profiler.samples().size() == 20000U);

  // Chronology on a small known sequence.
  profiler.clear();
  profiler.addSample("first", 1.0);
  profiler.addSample("second", 2.0);
  profiler.addSample("third", 3.0);
  const auto ordered = profiler.samples();
  KIMIA_REQUIRE(ordered.size() == 3U);
  KIMIA_REQUIRE(ordered[0].name == "first" && ordered[1].name == "second" && ordered[2].name == "third");

  // The bound: oldest samples fall off, the newest survive.
  for (std::size_t i = 0; i < kimia::Profiler::kMaxSamples + 16U; ++i) profiler.addSample("cap", 0.0);
  profiler.addSample("newest", 9.0);
  const auto capped = profiler.samples();
  KIMIA_REQUIRE(capped.size() == kimia::Profiler::kMaxSamples);
  KIMIA_REQUIRE(capped.back().name == "newest");
  profiler.clear();
}

KIMIA_TEST(profiler_sanitizes_durations_and_tolerates_null_scope_names) {
  auto& profiler = kimia::Profiler::instance();
  profiler.clear();
  profiler.addSample("nan", std::numeric_limits<kimia::f64>::quiet_NaN());
  profiler.addSample("inf", std::numeric_limits<kimia::f64>::infinity());
  profiler.addSample("neg", -3.5);
  {
    kimia::ScopedProfile unnamed(nullptr);
  }
  const auto samples = profiler.samples();
  KIMIA_REQUIRE(samples.size() == 4U);
  KIMIA_REQUIRE(samples[0].milliseconds == 0.0 && samples[1].milliseconds == 0.0 &&
                samples[2].milliseconds == 0.0);
  KIMIA_REQUIRE(samples[3].name.empty());  // null name recorded as "", never dereferenced
  profiler.clear();
}

KIMIA_TEST(logger_never_propagates_a_throwing_sink) {
  kimia::Logger::instance().setMinimumLevel(kimia::LogLevel::Debug);
  kimia::Logger::instance().setSink([](kimia::LogLevel, const std::string&) {
    throw std::runtime_error("sink failure");
  });
  // Reaching the next line is the assertion: diagnostics must not break the
  // caller, even when the sink is broken.
  kimia::log(kimia::LogLevel::Error, "must not throw");
  kimia::Logger::instance().setSink({});
  KIMIA_REQUIRE(true);
}

KIMIA_TEST(logger_minimum_level_filters_before_the_sink) {
  std::atomic<int> received{0};
  kimia::Logger::instance().setSink([&received](kimia::LogLevel, const std::string&) { ++received; });
  kimia::Logger::instance().setMinimumLevel(kimia::LogLevel::Warning);
  KIMIA_REQUIRE(kimia::Logger::instance().minimumLevel() == kimia::LogLevel::Warning);
  kimia::log(kimia::LogLevel::Debug, "dropped");
  kimia::log(kimia::LogLevel::Info, "dropped");
  kimia::log(kimia::LogLevel::Warning, "kept");
  kimia::log(kimia::LogLevel::Error, "kept");
  kimia::Logger::instance().setMinimumLevel(kimia::LogLevel::Debug);
  kimia::Logger::instance().setSink({});
  KIMIA_REQUIRE(received == 2);
}

KIMIA_TEST(logger_concurrent_writes_all_arrive) {
  std::atomic<int> received{0};
  kimia::Logger::instance().setMinimumLevel(kimia::LogLevel::Debug);
  kimia::Logger::instance().setSink([&received](kimia::LogLevel, const std::string&) { ++received; });
  std::vector<std::thread> workers;
  for (int t = 0; t < 4; ++t) {
    workers.emplace_back([] {
      for (int i = 0; i < 1000; ++i) kimia::log(kimia::LogLevel::Info, "concurrent");
    });
  }
  for (auto& worker : workers) worker.join();
  kimia::Logger::instance().setSink({});
  KIMIA_REQUIRE(received == 4000);
}

KIMIA_TEST(fixed_step_huge_frames_cap_and_overflow_sums_are_ignored) {
  // A finite but absurd frame that merely exceeds the step cap still caps
  // and discards (existing behaviour, unchanged by stage 56).
  kimia::FixedTimeStep clock(0.1);
  KIMIA_REQUIRE(clock.advance(0.05, [](kimia::f64) {}) == 0U);
  KIMIA_REQUIRE(std::abs(clock.interpolation() - 0.5) < 1e-12);
  KIMIA_REQUIRE(clock.advance(1e308, [](kimia::f64) {}) == 5U);
  KIMIA_REQUIRE(clock.discardedSeconds() > 0.0);
  KIMIA_REQUIRE(clock.interpolation() == 0.0);

  // The guard stage 56 added to advance() (advanceWhile always had it): when
  // a throwing callback leaves a huge backlog pending, a second huge frame
  // would overflow accumulator+frame to infinity and is ignored whole —
  // backlog intact, nothing discarded, no inf leaks into discardedSeconds().
  bool threw = false;
  try {
    clock.advance(1e308, [](kimia::f64) { throw std::runtime_error("step failure"); });
  } catch (const std::runtime_error&) {
    threw = true;
  }
  KIMIA_REQUIRE(threw);
  KIMIA_REQUIRE(clock.advance(1e308, [](kimia::f64) {}) == 0U);
  KIMIA_REQUIRE(clock.discardedSeconds() == 0.0);
  KIMIA_REQUIRE(clock.advanceWhile(0.0, [](kimia::f64) { return false; }) == 0U);

  // Ordinary bad frames never disturb a small pending backlog.
  kimia::FixedTimeStep small(0.1);
  KIMIA_REQUIRE(small.advance(0.05, [](kimia::f64) {}) == 0U);
  KIMIA_REQUIRE(small.advance(std::numeric_limits<kimia::f64>::infinity(), [](kimia::f64) {}) == 0U);
  KIMIA_REQUIRE(small.advance(-1.0, [](kimia::f64) {}) == 0U);
  KIMIA_REQUIRE(std::abs(small.interpolation() - 0.5) < 1e-12);
  KIMIA_REQUIRE(small.advance(0.05, [](kimia::f64) {}) == 1U);
}

KIMIA_TEST(trailing_number_refuses_u32_overflow_instead_of_wrapping) {
  KIMIA_REQUIRE(kimia::trailingNumber("Wall_4294967295", "Wall_") == 4294967295U);
  KIMIA_REQUIRE(kimia::trailingNumber("Wall_4294967296", "Wall_") == 0U);
  KIMIA_REQUIRE(kimia::trailingNumber("Wall_99999999999999999999", "Wall_") == 0U);
  KIMIA_REQUIRE(kimia::trailingNumber("Wall_00000000000000000042", "Wall_") == 42U);
}
