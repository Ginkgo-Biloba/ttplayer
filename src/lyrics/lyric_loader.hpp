#pragma once

#include "core/text.hpp"
#include "lyrics/lrc_parser.hpp"

#include <filesystem>
#include <string>

namespace tt::lyrics {

enum class LyricSource {
  None,
  SidecarFile,
  EmbeddedTag,
  SearchDirectory
};

struct LyricLoadResult {
  Lyrics lyrics;
  LyricSource source = LyricSource::None;
  std::filesystem::path file_path; // Populated when loaded from disk
};

// Finds and loads synchronized lyrics for a track:
// 1. Same directory matching "<stem>.lrc", "<artist> - <title>.lrc", "<title>.lrc"
// 2. Embedded lyrics tag via TagLib
// 3. Configured search_dirs (';'-separated, supports "<Sound Folder>" and '*' recursive prefix)
LyricLoadResult loadLyricsForTrack(
    std::filesystem::path const& track_path,
    std::wstring const& artist,
    std::wstring const& title,
    std::wstring const& search_dirs,
    tt::core::TextEncoding encoding_hint = tt::core::TextEncoding::Auto,
    bool load_embedded = true,
    bool trim_spaces = true);

} // namespace tt::lyrics
