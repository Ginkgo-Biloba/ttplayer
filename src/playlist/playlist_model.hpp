#pragma once

#include "audio/audio_types.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <random>
#include <string>
#include <vector>

namespace tt::playlist {

enum class PlayMode {
  Single = 0,
  SingleLoop = 1,
  Sequential = 2,
  Loop = 3,
  Random = 4
};

struct TrackItem {
  std::uint64_t id = 0;
  std::filesystem::path file;
  tt::audio::TimeUs begin_us = 0;
  std::optional<tt::audio::TimeUs> end_us;
  std::wstring title;
  std::wstring artist;
  std::wstring album;
  tt::audio::TimeUs duration_us = 0;
  int sample_rate = 0;
  int channels = 0;
  int bitrate_kbps = 0;
  bool available = true;

  tt::audio::TrackRef toTrackRef() const
  {
    return tt::audio::TrackRef{id, file, begin_us, end_us};
  }

  std::wstring displayTitle() const;
};

struct Playlist {
  std::uint64_t id = 0;
  std::wstring name;
  std::vector<TrackItem> tracks;

  int playing_index = -1;
  int focused_index = -1;
  int last_track_index = -1;
  std::vector<int> selected_indices;

  // Random shuffle bag and history stack (indices into tracks)
  std::vector<int> shuffle_bag;
  std::vector<int> random_history;
};

class PlaylistManager {
public:
  PlaylistManager();

  bool createPlaylistAt(std::wstring name, std::uint64_t id_override = 0);
  std::uint64_t createPlaylist(std::wstring name);
  bool removePlaylist(std::uint64_t playlist_id);
  bool renamePlaylist(std::uint64_t playlist_id, std::wstring new_name);
  void sortPlaylistsByName();

  Playlist* findPlaylist(std::uint64_t playlist_id);
  Playlist const* findPlaylist(std::uint64_t playlist_id) const;
  Playlist* activePlaylist();
  Playlist const* activePlaylist() const;
  Playlist* playingPlaylist();
  Playlist const* playingPlaylist() const;

  std::vector<Playlist> const& playlists() const { return lists; }
  std::uint64_t activePlaylistId() const { return active_list_id; }
  std::uint64_t playingPlaylistId() const { return playing_list_id; }
  void setActivePlaylistId(std::uint64_t id);
  void setPlayingPlaylistId(std::uint64_t id);

  PlayMode playMode() const { return mode; }
  void setPlayMode(PlayMode m) { mode = m; }

  std::uint64_t allocateTrackId();

  // Track operations on a specific playlist
  int addTrack(std::uint64_t playlist_id, TrackItem item);
  int addFileWithProbe(std::uint64_t playlist_id, std::filesystem::path const& path);
  int addDirectoryRecursive(std::uint64_t playlist_id, std::filesystem::path const& dir);
  bool removeTracks(std::uint64_t playlist_id, std::vector<int> indices);
  bool moveTracksTo(std::uint64_t playlist_id, std::vector<int> const& indices, int insert_index);
  void clearPlaylist(std::uint64_t playlist_id);

  // Playback navigation on playing playlist
  std::optional<int> advanceNext(bool auto_advance);
  std::optional<int> advancePrev();
  void setPlayingTrack(std::uint64_t playlist_id, int index);

  // M3U / M3U8 import & export
  int importM3u8(std::uint64_t playlist_id, std::filesystem::path const& m3u_path);
  bool exportM3u8(std::uint64_t playlist_id, std::filesystem::path const& m3u_path) const;

  // XML persistence (atomic write via .tmp + MoveFileExW)
  bool saveToXml(std::filesystem::path const& xml_path) const;
  bool loadFromXml(std::filesystem::path const& xml_path);
  bool saveToDirectory(std::filesystem::path const& dir_path) const;
  bool loadFromDirectory(std::filesystem::path const& dir_path);

  static bool isSupportedAudioExtension(std::filesystem::path const& path);

private:
  void refillShuffleBag(Playlist& pl, int exclude_index);
  void invalidateIndices(Playlist& pl);

  std::vector<Playlist> lists;
  std::uint64_t next_list_id = 1;
  std::uint64_t next_track_id = 1;
  std::uint64_t active_list_id = 0;
  std::uint64_t playing_list_id = 0;
  PlayMode mode = PlayMode::Loop;
  std::mt19937 rng;
};

} // namespace tt::playlist
