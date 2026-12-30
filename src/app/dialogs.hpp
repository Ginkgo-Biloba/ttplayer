#pragma once

#include "app/player_config.hpp"
#include "audio/audio_types.hpp"
#include "playlist/playlist_model.hpp"

#include <windows.h>

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tt::app {

struct PlaylistFindQuery {
  std::wstring title;
  std::wstring artist;
  std::wstring album;
  bool quick = true;
  bool search_down = true;
  bool match_case = false;
  bool whole_word = false;

  bool hasAnyTerm() const
  {
    if (quick)
      return !title.empty();
    return !title.empty() || !artist.empty() || !album.empty();
  }
};

// Shows Sonic-aligned Quick Locate (quick=true) or Find Song (quick=false) dialog.
// Calls on_find(query, select_all) live / on button click without closing Find Song dialog.
void showPlaylistFindDialog(
    HINSTANCE instance,
    HWND owner,
    bool quick,
    PlaylistFindQuery& query,
    std::function<bool(PlaylistFindQuery const& q, bool select_all)> on_find,
    std::wstring_view font_family = {},
    bool dark_mode = false);

// Shows read-only TagLib metadata viewer + embedded cover preview/export (2-tab layout);
// returns true if track metadata cache in playlist was refreshed.
bool showFilePropertiesDialog(
    HINSTANCE instance,
    HWND owner,
    tt::playlist::Playlist& playlist,
    int initial_index,
    std::wstring_view font_family = {},
    int* mp3_read_priority = nullptr);

// Runs a modal progress dialog while probing metadata for a batch of audio files.
bool showImportProgressDialog(
    HWND owner,
    HINSTANCE instance,
    std::wstring const& font_family,
    tt::playlist::PlaylistManager& mgr,
    std::vector<std::filesystem::path> const& files,
    bool probe_metadata,
    std::vector<tt::playlist::TrackItem>& out_items);

// Prompts user for a signed millisecond offset (positive = delay, negative = advance).
std::optional<std::int64_t> showAdjustLyricsOffsetDialog(
    HWND owner,
    HINSTANCE instance,
    std::wstring_view font_family,
    bool dark_mode = false);

} // namespace tt::app
