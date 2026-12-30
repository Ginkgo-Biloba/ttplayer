#include "AudioSupport.hpp"

#include <bass.h>
#include <algorithm>
#include <fileref.h>
#include <tag.h>
#include <tpropertymap.h>
#include <tbytevectorstream.h>
#include <cmath>
#include <cctype>
#include <sstream>
#include "Playlist.hpp"

namespace audio {
std::vector<std::string> loadDecoders(const std::filesystem::path &frameworks) {
  std::vector<std::string> failed;
  for (auto name : {"bassflac", "bassape", "bassopus", "basswv"}) {
    const auto path = frameworks / (std::string("lib") + name + ".dylib");
    if (!BASS_PluginLoad(path.c_str(), 0) && BASS_ErrorGetCode() != BASS_ERROR_ALREADY) {
      failed.emplace_back(name);
    }
  }
  return failed;
}

namespace {
bool number(const TagLib::StringList &values, double &result, bool decibels) {
  if (values.isEmpty()) return false;
  std::istringstream input(values.front().to8Bit(true));
  input.imbue(std::locale::classic());
  if (!(input >> result) || !std::isfinite(result)) return false;
  input >> std::ws;
  if (input.eof()) return true;
  std::string unit;
  if (!decibels || !(input >> unit) || (unit != "dB" && unit != "db" && unit != "DB" && unit != "Db"))
    return false;
  return (input >> std::ws).eof();
}

ReplayGainInfo readReplayGainFile(const TagLib::FileRef &file) {
  ReplayGainInfo result;
  if (file.isNull()) return result;
  for (const auto &entry : file.properties()) {
    std::string key = entry.first.to8Bit(true);
    for (char &value : key)
      value = static_cast<char>(std::toupper(static_cast<unsigned char>(value)));
    double numberValue = 0;
    if (key == "REPLAYGAIN_TRACK_GAIN" && number(entry.second, numberValue, true))
      result.track_gain_db = static_cast<float>(numberValue);
    else if (key == "REPLAYGAIN_TRACK_PEAK" && number(entry.second, numberValue, false))
      result.track_peak = static_cast<float>(numberValue);
    else if (key == "REPLAYGAIN_ALBUM_GAIN" && number(entry.second, numberValue, true))
      result.album_gain_db = static_cast<float>(numberValue);
    else if (key == "REPLAYGAIN_ALBUM_PEAK" && number(entry.second, numberValue, false))
      result.album_peak = static_cast<float>(numberValue);
  }
  return result;
}
}

ReplayGainInfo readReplayGainInfo(const playlist::Source &source) {
  if (source.bytes.empty()) return source.file.empty() ? ReplayGainInfo{} :
    readReplayGainFile(TagLib::FileRef(source.file.c_str(), false));
  TagLib::ByteVectorStream data(TagLib::ByteVector(
    reinterpret_cast<const char *>(source.bytes.data()), source.bytes.size()));
  return readReplayGainFile(TagLib::FileRef(&data, false));
}

float replayGainScale(const ReplayGainInfo &info, int mode, float preamp_db) {
  if (mode <= 0) return 1;
  std::optional<float> gain;
  if (mode == 2 && info.album_gain_db && info.album_peak && *info.album_peak >= 0)
    gain = info.album_gain_db;
  else if (info.track_gain_db && info.track_peak && *info.track_peak >= 0)
    gain = info.track_gain_db;
  if (!gain) return 1;
  const float db = std::clamp(*gain + preamp_db, -96.f, 96.f);
  const float scale = std::pow(10.f, db / 20.f);
  return std::isfinite(scale) && scale > 0 ? scale : 1;
}

float readReplayGain(const playlist::Source &source) {
  return replayGainScale(readReplayGainInfo(source), 1);
}

std::string readTitle(const std::filesystem::path &path) {
  TagLib::FileRef file(path.c_str(), false);
  if (file.isNull() || !file.tag()) return {};
  return file.tag()->title().to8Bit(true);
}
}
