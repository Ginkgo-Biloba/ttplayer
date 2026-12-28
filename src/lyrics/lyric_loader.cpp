#include "lyrics/lyric_loader.hpp"

#include "audio/tag_reader.hpp"

#include <windows.h>

#include <vector>

namespace tt::lyrics {

namespace detail {

bool isRegularFile(std::filesystem::path const& path)
{
  std::error_code ec;
  return std::filesystem::is_regular_file(path, ec);
}

bool isValidStem(std::wstring const& stem) noexcept
{
  if (stem.empty())
    return false;
  return stem.find_first_of(L"<>:\"/\\|?*") == std::wstring::npos;
}

bool tryLoadFromDir(
    std::filesystem::path const& dir,
    std::vector<std::wstring> const& candidate_stems,
    tt::core::TextEncoding hint,
    bool trim_spaces,
    LyricLoadResult& out,
    LyricSource src)
{
  for (std::wstring const& stem : candidate_stems)
  {
    if (!isValidStem(stem))
      continue;
    for (wchar_t const* ext : {L".lrc", L".txt"})
    {
      std::filesystem::path const candidate = dir / (stem + ext);
      if (!isRegularFile(candidate))
        continue;
      Lyrics parsed = loadLrcFile(candidate, hint, nullptr, trim_spaces);
      if (!parsed.empty())
      {
        out.lyrics = std::move(parsed);
        out.source = src;
        out.file_path = candidate;
        return true;
      }
    }
  }
  return false;
}

bool tryLoadRecursive(
    std::filesystem::path const& dir,
    std::vector<std::wstring> const& candidate_stems,
    tt::core::TextEncoding hint,
    bool trim_spaces,
    int depth,
    LyricLoadResult& out)
{
  if (tryLoadFromDir(dir, candidate_stems, hint, trim_spaces, out, LyricSource::SearchDirectory))
    return true;
  if (depth >= 4)
    return false;

  std::error_code ec;
  for (std::filesystem::directory_iterator it(
           dir, std::filesystem::directory_options::skip_permission_denied, ec),
       end;
       !ec && it != end;
       it.increment(ec))
  {
    DWORD const attrs = GetFileAttributesW(it->path().c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES)
      continue;
    if ((attrs & FILE_ATTRIBUTE_DIRECTORY) && !(attrs & FILE_ATTRIBUTE_REPARSE_POINT))
    {
      if (tryLoadRecursive(it->path(), candidate_stems, hint, trim_spaces, depth + 1, out))
        return true;
    }
  }
  return false;
}

void pushUniqueStem(std::vector<std::wstring>& stems, std::wstring const& stem)
{
  if (!isValidStem(stem))
    return;
  for (std::wstring const& existing : stems)
  {
    if (_wcsicmp(existing.c_str(), stem.c_str()) == 0)
      return;
  }
  stems.push_back(stem);
}

std::vector<std::wstring> splitDirs(std::wstring const& raw)
{
  std::vector<std::wstring> result;
  size_t pos = 0;
  while (pos < raw.size())
  {
    size_t const sep = raw.find(L';', pos);
    std::wstring item = (sep == std::wstring::npos) ? raw.substr(pos) : raw.substr(pos, sep - pos);
    size_t const first = item.find_first_not_of(L" \t\r\n");
    if (first != std::wstring::npos)
    {
      size_t const last = item.find_last_not_of(L" \t\r\n");
      result.push_back(item.substr(first, last - first + 1));
    }
    if (sep == std::wstring::npos)
      break;
    pos = sep + 1;
  }
  return result;
}

} // namespace detail

LyricLoadResult loadLyricsForTrack(
    std::filesystem::path const& track_path,
    std::wstring const& artist,
    std::wstring const& title,
    std::wstring const& search_dirs,
    tt::core::TextEncoding encoding_hint,
    bool load_embedded,
    bool trim_spaces)
{
  LyricLoadResult result;
  if (track_path.empty())
    return result;

  std::vector<std::wstring> stems;
  detail::pushUniqueStem(stems, track_path.stem().wstring());
  if (!artist.empty() && !title.empty())
    detail::pushUniqueStem(stems, artist + L" - " + title);
  if (!title.empty())
    detail::pushUniqueStem(stems, title);

  std::filesystem::path const parent_dir = track_path.parent_path();

  // 1. Sidecar file in the track's own directory
  if (!parent_dir.empty() &&
      detail::tryLoadFromDir(parent_dir, stems, encoding_hint, trim_spaces, result, LyricSource::SidecarFile))
    return result;

  // 2. Embedded lyrics via TagLib
  if (load_embedded)
  {
    if (auto embedded = tt::audio::readEmbeddedLyrics(track_path))
    {
      Lyrics parsed = parseLrc(*embedded, trim_spaces);
      if (!parsed.empty())
      {
        result.lyrics = std::move(parsed);
        result.source = LyricSource::EmbeddedTag;
        return result;
      }
    }
  }

  // 3. Configured search directories
  for (std::wstring dir_entry : detail::splitDirs(search_dirs))
  {
    bool recursive = false;
    if (!dir_entry.empty() && dir_entry.front() == L'*')
    {
      recursive = true;
      dir_entry.erase(dir_entry.begin());
    }
    std::filesystem::path target_dir;
    if (_wcsicmp(dir_entry.c_str(), L"<Sound Folder>") == 0)
      target_dir = parent_dir;
    else
      target_dir = dir_entry;

    if (target_dir.empty())
      continue;

    bool const found = recursive
                           ? detail::tryLoadRecursive(target_dir, stems, encoding_hint, trim_spaces, 0, result)
                           : detail::tryLoadFromDir(target_dir, stems, encoding_hint, trim_spaces, result, LyricSource::SearchDirectory);
    if (found)
      return result;
  }

  return result;
}

} // namespace tt::lyrics
