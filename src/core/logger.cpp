#include "core/logger.hpp"
#include "core/text.hpp"

#include <windows.h>

#include <algorithm>
#include <cstdarg>
#include <cwchar>
#include <cwctype>
#include <filesystem>

namespace tt::core {

std::wstring vformatString(wchar_t const* fmt, va_list args) {
  if (!fmt)
    return {};

  wchar_t stack_buf[1024]{};
  va_list args_copy;
  va_copy(args_copy, args);
  int const len = _vsnwprintf_s(stack_buf, _countof(stack_buf), _TRUNCATE, fmt, args_copy);
  va_end(args_copy);

  if (len >= 0)
    return std::wstring(stack_buf, static_cast<size_t>(len));

  int const exact_len = _vscwprintf(fmt, args);
  if (exact_len <= 0)
    return {};

  std::wstring out(static_cast<size_t>(exact_len) + 1, L'\0');
  _vsnwprintf_s(out.data(), out.size(), _TRUNCATE, fmt, args);
  out.resize(static_cast<size_t>(exact_len));
  return out;
}

std::wstring formatString(wchar_t const* fmt, ...) {
  if (!fmt)
    return {};
  va_list args;
  va_start(args, fmt);
  std::wstring result = vformatString(fmt, args);
  va_end(args);
  return result;
}

namespace detail {

static wchar_t const* levelTag(LogLevel level) {
  switch (level) {
    case LogLevel::Trace:
      return L"TRACE";
    case LogLevel::Debug:
      return L"DEBUG";
    case LogLevel::Info:
      return L"INFO";
    case LogLevel::Warn:
      return L"WARN";
    case LogLevel::Error:
      return L"ERROR";
    case LogLevel::Fatal:
      return L"FATAL";
    case LogLevel::Off:
      return L"OFF";
  }
  return L"INFO";
}

static std::wstring toLower(std::wstring_view str) {
  std::wstring out;
  out.reserve(str.size());
  for (wchar_t ch : str)
    out.push_back(static_cast<wchar_t>(std::towlower(ch)));
  return out;
}

static bool parseLevelToken(std::wstring_view token, LogLevel& out) {
  std::wstring const low = toLower(token);
  if (low == L"t" || low == L"trace") {
    out = LogLevel::Trace;
    return true;
  }
  if (low == L"d" || low == L"debug") {
    out = LogLevel::Debug;
    return true;
  }
  if (low == L"i" || low == L"info") {
    out = LogLevel::Info;
    return true;
  }
  if (low == L"w" || low == L"warn" || low == L"warning") {
    out = LogLevel::Warn;
    return true;
  }
  if (low == L"e" || low == L"err" || low == L"error") {
    out = LogLevel::Error;
    return true;
  }
  if (low == L"f" || low == L"fatal") {
    out = LogLevel::Fatal;
    return true;
  }
  if (low == L"off" || low == L"none" || low == L"0") {
    out = LogLevel::Off;
    return true;
  }
  return false;
}

static wchar_t const* baseFileName(wchar_t const* path) {
  if (!path)
    return L"";
  wchar_t const* last = path;
  for (wchar_t const* p = path; *p; ++p)
    if (*p == L'\\' || *p == L'/')
      last = p + 1;
  return last;
}

} // namespace detail

Logger& Logger::global() {
  static Logger instance;
  return instance;
}

Logger::Logger() {
#ifdef NDEBUG
  log_level = LogLevel::Off;
  flush_level = LogLevel::Error;
  file_enabled = false;
#else
  log_level = LogLevel::Info;
  flush_level = LogLevel::Warn;
  file_enabled = true;
#endif
  reloadEnv();
}

Logger::~Logger() {
  shutdown();
}

void Logger::reloadEnv() {
  wchar_t buf[512]{};
  DWORD const len = GetEnvironmentVariableW(L"TTPLAYER_LOG", buf, _countof(buf));
  if (len == 0 || len >= _countof(buf))
    return;

  std::lock_guard<std::mutex> lock(mutex);
  std::wstring_view view(buf, len);
  size_t pos = 0;
  while (pos < view.size()) {
    size_t const comma = view.find(L',', pos);
    std::wstring_view const part = (comma == std::wstring_view::npos)
        ? view.substr(pos)
        : view.substr(pos, comma - pos);
    pos = (comma == std::wstring_view::npos) ? view.size() : comma + 1;

    size_t const eq = part.find(L'=');
    if (eq == std::wstring_view::npos) {
      LogLevel lvl{};
      if (detail::parseLevelToken(part, lvl)) {
        log_level = lvl;
        if (lvl != LogLevel::Off)
          file_enabled = true;
      }
      continue;
    }

    std::wstring const key = detail::toLower(part.substr(0, eq));
    std::wstring_view const val = part.substr(eq + 1);
    if (key == L"level") {
      LogLevel lvl{};
      if (detail::parseLevelToken(val, lvl)) {
        log_level = lvl;
        if (lvl != LogLevel::Off && !file_enabled)
          file_enabled = true;
      }
    } else if (key == L"flush") {
      LogLevel lvl{};
      if (detail::parseLevelToken(val, lvl))
        flush_level = lvl;
    } else if (key == L"file") {
      std::wstring const vlow = detail::toLower(val);
      file_enabled = (vlow == L"1" || vlow == L"true" || vlow == L"on");
    }
  }
}

void Logger::setLevel(LogLevel level_in) {
  std::lock_guard<std::mutex> lock(mutex);
  log_level = level_in;
}

LogLevel Logger::level() const {
  std::lock_guard<std::mutex> lock(mutex);
  return log_level;
}

void Logger::setFlushLevel(LogLevel level_in) {
  std::lock_guard<std::mutex> lock(mutex);
  flush_level = level_in;
}

LogLevel Logger::flushLevel() const {
  std::lock_guard<std::mutex> lock(mutex);
  return flush_level;
}

void Logger::setFileEnabled(bool enabled_in) {
  std::lock_guard<std::mutex> lock(mutex);
  file_enabled = enabled_in;
  if (!enabled_in && outfile) {
    std::fclose(outfile);
    outfile = nullptr;
  }
}

bool Logger::fileEnabled() const {
  std::lock_guard<std::mutex> lock(mutex);
  return file_enabled;
}

void Logger::setPrefix(std::wstring_view prefix_in) {
  std::lock_guard<std::mutex> lock(mutex);
  prefix = std::wstring(prefix_in);
}

void Logger::setSink(LogSink sink_in) {
  std::lock_guard<std::mutex> lock(mutex);
  sink = sink_in;
}

bool Logger::shouldLog(LogLevel level_in) const {
  return static_cast<int>(level_in) >= static_cast<int>(log_level) &&
         log_level != LogLevel::Off;
}

void Logger::flush() {
  std::lock_guard<std::mutex> lock(mutex);
  if (outfile)
    std::fflush(outfile);
}

void Logger::shutdown() {
  std::lock_guard<std::mutex> lock(mutex);
  if (outfile) {
    std::fflush(outfile);
    std::fclose(outfile);
    outfile = nullptr;
  }
}

void Logger::ensureFileOpenLocked() {
  if (outfile || !file_enabled || file_failed)
    return;

  wchar_t exe_path[MAX_PATH]{};
  GetModuleFileNameW(nullptr, exe_path, MAX_PATH);
  std::filesystem::path const exe_fs(exe_path);
  std::filesystem::path const log_dir = exe_fs.parent_path() / L"logs";
  std::error_code ec;
  std::filesystem::create_directories(log_dir, ec);

  std::wstring const stem = prefix.empty() ? exe_fs.stem().wstring() : prefix;
  SYSTEMTIME st{};
  GetLocalTime(&st);
  std::wstring const fname = formatString(
      L"%s.%04d%02d%02d_%02d%02d%02d.log",
      stem.c_str(),
      st.wYear,
      st.wMonth,
      st.wDay,
      st.wHour,
      st.wMinute,
      st.wSecond);

  std::filesystem::path const full_path = log_dir / fname;
  _wfopen_s(&outfile, full_path.c_str(), L"ab");
  if (!outfile)
    file_failed = true;
}

void Logger::log(LogLocation const& loc, LogLevel level_in, std::wstring_view msg) {
  std::lock_guard<std::mutex> lock(mutex);
  if (static_cast<int>(level_in) < static_cast<int>(log_level) || log_level == LogLevel::Off)
    return;

  std::wstring const formatted = formatString(
      L"[%s] %s:%d (%s): %.*s\n",
      detail::levelTag(level_in),
      detail::baseFileName(loc.file),
      loc.line,
      loc.func ? loc.func : L"",
      static_cast<int>(msg.size()),
      msg.data());

  OutputDebugStringW(formatted.c_str());

  if (file_enabled) {
    ensureFileOpenLocked();
    if (outfile) {
      std::string const utf8 = wideToUtf8(formatted);
      std::fwrite(utf8.data(), 1, utf8.size(), outfile);
      if (static_cast<int>(level_in) >= static_cast<int>(flush_level))
        std::fflush(outfile);
    }
  }

  if (sink)
    sink(level_in, formatted);
}

void Logger::logFormat(LogLocation const& loc, LogLevel level_in, wchar_t const* fmt, ...) {
  if (!fmt)
    return;
  va_list args;
  va_start(args, fmt);
  std::wstring const msg = vformatString(fmt, args);
  va_end(args);
  log(loc, level_in, msg);
}

} // namespace tt::core
