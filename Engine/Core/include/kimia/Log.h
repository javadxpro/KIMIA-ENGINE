#pragma once

#include <kimia/Types.h>

#include <functional>
#include <mutex>
#include <string>

namespace kimia {

// Severity order matters: Debug < Info < Warning < Error, and the minimum
// level filter compares with these values.
enum class LogLevel { Debug, Info, Warning, Error };
using LogSink = std::function<void(LogLevel, const std::string&)>;

// Process-wide diagnostic logger. Thread-safe: write() and setSink() may be
// called from any thread concurrently, and the sink runs without the logger
// lock held, so a sink may itself log (reentrancy) or replace the sink.
//
// A sink exception never escapes write(): logging is best-effort diagnostics
// and must not break the code path that asked for it, even on a worker
// thread. (Allocation failure while copying the sink can still throw, as
// anywhere in the engine.)
//
// With no sink installed, Error goes to std::cerr and everything else to
// std::clog, serialized under the same mutex. Messages below the minimum
// level (setMinimumLevel, default Debug = everything passes) are dropped
// before reaching a sink or a stream; the std::string argument is still
// constructed by the caller, so guard hot-path debug calls at the call site
// (if (levelEnabled) style) rather than relying on the filter for zero cost.
//
// Known lifetime limit: instance() is a function-local static. Do not log
// from the destructor of another static object; it may already be destroyed.
class Logger final {
 public:
  static Logger& instance();
  void setSink(LogSink sink);
  void setMinimumLevel(LogLevel level);
  LogLevel minimumLevel();
  void write(LogLevel level, const std::string& message);

 private:
  Logger() = default;
  std::mutex mutex_;
  LogSink sink_;
  LogLevel minimumLevel_ = LogLevel::Debug;
};

void log(LogLevel level, const std::string& message);

}  // namespace kimia
