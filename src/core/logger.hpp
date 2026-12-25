#pragma once

#include "core/macros.hpp"

#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <string>
#include <string_view>

namespace tt::core {

std::wstring vformatString(wchar_t const* fmt, va_list args);
std::wstring formatString(wchar_t const* fmt, ...);

enum class LogLevel {
  Trace = 0,
  Debug = 1,
  Info = 2,
  Warn = 3,
  Error = 4,
  Fatal = 5,
  Off = 6
};

using LogSink = void (*)(LogLevel level, std::wstring_view message);

struct LogLocation {
  int line = 0;
  wchar_t const* file = L"";
  wchar_t const* func = L"";
};

class Logger {
public:
  TT_NONCOPYABLE(Logger);

  static Logger& global();

  void reloadEnv();
  void setLevel(LogLevel level_in);
  LogLevel level() const;

  void setFlushLevel(LogLevel level_in);
  LogLevel flushLevel() const;

  void setFileEnabled(bool enabled_in);
  bool fileEnabled() const;

  void setPrefix(std::wstring_view prefix_in);
  void setSink(LogSink sink_in);

  bool shouldLog(LogLevel level_in) const;
  void flush();
  void shutdown();

  void log(LogLocation const& loc, LogLevel level_in, std::wstring_view msg);
  void logFormat(LogLocation const& loc, LogLevel level_in, wchar_t const* fmt, ...);

private:
  Logger();
  ~Logger();

  void ensureFileOpenLocked();

  LogLevel log_level = LogLevel::Info;
  LogLevel flush_level = LogLevel::Warn;
  bool file_enabled = false;
  bool file_failed = false;
  std::wstring prefix;
  std::FILE* outfile = nullptr;
  LogSink sink = nullptr;
  mutable std::mutex mutex;
};

} // namespace tt::core

#define TT_WIDEN_IMPL(x) L##x
#define TT_WIDEN(x) TT_WIDEN_IMPL(x)

#define TT_LOG_LOCATION \
  ::tt::core::LogLocation{__LINE__, TT_WIDEN(__FILE__), __FUNCTIONW__}

#define TT_LOG_IMPL(lvl, fmt, ...) \
  do { \
    auto& tt_logger_ref = ::tt::core::Logger::global(); \
    if (tt_logger_ref.shouldLog(lvl)) \
      tt_logger_ref.logFormat(TT_LOG_LOCATION, lvl, fmt, ##__VA_ARGS__); \
  } while (false)

#define TT_LOG_TRACE(fmt, ...) TT_LOG_IMPL(::tt::core::LogLevel::Trace, fmt, ##__VA_ARGS__)
#define TT_LOG_DEBUG(fmt, ...) TT_LOG_IMPL(::tt::core::LogLevel::Debug, fmt, ##__VA_ARGS__)
#define TT_LOG_INFO(fmt, ...) TT_LOG_IMPL(::tt::core::LogLevel::Info, fmt, ##__VA_ARGS__)
#define TT_LOG_WARN(fmt, ...) TT_LOG_IMPL(::tt::core::LogLevel::Warn, fmt, ##__VA_ARGS__)
#define TT_LOG_ERROR(fmt, ...) TT_LOG_IMPL(::tt::core::LogLevel::Error, fmt, ##__VA_ARGS__)
#define TT_LOG_FATAL(fmt, ...) TT_LOG_IMPL(::tt::core::LogLevel::Fatal, fmt, ##__VA_ARGS__)
