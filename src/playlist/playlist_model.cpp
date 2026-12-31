#include "playlist/playlist_model.hpp"

#include <windows.h>
#include "audio/tag_reader.hpp"
#include "core/logger.hpp"
#include "core/text.hpp"
#include "playlist/cue_parser.hpp"

#include <pugixml.hpp>
#include <windows.h>

#include <algorithm>
#include <cwctype>
#include <fstream>
#include <sstream>

namespace tt::playlist {

namespace detail {

std::wstring toLowerWide(std::wstring_view s)
{
  std::wstring out(s);
  for (wchar_t& ch : out)
    ch = static_cast<wchar_t>(std::towlower(ch));
  return out;
}

bool isUrlLike(std::wstring_view line)
{
  std::wstring lower = toLowerWide(line.substr(0, std::min<size_t>(line.size(), 16)));
  return lower.rfind(L"http://", 0) == 0 ||
         lower.rfind(L"https://", 0) == 0 ||
         lower.rfind(L"mms://", 0) == 0 ||
         lower.rfind(L"rtsp://", 0) == 0;
}

std::wstring trimLine(std::wstring_view s)
{
  size_t a = 0;
  while (a < s.size() && (s[a] == L' ' || s[a] == L'\t' || s[a] == L'\r' || s[a] == L'\n'))
    ++a;
  size_t b = s.size();
  while (b > a && (s[b - 1] == L' ' || s[b - 1] == L'\t' || s[b - 1] == L'\r' || s[b - 1] == L'\n'))
    --b;
  return std::wstring(s.substr(a, b - a));
}

bool atomicReplaceFile(std::filesystem::path const& tmp_path, std::filesystem::path const& dst_path)
{
  if (MoveFileExW(
          tmp_path.c_str(),
          dst_path.c_str(),
          MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
  {
    return true;
  }
  return false;
}

bool equalsIgnoreCase(std::wstring_view a, std::wstring_view b)
{
  if (a.size() != b.size())
    return false;
  for (size_t i = 0; i < a.size(); ++i)
  {
    if (std::towlower(a[i]) != std::towlower(b[i]))
      return false;
  }
  return true;
}

std::wstring lookupTrackField(TrackItem const& item, std::wstring_view name)
{
  if (equalsIgnoreCase(name, L"Title"))
    return item.title;
  if (equalsIgnoreCase(name, L"Artist"))
    return item.artist;
  if (equalsIgnoreCase(name, L"Album"))
    return item.album;
  if (equalsIgnoreCase(name, L"Genre"))
    return item.genre;
  if (equalsIgnoreCase(name, L"Comment"))
    return item.comment;
  if (equalsIgnoreCase(name, L"Date") || equalsIgnoreCase(name, L"Year"))
    return item.year > 0 ? std::to_wstring(item.year) : L"";
  if (equalsIgnoreCase(name, L"Tracknumber") || equalsIgnoreCase(name, L"Track"))
    return item.track_number > 0 ? std::to_wstring(item.track_number) : L"";
  for (auto const& kv : item.extra_tags)
  {
    if (equalsIgnoreCase(kv.first, name))
      return kv.second;
  }
  return {};
}

std::wstring formatCodecName(std::filesystem::path const& path)
{
  std::wstring ext = toLowerWide(path.extension().wstring());
  if (!ext.empty() && ext.front() == L'.')
    ext.erase(ext.begin());
  if (ext == L"mp3" || ext == L"mp2" || ext == L"mp1")
    return L"MPEG";
  for (wchar_t& ch : ext)
    ch = static_cast<wchar_t>(std::towupper(ch));
  return ext.empty() ? L"N/A" : ext;
}

bool tryFormatPattern(
    TrackItem const& item,
    std::wstring_view pattern,
    std::wstring& out_text)
{
  out_text.clear();
  if (pattern.empty())
    return false;

  size_t actual_length = 0;
  size_t last_rating_length = 0;

  for (size_t offset = 0; offset < pattern.size();)
  {
    size_t const marker = pattern.find(L'%', offset);
    if (marker == std::wstring_view::npos)
    {
      out_text.append(pattern.substr(offset));
      break;
    }
    out_text.append(pattern.substr(offset, marker - offset));
    if (marker + 1 >= pattern.size())
      return false;

    wchar_t const token = pattern[marker + 1];
    std::wstring_view long_name;
    size_t next = marker + 2;
    if (token == L'(')
    {
      size_t const close = pattern.find(L')', next);
      if (close == std::wstring_view::npos || close == next)
        return false;
      long_name = pattern.substr(next, close - next);
      next = close + 1;
    }

    if (!long_name.empty())
    {
      std::wstring val = lookupTrackField(item, long_name);
      if (!val.empty())
      {
        actual_length += val.size();
        out_text += val;
      }
      else
      {
        out_text += L"<未知 ";
        out_text += long_name;
        out_text += L">";
      }
    }
    else if (token == L'F')
    {
      std::wstring const val = item.file.stem().wstring();
      actual_length += val.size();
      out_text += val;
    }
    else if (token == L'E')
    {
      std::wstring ext = item.file.extension().wstring();
      if (!ext.empty() && ext.front() == L'.')
        ext.erase(ext.begin());
      actual_length += ext.size();
      out_text += ext;
    }
    else if (token == L'P')
    {
      std::wstring const parent = item.file.parent_path().filename().wstring();
      actual_length += parent.size();
      out_text += parent;
    }
    else if (token == L'C')
    {
      std::wstring const codec = formatCodecName(item.file);
      if (codec != L"N/A")
        actual_length += codec.size();
      out_text += codec;
    }
    else if (token == L'B')
    {
      if (item.bitrate_kbps <= 0)
      {
        out_text += L"N/A";
      }
      else if (item.bitrate_kbps <= 1000)
      {
        std::wstring const br = std::to_wstring(item.bitrate_kbps) + L"K";
        actual_length += br.size();
        out_text += br;
      }
      else
      {
        wchar_t buf[32]{};
        swprintf_s(buf, L"%.2fM", static_cast<double>(item.bitrate_kbps) / 1000.0);
        std::wstring const br(buf);
        actual_length += br.size();
        out_text += br;
      }
    }
    else if (token == L'R')
    {
      int const stars = std::clamp(item.rating, 0, 5);
      std::wstring r;
      for (int s = 0; s < 5; ++s)
        r.push_back(s < stars ? L'★' : L'☆');
      actual_length += r.size();
      last_rating_length = r.size();
      out_text += r;
    }
    else if (token == L'A')
    {
      if (!item.artist.empty())
      {
        actual_length += item.artist.size();
        out_text += item.artist;
      }
      else
      {
        out_text += L"<未知艺术家>";
      }
    }
    else if (token == L'T')
    {
      if (!item.title.empty())
      {
        actual_length += item.title.size();
        out_text += item.title;
      }
      else
      {
        out_text += L"<未知标题>";
      }
    }
    else if (token == L'L')
    {
      if (!item.album.empty())
      {
        actual_length += item.album.size();
        out_text += item.album;
      }
      else
      {
        out_text += L"<未知专辑>";
      }
    }
    else if (token == L'I')
    {
      if (item.track_number > 0)
      {
        std::wstring const s = std::to_wstring(item.track_number);
        actual_length += s.size();
        out_text += s;
      }
      else
      {
        out_text += L"0";
      }
    }
    else if (token == L'G')
    {
      if (!item.genre.empty())
      {
        actual_length += item.genre.size();
        out_text += item.genre;
      }
      else
      {
        out_text += L"<未知流派>";
      }
    }
    else if (token == L'Y')
    {
      if (item.year > 0)
      {
        std::wstring const s = std::to_wstring(item.year);
        actual_length += s.size();
        out_text += s;
      }
      else
      {
        out_text += L"<未知年代>";
      }
    }
    else if (token == L'D')
    {
      if (!item.comment.empty())
      {
        actual_length += item.comment.size();
        out_text += item.comment;
      }
      else
      {
        out_text += L"<未知备注>";
      }
    }
    else
    {
      out_text.push_back(token);
    }

    offset = next;
  }

  return actual_length != last_rating_length;
}

} // namespace detail

std::wstring formatPlaylistTitle(
    TrackItem const& item,
    TitleFormatOptions const& opts,
    int row_index)
{
  std::wstring body;
  bool ok = false;
  if (opts.use_tag_format && !opts.tag_format.empty())
    ok = detail::tryFormatPattern(item, opts.tag_format, body);
  if (!ok && !opts.default_format.empty())
    ok = detail::tryFormatPattern(item, opts.default_format, body);
  if (!ok || body.empty())
    body = item.file.stem().wstring();

  if (opts.show_number && row_index >= 0)
    return std::to_wstring(row_index + 1) + L". " + body;
  return body;
}

std::uint64_t queryFileMtime(std::filesystem::path const& path)
{
  if (path.empty())
    return 0;
  WIN32_FILE_ATTRIBUTE_DATA fad{};
  if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad))
    return 0;
  return (static_cast<std::uint64_t>(fad.ftLastWriteTime.dwHighDateTime) << 32) |
         static_cast<std::uint64_t>(fad.ftLastWriteTime.dwLowDateTime);
}

std::wstring TrackItem::displayTitle() const
{
  if (!artist.empty() && !title.empty())
    return artist + L" - " + title;
  if (!title.empty())
    return title;
  return file.stem().wstring();
}

PlaylistManager::PlaylistManager()
    : rng(std::random_device{}())
{
  createPlaylist(L"默认");
}

std::uint64_t PlaylistManager::createPlaylist(std::wstring name)
{
  Playlist pl;
  pl.id = next_list_id++;
  pl.name = name.empty() ? L"新建列表" : std::move(name);
  lists.push_back(std::move(pl));
  if (active_list_id == 0)
    active_list_id = lists.back().id;
  if (playing_list_id == 0)
    playing_list_id = lists.back().id;
  return lists.back().id;
}

bool PlaylistManager::removePlaylist(std::uint64_t playlist_id)
{
  if (lists.size() <= 1)
    return false;
  auto it = std::find_if(lists.begin(), lists.end(), [playlist_id](Playlist const& p) {
    return p.id == playlist_id;
  });
  if (it == lists.end())
    return false;
  lists.erase(it);
  if (active_list_id == playlist_id)
    active_list_id = lists.front().id;
  if (playing_list_id == playlist_id)
    playing_list_id = lists.front().id;
  return true;
}

bool PlaylistManager::renamePlaylist(std::uint64_t playlist_id, std::wstring new_name)
{
  if (new_name.empty())
    return false;
  if (auto* pl = findPlaylist(playlist_id))
  {
    pl->name = std::move(new_name);
    return true;
  }
  return false;
}

void PlaylistManager::sortPlaylistsByName(bool ascending)
{
  if (lists.size() <= 2)
    return;
  // Keep index 0 (default playlist) pinned at top, sort the rest by name
  std::sort(lists.begin() + 1, lists.end(), [ascending](Playlist const& a, Playlist const& b) {
    return ascending ? (a.name < b.name) : (b.name < a.name);
  });
}

Playlist* PlaylistManager::findPlaylist(std::uint64_t playlist_id)
{
  for (auto& p : lists)
  {
    if (p.id == playlist_id)
      return &p;
  }
  return nullptr;
}

Playlist const* PlaylistManager::findPlaylist(std::uint64_t playlist_id) const
{
  for (auto const& p : lists)
  {
    if (p.id == playlist_id)
      return &p;
  }
  return nullptr;
}

Playlist* PlaylistManager::activePlaylist()
{
  return findPlaylist(active_list_id);
}

Playlist const* PlaylistManager::activePlaylist() const
{
  return findPlaylist(active_list_id);
}

Playlist* PlaylistManager::playingPlaylist()
{
  return findPlaylist(playing_list_id);
}

Playlist const* PlaylistManager::playingPlaylist() const
{
  return findPlaylist(playing_list_id);
}

void PlaylistManager::setActivePlaylistId(std::uint64_t id)
{
  if (findPlaylist(id))
    active_list_id = id;
}

void PlaylistManager::setPlayingPlaylistId(std::uint64_t id)
{
  if (findPlaylist(id))
    playing_list_id = id;
}

std::uint64_t PlaylistManager::allocateTrackId()
{
  return next_track_id++;
}

int PlaylistManager::addTrack(std::uint64_t playlist_id, TrackItem item)
{
  auto* pl = findPlaylist(playlist_id);
  if (!pl)
    return -1;
  if (item.id == 0)
    item.id = allocateTrackId();
  pl->tracks.push_back(std::move(item));
  int const idx = static_cast<int>(pl->tracks.size()) - 1;
  pl->shuffle_bag.clear();
  return idx;
}

TrackItem PlaylistManager::buildTrackItemFromPath(std::filesystem::path const& path, bool probe_metadata)
{
  TrackItem item;
  item.id = allocateTrackId();
  item.file = path;
  std::error_code ec;
  item.available = std::filesystem::exists(path, ec);
  if (item.available)
    item.file_mtime = queryFileMtime(path);

  if (probe_metadata && item.available)
  {
    tt::audio::TrackMetadata meta;
    if (tt::audio::readTrackMetadata(path, meta, false))
    {
      item.title = std::move(meta.title);
      item.artist = std::move(meta.artist);
      item.album = std::move(meta.album);
      item.genre = std::move(meta.genre);
      item.comment = std::move(meta.comment);
      item.year = static_cast<int>(meta.year);
      item.track_number = static_cast<int>(meta.track_number);
      item.duration_us = meta.duration_us;
      item.sample_rate = meta.sample_rate;
      item.channels = meta.channels;
      item.bitrate_kbps = meta.bitrate_kbps;
      item.extra_tags = std::move(meta.extra_tags);
    }
    item.info_loaded = true;
  }
  return item;
}

std::vector<std::filesystem::path> PlaylistManager::collectAudioFilesInDirectory(
    std::filesystem::path const& dir,
    bool recursive)
{
  std::vector<std::filesystem::path> files;
  std::error_code ec;
  if (!std::filesystem::exists(dir, ec) || !std::filesystem::is_directory(dir, ec))
    return files;

  if (recursive)
  {
    for (auto it = std::filesystem::recursive_directory_iterator(
             dir, std::filesystem::directory_options::skip_permission_denied, ec);
         it != std::filesystem::recursive_directory_iterator(); ++it)
    {
      if (it->is_regular_file(ec) && isSupportedAudioExtension(it->path()))
        files.push_back(it->path());
    }
  }
  else
  {
    for (auto it = std::filesystem::directory_iterator(
             dir, std::filesystem::directory_options::skip_permission_denied, ec);
         it != std::filesystem::directory_iterator(); ++it)
    {
      if (it->is_regular_file(ec) && isSupportedAudioExtension(it->path()))
        files.push_back(it->path());
    }
  }
  std::sort(files.begin(), files.end());
  return files;
}

int PlaylistManager::addFileWithProbe(std::uint64_t playlist_id, std::filesystem::path const& path, bool probe_metadata)
{
  auto* pl = findPlaylist(playlist_id);
  if (!pl)
    return -1;

  std::wstring const ext = detail::toLowerWide(path.extension().wstring());
  if (ext == L".cue")
  {
    CueSheet sheet;
    if (!parseCueFile(path, sheet))
      return 0;
    int added = 0;
    for (auto const& ct : sheet.tracks)
    {
      TrackItem item;
      item.id = allocateTrackId();
      item.file = ct.audio_file;
      item.begin_us = ct.begin_us;
      item.end_us = ct.end_us;
      item.title = ct.title.empty() ? tt::core::formatString(L"Track %02d", ct.track_number) : ct.title;
      item.artist = ct.performer;
      item.album = ct.album;
      item.track_number = ct.track_number;
      if (ct.end_us && *ct.end_us > ct.begin_us)
        item.duration_us = *ct.end_us - ct.begin_us;
      std::error_code ec;
      item.available = std::filesystem::exists(ct.audio_file, ec);
      item.info_loaded = true;
      pl->tracks.push_back(std::move(item));
      ++added;
    }
    pl->shuffle_bag.clear();
    return added;
  }

  if (ext == L".m3u" || ext == L".m3u8")
    return importM3u8(playlist_id, path);

  if (!isSupportedAudioExtension(path))
    return 0;

  TrackItem item;
  item.id = allocateTrackId();
  item.file = path;
  std::error_code ec;
  item.available = std::filesystem::exists(path, ec);
  if (item.available)
    item.file_mtime = queryFileMtime(path);

  if (probe_metadata)
  {
    tt::audio::TrackMetadata meta;
    if (tt::audio::readTrackMetadata(path, meta, false))
    {
      item.title = std::move(meta.title);
      item.artist = std::move(meta.artist);
      item.album = std::move(meta.album);
      item.genre = std::move(meta.genre);
      item.comment = std::move(meta.comment);
      item.year = static_cast<int>(meta.year);
      item.track_number = static_cast<int>(meta.track_number);
      item.duration_us = meta.duration_us;
      item.sample_rate = meta.sample_rate;
      item.channels = meta.channels;
      item.bitrate_kbps = meta.bitrate_kbps;
      item.extra_tags = std::move(meta.extra_tags);
    }
    item.info_loaded = true;
  }

  pl->tracks.push_back(std::move(item));
  pl->shuffle_bag.clear();
  return 1;
}

int PlaylistManager::addDirectoryRecursive(std::uint64_t playlist_id, std::filesystem::path const& dir, bool probe_metadata)
{
  std::error_code ec;
  if (!std::filesystem::exists(dir, ec) || !std::filesystem::is_directory(dir, ec))
    return 0;

  std::vector<std::filesystem::path> files;
  for (auto it = std::filesystem::recursive_directory_iterator(
           dir, std::filesystem::directory_options::skip_permission_denied, ec);
       it != std::filesystem::recursive_directory_iterator(); ++it)
  {
    if (it->is_regular_file(ec) && isSupportedAudioExtension(it->path()))
      files.push_back(it->path());
  }

  std::sort(files.begin(), files.end());
  int total = 0;
  for (auto const& f : files)
    total += addFileWithProbe(playlist_id, f, probe_metadata);
  return total;
}

bool PlaylistManager::probeTrackMetadata(std::uint64_t playlist_id, int index, bool force)
{
  auto* pl = findPlaylist(playlist_id);
  if (!pl || index < 0 || static_cast<size_t>(index) >= pl->tracks.size())
    return false;
  auto& item = pl->tracks[static_cast<size_t>(index)];
  if (item.info_loaded && !force)
    return false;
  item.info_loaded = true;
  if (detail::isUrlLike(item.file.wstring()))
    return false;
  std::error_code ec;
  item.available = std::filesystem::exists(item.file, ec);
  if (!item.available)
    return false;

  tt::audio::TrackMetadata meta;
  if (!tt::audio::readTrackMetadata(item.file, meta, false))
    return false;

  item.title = std::move(meta.title);
  item.artist = std::move(meta.artist);
  item.album = std::move(meta.album);
  item.genre = std::move(meta.genre);
  item.comment = std::move(meta.comment);
  item.year = static_cast<int>(meta.year);
  item.track_number = static_cast<int>(meta.track_number);
  if (meta.duration_us > 0)
    item.duration_us = meta.duration_us;
  if (meta.sample_rate > 0)
    item.sample_rate = meta.sample_rate;
  if (meta.channels > 0)
    item.channels = meta.channels;
  if (meta.bitrate_kbps > 0)
    item.bitrate_kbps = meta.bitrate_kbps;
  item.extra_tags = std::move(meta.extra_tags);
  return true;
}

bool PlaylistManager::removeTracks(std::uint64_t playlist_id, std::vector<int> indices)
{
  auto* pl = findPlaylist(playlist_id);
  if (!pl || indices.empty())
    return false;

  std::sort(indices.begin(), indices.end(), std::greater<int>());
  indices.erase(std::unique(indices.begin(), indices.end()), indices.end());

  bool removed_any = false;
  for (int idx : indices)
  {
    if (idx < 0 || idx >= static_cast<int>(pl->tracks.size()))
      continue;
    pl->tracks.erase(pl->tracks.begin() + idx);
    if (pl->playing_index == idx)
      pl->playing_index = -1;
    else if (pl->playing_index > idx)
      --pl->playing_index;
    if (pl->focused_index == idx)
      pl->focused_index = -1;
    else if (pl->focused_index > idx)
      --pl->focused_index;
    removed_any = true;
  }

  if (removed_any)
    invalidateIndices(*pl);
  return removed_any;
}

bool PlaylistManager::moveTracksTo(std::uint64_t playlist_id, std::vector<int> const& indices, int insert_index)
{
  auto* pl = findPlaylist(playlist_id);
  if (!pl || indices.empty())
    return false;

  int const n = static_cast<int>(pl->tracks.size());
  std::vector<bool> selected(static_cast<size_t>(n), false);
  for (int idx : indices)
  {
    if (idx >= 0 && idx < n)
      selected[static_cast<size_t>(idx)] = true;
  }

  insert_index = std::clamp(insert_index, 0, n);
  int adj_insert = 0;
  for (int i = 0; i < insert_index; ++i)
  {
    if (!selected[static_cast<size_t>(i)])
      ++adj_insert;
  }

  std::vector<TrackItem> moved;
  std::vector<TrackItem> remaining;
  moved.reserve(indices.size());
  remaining.reserve(static_cast<size_t>(n));

  int new_playing = -1;
  bool playing_was_moved = false;
  int playing_moved_offset = 0;

  for (int i = 0; i < n; ++i)
  {
    if (selected[static_cast<size_t>(i)])
    {
      if (i == pl->playing_index)
      {
        playing_was_moved = true;
        playing_moved_offset = static_cast<int>(moved.size());
      }
      moved.push_back(std::move(pl->tracks[static_cast<size_t>(i)]));
    }
    else
    {
      if (i == pl->playing_index)
        new_playing = static_cast<int>(remaining.size());
      remaining.push_back(std::move(pl->tracks[static_cast<size_t>(i)]));
    }
  }

  if (moved.empty())
    return false;

  if (!playing_was_moved && new_playing >= adj_insert)
    new_playing += static_cast<int>(moved.size());
  else if (playing_was_moved)
    new_playing = adj_insert + playing_moved_offset;

  remaining.insert(
      remaining.begin() + adj_insert,
      std::make_move_iterator(moved.begin()),
      std::make_move_iterator(moved.end()));

  pl->tracks = std::move(remaining);
  pl->playing_index = new_playing;
  pl->shuffle_bag.clear();
  pl->selected_indices.clear();
  for (size_t i = 0; i < moved.size(); ++i)
    pl->selected_indices.push_back(adj_insert + static_cast<int>(i));
  pl->focused_index = pl->selected_indices.front();
  return true;
}

void PlaylistManager::clearPlaylist(std::uint64_t playlist_id)
{
  if (auto* pl = findPlaylist(playlist_id))
  {
    pl->tracks.clear();
    pl->playing_index = -1;
    pl->focused_index = -1;
    invalidateIndices(*pl);
  }
}

std::optional<int> PlaylistManager::advanceNext(bool auto_advance)
{
  auto* pl = playingPlaylist();
  if (!pl || pl->tracks.empty())
    return std::nullopt;

  int const count = static_cast<int>(pl->tracks.size());
  int const cur = pl->playing_index;

  if (auto_advance)
  {
    if (mode == PlayMode::Single)
      return std::nullopt;
    if (mode == PlayMode::SingleLoop)
    {
      int idx = (cur >= 0 && cur < count) ? cur : 0;
      pl->playing_index = idx;
      return idx;
    }
  }

  if (mode == PlayMode::Random)
  {
    if (cur >= 0 && cur < count)
      pl->random_history.push_back(cur);
    if (pl->shuffle_bag.empty())
      refillShuffleBag(*pl, cur);
    if (pl->shuffle_bag.empty())
      return std::nullopt;
    int const next_idx = pl->shuffle_bag.back();
    pl->shuffle_bag.pop_back();
    pl->playing_index = next_idx;
    return next_idx;
  }

  int next_idx = (cur < 0) ? 0 : (cur + 1);
  if (next_idx >= count)
  {
    if (mode == PlayMode::Sequential && auto_advance)
      return std::nullopt;
    next_idx = 0;
  }
  pl->playing_index = next_idx;
  return next_idx;
}

std::optional<int> PlaylistManager::advancePrev()
{
  auto* pl = playingPlaylist();
  if (!pl || pl->tracks.empty())
    return std::nullopt;

  int const count = static_cast<int>(pl->tracks.size());
  int const cur = pl->playing_index;

  if (mode == PlayMode::Random)
  {
    while (!pl->random_history.empty())
    {
      int const prev_idx = pl->random_history.back();
      pl->random_history.pop_back();
      if (prev_idx >= 0 && prev_idx < count)
      {
        pl->playing_index = prev_idx;
        return prev_idx;
      }
    }
    int const fallback = (cur > 0) ? (cur - 1) : (count - 1);
    pl->playing_index = fallback;
    return fallback;
  }

  int prev_idx = (cur <= 0) ? (count - 1) : (cur - 1);
  pl->playing_index = prev_idx;
  return prev_idx;
}

void PlaylistManager::setPlayingTrack(std::uint64_t playlist_id, int index)
{
  for (auto& other : lists)
    other.playing_index = -1;
  if (auto* pl = findPlaylist(playlist_id))
  {
    playing_list_id = playlist_id;
    if (index >= 0 && index < static_cast<int>(pl->tracks.size()))
    {
      pl->playing_index = index;
      pl->last_track_index = index;
    }
    else
      pl->playing_index = -1;
  }
}

int PlaylistManager::importM3u8(std::uint64_t playlist_id, std::filesystem::path const& m3u_path)
{
  auto* pl = findPlaylist(playlist_id);
  if (!pl)
    return 0;

  std::ifstream ifs(m3u_path, std::ios::binary);
  if (!ifs.is_open())
    return 0;

  std::string bytes((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
  if (bytes.empty())
    return 0;

  // Strip UTF-8 BOM if present
  if (bytes.size() >= 3 &&
      static_cast<unsigned char>(bytes[0]) == 0xEF &&
      static_cast<unsigned char>(bytes[1]) == 0xBB &&
      static_cast<unsigned char>(bytes[2]) == 0xBF)
  {
    bytes.erase(0, 3);
  }

  tt::core::TextEncoding hint = tt::core::TextEncoding::Auto;
  if (detail::toLowerWide(m3u_path.extension().wstring()) == L".m3u8")
    hint = tt::core::TextEncoding::Utf8;

  tt::core::DecodedText decoded = tt::core::decodeBytes(bytes, hint);
  std::filesystem::path const base_dir = m3u_path.parent_path();

  std::wistringstream iss(decoded.text);
  std::wstring line;
  std::wstring pending_title;
  tt::audio::TimeUs pending_dur_us = 0;
  int added = 0;

  while (std::getline(iss, line))
  {
    std::wstring t = detail::trimLine(line);
    if (t.empty())
      continue;

    if (t.rfind(L"#EXTINF:", 0) == 0)
    {
      std::wstring rest = t.substr(8);
      size_t const comma = rest.find(L',');
      if (comma != std::wstring::npos)
      {
        double sec = 0.0;
        swscanf_s(rest.substr(0, comma).c_str(), L"%lf", &sec);
        if (sec > 0.0)
          pending_dur_us = static_cast<tt::audio::TimeUs>(sec * 1000000.0);
        pending_title = detail::trimLine(rest.substr(comma + 1));
      }
      continue;
    }

    if (t.front() == L'#')
      continue;

    TrackItem item;
    item.id = allocateTrackId();
    if (detail::isUrlLike(t))
    {
      item.file = t;
      item.title = pending_title.empty() ? t : pending_title;
      item.duration_us = pending_dur_us;
      item.available = false; // URL streams are marked offline-unavailable in M2
    }
    else
    {
      std::filesystem::path p(t);
      if (p.is_relative())
        p = (base_dir / p).lexically_normal();
      item.file = p;
      item.title = pending_title.empty() ? p.stem().wstring() : pending_title;
      item.duration_us = pending_dur_us;
      std::error_code ec;
      item.available = std::filesystem::exists(p, ec);
      if (ignore_missing_on_load && !item.available)
      {
        pending_title.clear();
        pending_dur_us = 0;
        continue;
      }
    }

    pl->tracks.push_back(std::move(item));
    pending_title.clear();
    pending_dur_us = 0;
    ++added;
  }

  pl->shuffle_bag.clear();
  return added;
}

bool PlaylistManager::exportM3u8(std::uint64_t playlist_id, std::filesystem::path const& m3u_path) const
{
  auto const* pl = findPlaylist(playlist_id);
  if (!pl)
    return false;

  std::filesystem::path tmp = m3u_path;
  tmp += L".tmp";

  std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
  if (!ofs.is_open())
    return false;

  // UTF-8 BOM + EXTM3U header
  ofs.write("\xEF\xBB\xBF#EXTM3U\n", 10);
  for (auto const& tr : pl->tracks)
  {
    int const secs = static_cast<int>(tr.duration_us / 1000000LL);
    std::string const title_utf8 = tt::core::wideToUtf8(tr.displayTitle());
    std::string const path_utf8 = tt::core::wideToUtf8(tr.file.wstring());
    ofs << "#EXTINF:" << secs << "," << title_utf8 << "\n";
    ofs << path_utf8 << "\n";
  }
  ofs.close();
  if (!ofs)
    return false;

  return detail::atomicReplaceFile(tmp, m3u_path);
}

bool PlaylistManager::saveToXml(std::filesystem::path const& xml_path) const
{
  std::error_code ec;
  if (xml_path.has_parent_path())
    std::filesystem::create_directories(xml_path.parent_path(), ec);

  pugi::xml_document doc;
  auto decl = doc.prepend_child(pugi::node_declaration);
  decl.append_attribute("version") = "1.0";
  decl.append_attribute("encoding") = "UTF-8";

  auto root = doc.append_child("ttplayer_playlists");
  root.append_attribute("schema") = 1;
  root.append_attribute("active_id") = static_cast<unsigned long long>(active_list_id);
  root.append_attribute("playing_id") = static_cast<unsigned long long>(playing_list_id);
  root.append_attribute("play_mode") = static_cast<int>(mode);

  for (auto const& pl : lists)
  {
    auto pl_node = root.append_child("playlist");
    pl_node.append_attribute("id") = static_cast<unsigned long long>(pl.id);
    pl_node.append_attribute("name") = tt::core::wideToUtf8(pl.name).c_str();
    pl_node.append_attribute("playing_index") = pl.playing_index;
    pl_node.append_attribute("last_track_index") = pl.last_track_index;
    pl_node.append_attribute("focused_index") = pl.focused_index;

    for (auto const& tr : pl.tracks)
    {
      auto t_node = pl_node.append_child("track");
      t_node.append_attribute("file") = tt::core::wideToUtf8(tr.file.wstring()).c_str();
      if (tr.begin_us > 0)
        t_node.append_attribute("begin_us") = static_cast<long long>(tr.begin_us);
      if (tr.end_us)
        t_node.append_attribute("end_us") = static_cast<long long>(*tr.end_us);
      if (!tr.title.empty())
        t_node.append_attribute("title") = tt::core::wideToUtf8(tr.title).c_str();
      if (!tr.artist.empty())
        t_node.append_attribute("artist") = tt::core::wideToUtf8(tr.artist).c_str();
      if (!tr.album.empty())
        t_node.append_attribute("album") = tt::core::wideToUtf8(tr.album).c_str();
      if (!tr.genre.empty())
        t_node.append_attribute("genre") = tt::core::wideToUtf8(tr.genre).c_str();
      if (!tr.comment.empty())
        t_node.append_attribute("comment") = tt::core::wideToUtf8(tr.comment).c_str();
      if (tr.year > 0)
        t_node.append_attribute("year") = tr.year;
      if (tr.track_number > 0)
        t_node.append_attribute("track_number") = tr.track_number;
      if (tr.rating > 0)
        t_node.append_attribute("rating") = std::clamp(tr.rating, 0, 5);
      if (tr.file_mtime > 0)
        t_node.append_attribute("file_mtime") = static_cast<unsigned long long>(tr.file_mtime);
      if (tr.duration_us > 0)
        t_node.append_attribute("duration_us") = static_cast<long long>(tr.duration_us);
      if (tr.sample_rate > 0)
        t_node.append_attribute("sample_rate") = tr.sample_rate;
      if (tr.channels > 0)
        t_node.append_attribute("channels") = tr.channels;
      if (tr.bitrate_kbps > 0)
        t_node.append_attribute("bitrate_kbps") = tr.bitrate_kbps;
      if (tr.info_loaded)
        t_node.append_attribute("info_loaded") = true;
    }
  }

  std::filesystem::path tmp = xml_path;
  tmp += L".tmp";
  std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
  if (!ofs.is_open())
    return false;
  doc.save(ofs, "  ", pugi::format_default, pugi::encoding_utf8);
  ofs.close();
  if (!ofs)
    return false;

  return detail::atomicReplaceFile(tmp, xml_path);
}

bool PlaylistManager::loadFromXml(std::filesystem::path const& xml_path)
{
  std::error_code ec;
  if (!std::filesystem::exists(xml_path, ec))
    return false;

  std::ifstream ifs(xml_path, std::ios::binary);
  if (!ifs.is_open())
    return false;

  pugi::xml_document doc;
  if (!doc.load(ifs))
    return false;

  auto root = doc.child("ttplayer_playlists");
  if (!root)
    return false;

  std::vector<Playlist> loaded;
  std::uint64_t max_list_id = 0;

  for (auto pl_node : root.children("playlist"))
  {
    Playlist pl;
    pl.id = pl_node.attribute("id").as_ullong(next_list_id++);
    max_list_id = std::max(max_list_id, pl.id);
    pl.name = tt::core::utf8ToWide(pl_node.attribute("name").as_string("默认列表"));
    pl.playing_index = pl_node.attribute("playing_index").as_int(-1);
    pl.last_track_index = pl_node.attribute("last_track_index").as_int(pl.playing_index);
    pl.focused_index = pl_node.attribute("focused_index").as_int(-1);

    for (auto t_node : pl_node.children("track"))
    {
      TrackItem item;
      item.id = allocateTrackId();
      item.file = tt::core::utf8ToWide(t_node.attribute("file").as_string());
      item.begin_us = t_node.attribute("begin_us").as_llong(0);
      if (auto end_attr = t_node.attribute("end_us"))
        item.end_us = end_attr.as_llong(0);
      item.title = tt::core::utf8ToWide(t_node.attribute("title").as_string());
      item.artist = tt::core::utf8ToWide(t_node.attribute("artist").as_string());
      item.album = tt::core::utf8ToWide(t_node.attribute("album").as_string());
      item.track_number = t_node.attribute("track_number").as_int(0);
      item.rating = std::clamp(t_node.attribute("rating").as_int(0), 0, 5);
      item.file_mtime = t_node.attribute("file_mtime").as_ullong(0);
      item.duration_us = t_node.attribute("duration_us").as_llong(0);
      item.sample_rate = t_node.attribute("sample_rate").as_int(0);
      item.channels = t_node.attribute("channels").as_int(0);
      item.bitrate_kbps = t_node.attribute("bitrate_kbps").as_int(0);
      bool const is_url = detail::isUrlLike(item.file.wstring());
      item.available = !is_url && std::filesystem::exists(item.file, ec);
      if (ignore_missing_on_load && !is_url && !item.available)
        continue;
      pl.tracks.push_back(std::move(item));
    }
    loaded.push_back(std::move(pl));
  }

  if (loaded.empty())
    return false;

  lists = std::move(loaded);
  next_list_id = std::max(next_list_id, max_list_id + 1);
  active_list_id = root.attribute("active_id").as_ullong(lists.front().id);
  playing_list_id = root.attribute("playing_id").as_ullong(lists.front().id);
  if (!findPlaylist(active_list_id))
    active_list_id = lists.front().id;
  if (!findPlaylist(playing_list_id))
    playing_list_id = lists.front().id;
  mode = static_cast<PlayMode>(std::clamp(root.attribute("play_mode").as_int(3), 0, 4));
  return true;
}

int PlaylistManager::activePlaylistIndex() const
{
  for (size_t i = 0; i < lists.size(); ++i)
  {
    if (lists[i].id == active_list_id)
      return static_cast<int>(i);
  }
  return 0;
}

void PlaylistManager::setActivePlaylistByIndex(int index)
{
  if (lists.empty())
    return;
  int const clamped = std::clamp(index, 0, static_cast<int>(lists.size()) - 1);
  active_list_id = lists[static_cast<size_t>(clamped)].id;
  playing_list_id = active_list_id;
}

namespace detail {

void writeTrackXmlNode(pugi::xml_node pl_node, TrackItem const& tr, bool save_tags_cache)
{
  auto t_node = pl_node.append_child("track");
  t_node.append_attribute("file") = tt::core::wideToUtf8(tr.file.wstring()).c_str();
  if (tr.begin_us > 0)
    t_node.append_attribute("begin_us") = static_cast<long long>(tr.begin_us);
  if (tr.end_us)
    t_node.append_attribute("end_us") = static_cast<long long>(*tr.end_us);

  if (!save_tags_cache || !tr.info_loaded)
    return;

  if (!tr.title.empty())
    t_node.append_attribute("title") = tt::core::wideToUtf8(tr.title).c_str();
  if (!tr.artist.empty())
    t_node.append_attribute("artist") = tt::core::wideToUtf8(tr.artist).c_str();
  if (!tr.album.empty())
    t_node.append_attribute("album") = tt::core::wideToUtf8(tr.album).c_str();
  if (!tr.genre.empty())
    t_node.append_attribute("genre") = tt::core::wideToUtf8(tr.genre).c_str();
  if (!tr.comment.empty())
    t_node.append_attribute("comment") = tt::core::wideToUtf8(tr.comment).c_str();
  if (tr.year > 0)
    t_node.append_attribute("year") = tr.year;
  if (tr.track_number > 0)
    t_node.append_attribute("track_number") = tr.track_number;
  if (tr.rating > 0)
    t_node.append_attribute("rating") = std::clamp(tr.rating, 0, 5);
  if (tr.file_mtime > 0)
    t_node.append_attribute("file_mtime") = static_cast<unsigned long long>(tr.file_mtime);
  if (tr.duration_us > 0)
    t_node.append_attribute("duration_us") = static_cast<long long>(tr.duration_us);
  if (tr.sample_rate > 0)
    t_node.append_attribute("sample_rate") = tr.sample_rate;
  if (tr.channels > 0)
    t_node.append_attribute("channels") = tr.channels;
  if (tr.bitrate_kbps > 0)
    t_node.append_attribute("bitrate_kbps") = tr.bitrate_kbps;
  t_node.append_attribute("info_loaded") = true;
}

TrackItem readTrackXmlNode(pugi::xml_node t_node, std::uint64_t id, std::error_code& ec)
{
  TrackItem item;
  item.id = id;
  item.file = tt::core::utf8ToWide(t_node.attribute("file").as_string());
  item.begin_us = t_node.attribute("begin_us").as_llong(0);
  if (auto end_attr = t_node.attribute("end_us"))
    item.end_us = end_attr.as_llong(0);
  item.title = tt::core::utf8ToWide(t_node.attribute("title").as_string());
  item.artist = tt::core::utf8ToWide(t_node.attribute("artist").as_string());
  item.album = tt::core::utf8ToWide(t_node.attribute("album").as_string());
  item.genre = tt::core::utf8ToWide(t_node.attribute("genre").as_string());
  item.comment = tt::core::utf8ToWide(t_node.attribute("comment").as_string());
  item.year = t_node.attribute("year").as_int(0);
  item.track_number = t_node.attribute("track_number").as_int(0);
  item.rating = std::clamp(t_node.attribute("rating").as_int(0), 0, 5);
  item.file_mtime = t_node.attribute("file_mtime").as_ullong(0);
  item.duration_us = t_node.attribute("duration_us").as_llong(0);
  item.sample_rate = t_node.attribute("sample_rate").as_int(0);
  item.channels = t_node.attribute("channels").as_int(0);
  item.bitrate_kbps = t_node.attribute("bitrate_kbps").as_int(0);
  item.info_loaded = t_node.attribute("info_loaded").as_bool(
      item.duration_us > 0 || !item.artist.empty() || !item.album.empty());

  if (auto tag_node = t_node.child("tag"))
  {
    for (auto f_node : tag_node.children("f"))
    {
      std::wstring key = tt::core::utf8ToWide(f_node.attribute("name").as_string());
      std::wstring val = tt::core::utf8ToWide(f_node.attribute("val").as_string());
      if (!key.empty() && !val.empty())
        item.extra_tags.emplace_back(std::move(key), std::move(val));
    }
  }

  bool const is_url = isUrlLike(item.file.wstring());
  item.available = !is_url && std::filesystem::exists(item.file, ec);
  return item;
}

bool isFourDigitXmlSlot(std::filesystem::path const& path, int& out_slot)
{
  std::wstring const name = path.filename().wstring();
  if (name.size() != 8 || toLowerWide(path.extension().wstring()) != L".xml")
    return false;
  for (int i = 0; i < 4; ++i)
  {
    if (name[static_cast<size_t>(i)] < L'0' || name[static_cast<size_t>(i)] > L'9')
      return false;
  }
  out_slot = _wtoi(name.substr(0, 4).c_str());
  return true;
}

} // namespace detail

bool PlaylistManager::saveToDirectory(std::filesystem::path const& dir_path) const
{
  std::error_code ec;
  std::filesystem::create_directories(dir_path, ec);

  // Save each playlist as 0000.xml, 0001.xml, ... (official slot-ordered storage)
  for (size_t i = 0; i < lists.size(); ++i)
  {
    auto const& pl = lists[i];
    pugi::xml_document doc;
    auto decl = doc.prepend_child(pugi::node_declaration);
    decl.append_attribute("version") = "1.0";
    decl.append_attribute("encoding") = "UTF-8";

    auto pl_node = doc.append_child("playlist");
    pl_node.append_attribute("id") = static_cast<unsigned long long>(pl.id);
    pl_node.append_attribute("name") = tt::core::wideToUtf8(pl.name).c_str();
    pl_node.append_attribute("playing_index") = pl.playing_index;
    pl_node.append_attribute("last_track_index") = pl.last_track_index;
    pl_node.append_attribute("focused_index") = pl.focused_index;

    for (auto const& tr : pl.tracks)
      detail::writeTrackXmlNode(pl_node, tr, save_tags_cache);

    std::filesystem::path const file_path = dir_path / tt::core::formatString(L"%04zu.xml", i);
    std::filesystem::path tmp = file_path;
    tmp += L".tmp";
    std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open())
      continue;
    doc.save(ofs, "  ", pugi::format_default, pugi::encoding_utf8);
    ofs.close();
    if (ofs)
      detail::atomicReplaceFile(tmp, file_path);
  }

  // Remove stale slot files beyond lists.size() and legacy index.xml / list_*.xml
  std::filesystem::remove(dir_path / L"index.xml", ec);
  for (auto it = std::filesystem::directory_iterator(dir_path, ec);
       it != std::filesystem::directory_iterator(); ++it)
  {
    if (!it->is_regular_file(ec))
      continue;
    std::wstring const fname = it->path().filename().wstring();
    int slot = -1;
    if (detail::isFourDigitXmlSlot(it->path(), slot))
    {
      if (slot >= static_cast<int>(lists.size()))
        std::filesystem::remove(it->path(), ec);
    }
    else if (fname.rfind(L"list_", 0) == 0 && detail::toLowerWide(it->path().extension().wstring()) == L".xml")
    {
      std::filesystem::remove(it->path(), ec);
    }
  }

  return true;
}

bool PlaylistManager::loadFromDirectory(
    std::filesystem::path const& dir_path,
    int active_index_hint,
    PlayMode mode_hint)
{
  std::error_code ec;
  if (!std::filesystem::exists(dir_path, ec))
    return false;

  // Prefer slot-numbered 0000.xml, 0001.xml, ...
  std::vector<std::pair<int, std::filesystem::path>> slot_files;
  for (auto it = std::filesystem::directory_iterator(dir_path, ec);
       it != std::filesystem::directory_iterator(); ++it)
  {
    if (!it->is_regular_file(ec))
      continue;
    int slot = -1;
    if (detail::isFourDigitXmlSlot(it->path(), slot))
      slot_files.emplace_back(slot, it->path());
  }

  if (!slot_files.empty())
  {
    std::sort(slot_files.begin(), slot_files.end(), [](auto const& a, auto const& b) {
      return a.first < b.first;
    });

    std::vector<Playlist> loaded;
    std::uint64_t max_list_id = 0;
    for (auto const& sf : slot_files)
    {
      std::ifstream lifs(sf.second, std::ios::binary);
      pugi::xml_document ldoc;
      if (!lifs.is_open() || !ldoc.load(lifs))
        continue;
      auto pl_node = ldoc.child("playlist");
      if (!pl_node)
        continue;

      Playlist pl;
      pl.id = pl_node.attribute("id").as_ullong(next_list_id++);
      max_list_id = std::max(max_list_id, pl.id);
      pl.name = tt::core::utf8ToWide(pl_node.attribute("name").as_string("默认列表"));
      pl.playing_index = pl_node.attribute("playing_index").as_int(-1);
      pl.last_track_index = pl_node.attribute("last_track_index").as_int(pl.playing_index);
      pl.focused_index = pl_node.attribute("focused_index").as_int(-1);
      for (auto t_node : pl_node.children("track"))
      {
        TrackItem item = detail::readTrackXmlNode(t_node, allocateTrackId(), ec);
        bool const is_url = detail::isUrlLike(item.file.wstring());
        if (ignore_missing_on_load && !is_url && !item.available)
          continue;
        pl.tracks.push_back(std::move(item));
      }
      loaded.push_back(std::move(pl));
    }

    if (loaded.empty())
      return false;

    lists = std::move(loaded);
    next_list_id = std::max(next_list_id, max_list_id + 1);
    setActivePlaylistByIndex(active_index_hint);
    mode = mode_hint;
    return true;
  }

  // Legacy fallback: index.xml + list_*.xml
  std::filesystem::path const idx_path = dir_path / L"index.xml";
  if (!std::filesystem::exists(idx_path, ec))
    return loadFromXml(dir_path / L"playlists.xml");

  std::ifstream ifs(idx_path, std::ios::binary);
  if (!ifs.is_open())
    return false;
  pugi::xml_document idx_doc;
  if (!idx_doc.load(ifs))
    return false;
  auto root = idx_doc.child("ttplayer_playlist_index");
  if (!root)
    return false;

  std::vector<Playlist> loaded;
  std::uint64_t max_list_id = 0;

  for (auto entry : root.children("list"))
  {
    std::uint64_t const id = entry.attribute("id").as_ullong(next_list_id++);
    max_list_id = std::max(max_list_id, id);
    std::wstring const name = tt::core::utf8ToWide(entry.attribute("name").as_string("默认列表"));
    std::filesystem::path const list_file = dir_path / tt::core::utf8ToWide(entry.attribute("file").as_string());

    Playlist pl;
    pl.id = id;
    pl.name = name;

    std::ifstream lifs(list_file, std::ios::binary);
    pugi::xml_document ldoc;
    if (lifs.is_open() && ldoc.load(lifs))
    {
      if (auto pl_node = ldoc.child("playlist"))
      {
        pl.playing_index = pl_node.attribute("playing_index").as_int(-1);
        pl.last_track_index = pl_node.attribute("last_track_index").as_int(pl.playing_index);
        pl.focused_index = pl_node.attribute("focused_index").as_int(-1);
        for (auto t_node : pl_node.children("track"))
        {
          TrackItem item = detail::readTrackXmlNode(t_node, allocateTrackId(), ec);
          bool const is_url = detail::isUrlLike(item.file.wstring());
          if (ignore_missing_on_load && !is_url && !item.available)
            continue;
          pl.tracks.push_back(std::move(item));
        }
      }
    }
    loaded.push_back(std::move(pl));
  }

  if (loaded.empty())
    return false;

  lists = std::move(loaded);
  next_list_id = std::max(next_list_id, max_list_id + 1);
  active_list_id = root.attribute("active_id").as_ullong(lists.front().id);
  playing_list_id = root.attribute("playing_id").as_ullong(lists.front().id);
  if (!findPlaylist(active_list_id))
    active_list_id = lists.front().id;
  if (!findPlaylist(playing_list_id))
    playing_list_id = lists.front().id;
  mode = static_cast<PlayMode>(std::clamp(root.attribute("play_mode").as_int(3), 0, 4));
  return true;
}

bool PlaylistManager::isSupportedAudioExtension(std::filesystem::path const& path)
{
  std::wstring const ext = detail::toLowerWide(path.extension().wstring());
  static wchar_t const* const kExts[] = {
      L".mp3", L".wav", L".flac", L".ape", L".alac", L".m4a",
      L".aac", L".ogg", L".opus", L".wv", L".wma", L".mpc", L".tta", L".cue"};
  for (wchar_t const* e : kExts)
  {
    if (ext == e)
      return true;
  }
  return false;
}

void PlaylistManager::refillShuffleBag(Playlist& pl, int exclude_index)
{
  pl.shuffle_bag.clear();
  int const count = static_cast<int>(pl.tracks.size());
  if (count <= 0)
    return;
  for (int i = 0; i < count; ++i)
  {
    if (count > 1 && i == exclude_index)
      continue;
    pl.shuffle_bag.push_back(i);
  }
  std::shuffle(pl.shuffle_bag.begin(), pl.shuffle_bag.end(), rng);
}

void PlaylistManager::invalidateIndices(Playlist& pl)
{
  pl.selected_indices.clear();
  pl.shuffle_bag.clear();
  pl.random_history.clear();
}

} // namespace tt::playlist
