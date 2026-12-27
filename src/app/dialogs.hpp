#pragma once

#include "app/player_config.hpp"
#include "audio/audio_types.hpp"
#include "playlist/playlist_model.hpp"

#include <windows.h>

#include <optional>
#include <string_view>
#include <vector>

namespace tt::app {

struct FindTrackResult {
  std::vector<int> indices;
  bool play_first = false;
};

// Returns selected track indices in playlist if user picked tracks to locate (and optionally play).
std::optional<FindTrackResult> showFindTrackDialog(
    HINSTANCE instance,
    HWND owner,
    tt::playlist::Playlist const& playlist,
    std::wstring_view font_family = {});

// Shows TagLib metadata editor + embedded cover preview (2-tab layout); returns true if any track tags were saved.
bool showFilePropertiesDialog(
    HINSTANCE instance,
    HWND owner,
    tt::playlist::Playlist& playlist,
    int initial_index,
    std::wstring_view font_family = {});

// Runs a modal progress dialog while probing metadata for a batch of audio files.
bool showImportProgressDialog(
    HWND owner,
    HINSTANCE instance,
    std::wstring const& font_family,
    tt::playlist::PlaylistManager& mgr,
    std::vector<std::filesystem::path> const& files,
    bool probe_metadata,
    std::vector<tt::playlist::TrackItem>& out_items);

} // namespace tt::app
