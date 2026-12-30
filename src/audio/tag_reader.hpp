#pragma once

#include "audio/audio_types.hpp"

#include <filesystem>
#include <optional>
#include <vector>

namespace tt::audio {

// 0 = APEv2 > ID3v2, 1 = ID3v2 > APEv2
void setMp3TagReadPriority(int priority);
int mp3TagReadPriority();

bool readTrackMetadata(
    std::filesystem::path const& path,
    TrackMetadata& out_meta,
    bool check_cover = false);

bool writeTrackMetadata(
    std::filesystem::path const& path,
    TrackMetadata const& meta);

std::optional<EmbeddedCover> readEmbeddedCover(std::filesystem::path const& path);

// Reads embedded synchronized or unsynchronized lyrics if present in tags.
std::optional<std::wstring> readEmbeddedLyrics(std::filesystem::path const& path);

// Reads embedded ReplayGain tags (track/album gain & peak) if present.
ReplayGainInfo readReplayGain(std::filesystem::path const& path);

// Formats display title as "Artist - Title" or falls back to filename stem.
std::wstring formatDisplayTitle(
    std::filesystem::path const& path,
    TrackMetadata const& meta);

} // namespace tt::audio
