#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace audio {
std::vector<std::string> loadDecoders(const std::filesystem::path &frameworks);
std::string readTitle(const std::filesystem::path &path);
}
