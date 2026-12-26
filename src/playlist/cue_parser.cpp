#include "playlist/cue_parser.hpp"
#include "core/text.hpp"

#include <algorithm>
#include <cwchar>
#include <fstream>
#include <sstream>

namespace tt::playlist {

namespace detail {

std::wstring trimCueLine(std::wstring_view s)
{
  size_t a = 0;
  while (a < s.size() && (s[a] == L' ' || s[a] == L'\t' || s[a] == L'\r' || s[a] == L'\n'))
    ++a;
  size_t b = s.size();
  while (b > a && (s[b - 1] == L' ' || s[b - 1] == L'\t' || s[b - 1] == L'\r' || s[b - 1] == L'\n'))
    --b;
  return std::wstring(s.substr(a, b - a));
}

bool startsWithNoCase(std::wstring_view s, std::wstring_view prefix)
{
  if (s.size() < prefix.size())
    return false;
  for (size_t i = 0; i < prefix.size(); ++i)
  {
    wchar_t c1 = s[i];
    wchar_t c2 = prefix[i];
    if (c1 >= L'A' && c1 <= L'Z')
      c1 += (L'a' - L'A');
    if (c2 >= L'A' && c2 <= L'Z')
      c2 += (L'a' - L'A');
    if (c1 != c2)
      return false;
  }
  return true;
}

std::wstring extractQuotedOrRest(std::wstring_view s)
{
  std::wstring trimmed = trimCueLine(s);
  if (trimmed.size() >= 2 && trimmed.front() == L'"')
  {
    size_t const end_q = trimmed.find(L'"', 1);
    if (end_q != std::wstring::npos)
      return trimmed.substr(1, end_q - 1);
  }
  return trimmed;
}

std::filesystem::path resolveCueAudioFile(
    std::filesystem::path const& base_dir,
    std::wstring const& file_arg,
    std::wstring_view cue_stem)
{
  std::filesystem::path candidate(file_arg);
  if (candidate.is_relative())
    candidate = base_dir / candidate;

  std::error_code ec;
  if (std::filesystem::exists(candidate, ec))
    return candidate;

  // Common real-world CUE quirk: CUE references .wav, actual file is .flac/.ape/.wv/.mp3/.m4a
  static wchar_t const* const kFallbackExts[] = {
      L".flac", L".ape", L".wv", L".wav", L".mp3", L".m4a", L".aac", L".ogg", L".opus"};

  std::filesystem::path stem_path = candidate;
  for (wchar_t const* ext : kFallbackExts)
  {
    stem_path.replace_extension(ext);
    if (std::filesystem::exists(stem_path, ec))
      return stem_path;
  }

  if (!cue_stem.empty())
  {
    std::filesystem::path by_cue = base_dir / std::wstring(cue_stem);
    for (wchar_t const* ext : kFallbackExts)
    {
      by_cue.replace_extension(ext);
      if (std::filesystem::exists(by_cue, ec))
        return by_cue;
    }
  }

  return candidate;
}

} // namespace detail

tt::audio::TimeUs cueFramesToUs(std::int64_t frames)
{
  if (frames <= 0)
    return 0;
  // Ceiling rounding: ceil(frames * 1,000,000 / 75)
  return (frames * 1'000'000LL + 74) / 75;
}

std::optional<tt::audio::TimeUs> parseCueTimestamp(std::wstring_view text)
{
  std::wstring trimmed = detail::trimCueLine(text);
  int mm = 0;
  int ss = 0;
  int ff = 0;
  if (swscanf_s(trimmed.c_str(), L"%d:%d:%d", &mm, &ss, &ff) != 3)
    return std::nullopt;
  if (mm < 0 || ss < 0 || ss >= 60 || ff < 0 || ff >= 75)
    return std::nullopt;
  std::int64_t const frames = (static_cast<std::int64_t>(mm) * 60 + ss) * 75 + ff;
  return cueFramesToUs(frames);
}

bool parseCueFile(std::filesystem::path const& cue_path, CueSheet& out_sheet)
{
  std::ifstream ifs(cue_path, std::ios::binary);
  if (!ifs.is_open())
    return false;

  std::string bytes((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
  if (bytes.empty())
    return false;

  tt::core::DecodedText decoded = tt::core::decodeBytes(bytes, tt::core::TextEncoding::Auto);
  return parseCueText(
      decoded.text,
      cue_path.parent_path(),
      cue_path.stem().wstring(),
      out_sheet);
}

bool parseCueText(
    std::wstring_view content,
    std::filesystem::path const& base_dir,
    std::wstring_view cue_stem,
    CueSheet& out_sheet)
{
  out_sheet = {};

  std::filesystem::path current_file;
  int current_track_index = -1;

  std::wistringstream iss{std::wstring(content)};
  std::wstring line;
  while (std::getline(iss, line))
  {
    std::wstring t = detail::trimCueLine(line);
    if (t.empty() || detail::startsWithNoCase(t, L"REM "))
      continue;

    if (detail::startsWithNoCase(t, L"FILE "))
    {
      std::wstring arg = detail::extractQuotedOrRest(t.substr(5));
      current_file = detail::resolveCueAudioFile(base_dir, arg, cue_stem);
    }
    else if (detail::startsWithNoCase(t, L"TITLE "))
    {
      std::wstring val = detail::extractQuotedOrRest(t.substr(6));
      if (current_track_index < 0)
        out_sheet.album_title = std::move(val);
      else
        out_sheet.tracks[static_cast<size_t>(current_track_index)].title = std::move(val);
    }
    else if (detail::startsWithNoCase(t, L"PERFORMER "))
    {
      std::wstring val = detail::extractQuotedOrRest(t.substr(10));
      if (current_track_index < 0)
        out_sheet.album_performer = std::move(val);
      else
        out_sheet.tracks[static_cast<size_t>(current_track_index)].performer = std::move(val);
    }
    else if (detail::startsWithNoCase(t, L"TRACK "))
    {
      int num = 0;
      swscanf_s(t.c_str() + 6, L"%d", &num);
      CueTrack tr;
      tr.track_number = num;
      tr.album = out_sheet.album_title;
      tr.performer = out_sheet.album_performer;
      tr.audio_file = current_file;
      out_sheet.tracks.push_back(std::move(tr));
      current_track_index = static_cast<int>(out_sheet.tracks.size()) - 1;
    }
    else if (detail::startsWithNoCase(t, L"INDEX "))
    {
      if (current_track_index < 0)
        continue;
      int idx_num = -1;
      wchar_t ts_buf[32]{};
      if (swscanf_s(t.c_str() + 6, L"%d %31ls", &idx_num, ts_buf, static_cast<unsigned>(_countof(ts_buf))) == 2 && idx_num == 1)
      {
        if (auto us = parseCueTimestamp(ts_buf))
          out_sheet.tracks[static_cast<size_t>(current_track_index)].begin_us = *us;
      }
    }
  }

  // Share boundary endpoints between consecutive tracks referencing the same audio file
  for (size_t i = 0; i + 1 < out_sheet.tracks.size(); ++i)
  {
    auto& cur = out_sheet.tracks[i];
    auto const& nxt = out_sheet.tracks[i + 1];
    if (cur.audio_file == nxt.audio_file && nxt.begin_us > cur.begin_us)
      cur.end_us = nxt.begin_us;
  }

  return !out_sheet.tracks.empty();
}

} // namespace tt::playlist
