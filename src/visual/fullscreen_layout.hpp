#pragma once

#include "visual/visual_types.hpp"

#include <d2d1_1.h>

#include <array>

namespace tt::visual {

enum class FullscreenMode {
  None = 0,
  LyricsOnly = 1,
  VisualOnly = 2,
  Combined = 3,
};

struct FullscreenLayout {
  D2D1_RECT_F visual_rect{};
  D2D1_RECT_F lyric_rect{};
  bool draw_visual = false;
  bool draw_lyric = false;
  bool is_overlap = false;
};

FullscreenLayout computeFullscreenLayout(
    FullscreenMode mode,
    VisualMode visual_mode,
    bool fs_unified,
    std::array<int, 5> const& pos_relation,
    std::array<int, 5> const& lyric_percent,
    float width,
    float height);

} // namespace tt::visual
