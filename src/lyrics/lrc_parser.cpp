#include "lyrics/lrc_parser.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <limits>

namespace tt::lyrics {

namespace detail {

bool parseUnsignedInt(std::wstring_view text, std::int64_t& out) noexcept
{
  if (text.empty())
    return false;
  std::int64_t value = 0;
  for (wchar_t ch : text)
  {
    if (ch < L'0' || ch > L'9')
      return false;
    std::int64_t const digit = static_cast<std::int64_t>(ch - L'0');
    if (value > (std::numeric_limits<std::int64_t>::max() - digit) / 10)
      return false;
    value = value * 10 + digit;
  }
  out = value;
  return true;
}

bool parseSignedInt(std::wstring_view text, std::int64_t& out) noexcept
{
  if (text.empty())
    return false;
  bool neg = false;
  if (text.front() == L'-')
  {
    neg = true;
    text.remove_prefix(1);
  }
  else if (text.front() == L'+')
  {
    text.remove_prefix(1);
  }
  std::int64_t mag = 0;
  if (!parseUnsignedInt(text, mag))
    return false;
  out = neg ? -mag : mag;
  return true;
}

bool parseTimestampTag(std::wstring_view tag, LyricTimeUs& out_us) noexcept
{
  size_t const colon = tag.find(L':');
  if (colon == std::wstring_view::npos)
    return false;

  std::int64_t minutes = 0;
  if (!parseUnsignedInt(tag.substr(0, colon), minutes))
    return false;

  size_t const dot = tag.find(L'.', colon + 1);
  size_t const sec_end = (dot == std::wstring_view::npos) ? tag.size() : dot;

  std::int64_t seconds = 0;
  if (!parseUnsignedInt(tag.substr(colon + 1, sec_end - colon - 1), seconds) || seconds >= 60)
    return false;

  std::int64_t ms = 0;
  if (dot != std::wstring_view::npos)
  {
    std::wstring_view const frac = tag.substr(dot + 1);
    if (frac.empty() || frac.size() > 3 || !parseUnsignedInt(frac, ms))
      return false;
    if (frac.size() == 1)
      ms *= 100;
    else if (frac.size() == 2)
      ms *= 10;
  }

  out_us = minutes * kUsPerMin + seconds * kUsPerSec + ms * kUsPerMs;
  return true;
}

bool parseRangeEndpoint(std::wstring_view tag, LyricTimeUs& out_us) noexcept
{
  size_t const colon = tag.find(L':');
  if (colon == std::wstring_view::npos)
    return false;
  size_t const frac = tag.find_first_of(L":.", colon + 1);
  if (frac == std::wstring_view::npos || frac != colon + 3)
    return false;
  if (tag[frac] == L'.')
    return parseTimestampTag(tag, out_us);

  // mm:ss:xxx form
  std::int64_t minutes = 0;
  std::int64_t seconds = 0;
  std::int64_t ms = 0;
  std::wstring_view const ms_part = tag.substr(frac + 1);
  if (ms_part.size() != 3)
    return false;
  if (!parseUnsignedInt(tag.substr(0, colon), minutes) ||
      !parseUnsignedInt(tag.substr(colon + 1, 2), seconds) || seconds >= 60 ||
      !parseUnsignedInt(ms_part, ms))
    return false;
  out_us = minutes * kUsPerMin + seconds * kUsPerSec + ms * kUsPerMs;
  return true;
}

bool parseTimeRangeTag(std::wstring_view tag, LyricTimeUs& out_start, LyricTimeUs& out_end) noexcept
{
  size_t const comma = tag.find(L',');
  if (comma == std::wstring_view::npos || tag.find(L',', comma + 1) != std::wstring_view::npos)
    return false;
  LyricTimeUs start = 0;
  LyricTimeUs end = 0;
  if (!parseRangeEndpoint(tag.substr(0, comma), start) ||
      !parseRangeEndpoint(tag.substr(comma + 1), end) ||
      end < start)
    return false;
  out_start = start;
  out_end = end;
  return true;
}

bool startsWithAsciiNoCase(std::wstring_view text, std::wstring_view prefix) noexcept
{
  if (text.size() < prefix.size())
    return false;
  for (size_t i = 0; i < prefix.size(); ++i)
  {
    wchar_t a = text[i];
    wchar_t b = prefix[i];
    if (a >= L'A' && a <= L'Z')
      a = static_cast<wchar_t>(a - L'A' + L'a');
    if (b >= L'A' && b <= L'Z')
      b = static_cast<wchar_t>(b - L'A' + L'a');
    if (a != b)
      return false;
  }
  return true;
}

std::wstring_view trimWhitespace(std::wstring_view text) noexcept
{
  size_t first = 0;
  while (first < text.size() && (text[first] == L' ' || text[first] == L'\t'))
    ++first;
  size_t last = text.size();
  while (last > first && (text[last - 1] == L' ' || text[last - 1] == L'\t'))
    --last;
  return text.substr(first, last - first);
}

struct Stamp {
  LyricTimeUs start_us = 0;
  std::optional<LyricTimeUs> end_us;
};

} // namespace detail

LyricTimeUs LyricLine::endOr(LyricTimeUs fallback_us) const noexcept
{
  if (!end_time_us.has_value())
    return fallback_us;
  return std::max(time_us, std::min(*end_time_us, fallback_us));
}

void Lyrics::clear() noexcept
{
  title.clear();
  artist.clear();
  album.clear();
  author.clear();
  offset_us = 0;
  detected_encoding = tt::core::TextEncoding::Utf8;
  had_bom = false;
  lines.clear();
}

std::optional<size_t> Lyrics::lineAt(LyricTimeUs position_us, LyricTimeUs user_advance_us) const noexcept
{
  if (lines.empty())
    return std::nullopt;
  LyricTimeUs const query_us = position_us + offset_us + user_advance_us;
  auto const it = std::upper_bound(
      lines.begin(),
      lines.end(),
      query_us,
      [](LyricTimeUs val, LyricLine const& line) { return val < line.time_us; });
  if (it == lines.begin())
    return std::nullopt;
  return static_cast<size_t>(it - lines.begin() - 1);
}

LyricTimeUs Lyrics::lineEndUs(size_t index) const noexcept
{
  if (index >= lines.size())
    return 0;
  LyricLine const& line = lines[index];
  LyricTimeUs const fallback = (index + 1 < lines.size())
                                   ? lines[index + 1].time_us
                                   : line.end_time_us.value_or(line.time_us + kUsPerMin);
  return line.endOr(fallback);
}

double Lyrics::lineProgress(size_t index, LyricTimeUs position_us, LyricTimeUs user_advance_us) const noexcept
{
  if (index >= lines.size())
    return 0.0;
  LyricLine const& line = lines[index];
  LyricTimeUs const query_us = position_us + offset_us + user_advance_us;
  if (query_us <= line.time_us)
    return 0.0;
  LyricTimeUs const end_us = lineEndUs(index);
  LyricTimeUs const dur_us = end_us - line.time_us;
  if (dur_us <= 0)
    return 1.0;
  return std::clamp(static_cast<double>(query_us - line.time_us) / static_cast<double>(dur_us), 0.0, 1.0);
}

void Lyrics::shiftLines(LyricTimeUs delta_us) noexcept
{
  for (LyricLine& line : lines)
  {
    line.time_us += delta_us;
    if (line.end_time_us.has_value())
      *line.end_time_us += delta_us;
  }
}

Lyrics parseLrc(std::wstring_view content, bool trim_spaces)
{
  Lyrics result;
  if (!content.empty() && content.front() == L'\uFEFF')
    content.remove_prefix(1);

  std::vector<detail::Stamp> stamps;
  stamps.reserve(8);
  // Rough reserve to cut reallocations on long files
  result.lines.reserve(content.size() / 24 + 16);

  size_t pos = 0;
  while (pos < content.size())
  {
    size_t const nl = content.find_first_of(L"\r\n", pos);
    std::wstring_view const line = (nl == std::wstring_view::npos)
                                       ? content.substr(pos)
                                       : content.substr(pos, nl - pos);
    if (nl == std::wstring_view::npos)
      pos = content.size();
    else if (content[nl] == L'\r' && nl + 1 < content.size() && content[nl + 1] == L'\n')
      pos = nl + 2;
    else
      pos = nl + 1;

    if (line.empty())
      continue;

    stamps.clear();
    size_t cursor = 0;
    while (cursor < line.size() && line[cursor] == L'[')
    {
      size_t const close = line.find(L']', cursor + 1);
      if (close == std::wstring_view::npos)
        break;
      std::wstring_view const tag = line.substr(cursor + 1, close - cursor - 1);

      LyricTimeUs range_start = 0;
      LyricTimeUs range_end = 0;
      LyricTimeUs stamp_us = 0;
      if (detail::parseTimeRangeTag(tag, range_start, range_end))
      {
        stamps.push_back({range_start, range_end});
      }
      else if (detail::parseTimestampTag(tag, stamp_us))
      {
        stamps.push_back({stamp_us, std::nullopt});
      }
      else if (detail::startsWithAsciiNoCase(tag, L"ti:"))
      {
        result.title.assign(detail::trimWhitespace(tag.substr(3)));
      }
      else if (detail::startsWithAsciiNoCase(tag, L"ar:"))
      {
        result.artist.assign(detail::trimWhitespace(tag.substr(3)));
      }
      else if (detail::startsWithAsciiNoCase(tag, L"al:"))
      {
        result.album.assign(detail::trimWhitespace(tag.substr(3)));
      }
      else if (detail::startsWithAsciiNoCase(tag, L"by:"))
      {
        result.author.assign(detail::trimWhitespace(tag.substr(3)));
      }
      else if (detail::startsWithAsciiNoCase(tag, L"offset:"))
      {
        std::int64_t offset_ms = 0;
        if (detail::parseSignedInt(detail::trimWhitespace(tag.substr(7)), offset_ms))
          result.offset_us = offset_ms * kUsPerMs;
      }

      cursor = close + 1;
    }

    if (stamps.empty())
      continue;

    std::wstring_view const text_view = trim_spaces
                                          ? detail::trimWhitespace(line.substr(cursor))
                                          : line.substr(cursor);
    for (size_t i = 0; i < stamps.size(); ++i)
    {
      LyricLine entry;
      entry.time_us = stamps[i].start_us;
      entry.end_time_us = stamps[i].end_us;
      entry.text.assign(text_view);
      result.lines.push_back(std::move(entry));
    }
  }

  std::stable_sort(
      result.lines.begin(),
      result.lines.end(),
      [](LyricLine const& a, LyricLine const& b) { return a.time_us < b.time_us; });

  return result;
}

Lyrics decodeLrcBytes(std::string_view bytes, tt::core::TextEncoding hint, bool trim_spaces)
{
  tt::core::DecodedText const decoded = tt::core::decodeBytes(bytes, hint);
  Lyrics result = parseLrc(decoded.text, trim_spaces);
  result.detected_encoding = decoded.detected;
  result.had_bom = decoded.had_bom;
  return result;
}

Lyrics loadLrcFile(
    std::filesystem::path const& path,
    tt::core::TextEncoding hint,
    bool* out_opened,
    bool trim_spaces)
{
  if (out_opened)
    *out_opened = false;

  std::ifstream ifs(path, std::ios::binary | std::ios::ate);
  if (!ifs.is_open())
    return {};

  std::streamoff const sz = ifs.tellg();
  if (sz < 0 || sz > 64 * 1024 * 1024)
    return {};

  if (out_opened)
    *out_opened = true;

  std::string bytes;
  bytes.resize(static_cast<size_t>(sz));
  ifs.seekg(0, std::ios::beg);
  if (sz > 0 && !ifs.read(bytes.data(), sz))
    return {};

  return decodeLrcBytes(bytes, hint, trim_spaces);
}

std::wstring formatLrcTimestamp(LyricTimeUs time_us)
{
  LyricTimeUs const ms = std::max<LyricTimeUs>(0, time_us / kUsPerMs);
  wchar_t buf[64]{};
  std::swprintf(
      buf,
      sizeof(buf) / sizeof(buf[0]),
      L"[%02lld:%02lld.%03lld]",
      ms / 60000LL,
      (ms % 60000LL) / 1000LL,
      ms % 1000LL);
  return buf;
}

} // namespace tt::lyrics
