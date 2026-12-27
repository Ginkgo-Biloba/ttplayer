#pragma once

#include <array>

namespace tt::visual {

enum class VisualMode : int {
  Off = 0,
  Starfield = 1,
  Spectrum = 2,
  Oscilloscope = 3,
  AlbumCover = 4,
  LEN
};

inline constexpr size_t VisualModeLen = static_cast<size_t>(VisualMode::LEN);

inline constexpr std::array<wchar_t const*, VisualModeLen> kVisualModeLabels = {
    L"<不显示>",
    L"梦幻星空",
    L"频谱分析",
    L"示波显示",
    L"专辑封面",
};

} // namespace tt::visual
