#pragma once

#include "core/text.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tt::lyrics {

using LyricTimeUs = std::int64_t;

inline constexpr LyricTimeUs kUsPerMs = 1000LL;
inline constexpr LyricTimeUs kUsPerSec = 1000000LL;
inline constexpr LyricTimeUs kUsPerMin = 60LL * kUsPerSec;

struct LyricLine {
  LyricTimeUs time_us = 0;
  std::optional<LyricTimeUs> end_time_us;
  std::wstring text;

  LyricTimeUs endOr(LyricTimeUs fallback_us) const noexcept;
};

struct Lyrics {
  std::wstring title;
  std::wstring artist;
  std::wstring album;
  std::wstring author;
  LyricTimeUs offset_us = 0; // LRC [offset:ms] converted to microseconds; positive = lyrics earlier
  tt::core::TextEncoding detected_encoding = tt::core::TextEncoding::Utf8;
  bool had_bom = false;
  std::vector<LyricLine> lines;

  bool empty() const noexcept { return lines.empty(); }
  void clear() noexcept;

  // Binary search active line for playback time in microseconds.
  // Applies offset_us: query_us = position_us + offset_us + user_advance_us.
  std::optional<size_t> lineAt(LyricTimeUs position_us, LyricTimeUs user_advance_us = 0) const noexcept;

  // Computes the end time of line `index`.
  LyricTimeUs lineEndUs(size_t index) const noexcept;

  // Returns linear highlight progress [0.0, 1.0] across line `index`.
  double lineProgress(size_t index, LyricTimeUs position_us, LyricTimeUs user_advance_us = 0) const noexcept;

  // Shifts every line timestamp by delta_us (leaves offset_us untouched).
  void shiftLines(LyricTimeUs delta_us) noexcept;
};

// Parses LRC content in UTF-16. Expands compressed multi-timestamp lines and
// stably sorts by timestamp. Does not parse word-level karaoke or translations.
Lyrics parseLrc(std::wstring_view content, bool trim_spaces = false);

// Decodes raw bytes using BOM / strict UTF-8 / GBK / Big5 / Shift-JIS (or hint)
// and parses as LRC.
Lyrics decodeLrcBytes(
    std::string_view bytes,
    tt::core::TextEncoding hint = tt::core::TextEncoding::Auto,
    bool trim_spaces = false);

// Reads and parses an LRC file from disk. Returns empty Lyrics on I/O failure.
Lyrics loadLrcFile(
    std::filesystem::path const& path,
    tt::core::TextEncoding hint = tt::core::TextEncoding::Auto,
    bool* out_opened = nullptr,
    bool trim_spaces = false);

// Formats a microsecond timestamp as "[mm:ss.xxx]".
std::wstring formatLrcTimestamp(LyricTimeUs time_us);

} // namespace tt::lyrics
