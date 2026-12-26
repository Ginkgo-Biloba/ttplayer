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

} // namespace tt::app
