#include "AudioSupport.hpp"

#include <bass.h>
#include <fileref.h>
#include <tag.h>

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

std::string readTitle(const std::filesystem::path &path) {
  TagLib::FileRef file(path.c_str(), false);
  if (file.isNull() || !file.tag()) return {};
  return file.tag()->title().to8Bit(true);
}
}
