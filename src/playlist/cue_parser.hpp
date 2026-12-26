#pragma once

#include "audio/audio_types.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace tt::playlist {

struct CueTrack {
  int track_number = 0;
  std::wstring title;
  std::wstring performer;
  std::wstring album;
  std::filesystem::path audio_file;
  tt::audio::TimeUs begin_us = 0;
  std::optional<tt::audio::TimeUs> end_us;
};

struct CueSheet {
  std::wstring album_title;
  std::wstring album_performer;
  std::vector<CueTrack> tracks;
};

// Converts CD frames (75 fps) to microseconds with ceiling rounding.
tt::audio::TimeUs cueFramesToUs(std::int64_t frames);

// Parses MM:SS:FF into microseconds.
std::optional<tt::audio::TimeUs> parseCueTimestamp(std::wstring_view text);

// Parses a CUE file from disk.
bool parseCueFile(std::filesystem::path const& cue_path, CueSheet& out_sheet);

// Parses CUE text content given the base directory for resolving FILE paths.
bool parseCueText(
    std::wstring_view content,
    std::filesystem::path const& base_dir,
    std::wstring_view cue_stem,
    CueSheet& out_sheet);

} // namespace tt::playlist
