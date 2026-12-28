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

enum class DreamLogicalPreset : int {
  P380x240 = 0,
  P480x270,
  P480x360,
  P640x360,
  P640x480,
  P960x540,
  P960x720,
  LEN
};

inline constexpr size_t DreamLogicalPresetLen = static_cast<size_t>(DreamLogicalPreset::LEN);

struct DreamLogicalPixelOption {
  DreamLogicalPreset preset;
  int pixels;
  wchar_t const* label;
};

inline constexpr std::array<DreamLogicalPixelOption, DreamLogicalPresetLen>
    kDreamLogicalPixelOptions = {{
        {DreamLogicalPreset::P380x240, 380 * 240, L"380×240 (原版)"},
        {DreamLogicalPreset::P480x270, 480 * 270, L"480×270"},
        {DreamLogicalPreset::P480x360, 480 * 360, L"480×360"},
        {DreamLogicalPreset::P640x360, 640 * 360, L"640×360"},
        {DreamLogicalPreset::P640x480, 640 * 480, L"640×480"},
        {DreamLogicalPreset::P960x540, 960 * 540, L"960×540"},
        {DreamLogicalPreset::P960x720, 960 * 720, L"960×720"},
    }};

inline constexpr int dreamLogicalPixelsFor(DreamLogicalPreset preset) {
  size_t const idx = static_cast<size_t>(preset);
  if (idx < DreamLogicalPresetLen)
    return kDreamLogicalPixelOptions[idx].pixels;
  return kDreamLogicalPixelOptions[static_cast<size_t>(DreamLogicalPreset::P960x540)].pixels;
}

} // namespace tt::visual
