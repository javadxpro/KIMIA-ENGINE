#include <kimia/Log.h>

#include <iostream>
#include <utility>

namespace kimia {

Logger& Logger::instance() {
  static Logger logger;
  return logger;
}

void Logger::setSink(LogSink sink) {
  std::lock_guard<std::mutex> lock(mutex_);
  sink_ = std::move(sink);
}

void Logger::setMinimumLevel(LogLevel level) {
  std::lock_guard<std::mutex> lock(mutex_);
  minimumLevel_ = level;
}

LogLevel Logger::minimumLevel() {
  std::lock_guard<std::mutex> lock(mutex_);
  return minimumLevel_;
}

void Logger::write(LogLevel level, const std::string& message) {
  std::unique_lock<std::mutex> lock(mutex_);
  if (level < minimumLevel_) return;
  const LogSink sink = sink_;
  if (sink) {
    lock.unlock();
    try {
      sink(level, message);
    } catch (...) {
      // A diagnostics sink must never take down the caller (see Log.h).
    }
    return;
  }
  std::ostream& stream = level == LogLevel::Error ? std::cerr : std::clog;
  stream << message << '\n';
}

void log(LogLevel level, const std::string& message) { Logger::instance().write(level, message); }

}  // namespace kimia
