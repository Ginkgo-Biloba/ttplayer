#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace playlist { struct Source; }

namespace audio {
struct ReplayGainInfo {
  std::optional<float> track_gain_db;
  std::optional<float> track_peak;
  std::optional<float> album_gain_db;
  std::optional<float> album_peak;
};
std::vector<std::string> loadDecoders(const std::filesystem::path &frameworks);
ReplayGainInfo readReplayGainInfo(const playlist::Source &source);
float replayGainScale(const ReplayGainInfo &info, int mode, float preamp_db = 0);
float readReplayGain(const playlist::Source &source);
std::string readTitle(const std::filesystem::path &path);
}
