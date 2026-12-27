#include "visual/fullscreen_layout.hpp"

#include <algorithm>
#include <cmath>

namespace tt::visual {

FullscreenLayout computeFullscreenLayout(
    FullscreenMode mode,
    VisualMode visual_mode,
    bool fs_unified,
    std::array<int, 5> const& pos_relation,
    std::array<int, 5> const& lyric_percent,
    float width,
    float height) {
  FullscreenLayout out{};
  if (width <= 0.0f || height <= 0.0f)
    return out;

  D2D1_RECT_F const full = D2D1::RectF(0.0f, 0.0f, width, height);

  if (mode == FullscreenMode::LyricsOnly) {
    out.draw_lyric = true;
    out.lyric_rect = full;
    return out;
  }

  if (mode == FullscreenMode::VisualOnly) {
    out.draw_visual = true;
    out.visual_rect = full;
    return out;
  }

  if (mode == FullscreenMode::Combined) {
    int const idx = fs_unified ? 0 : std::clamp(static_cast<int>(visual_mode), 1, 4);
    int const rel = std::clamp(pos_relation[static_cast<size_t>(idx)], 0, 4);
    int const pct = std::clamp(lyric_percent[static_cast<size_t>(idx)], 10, 100);
    float const ratio = static_cast<float>(pct) * 0.01f;

    out.draw_visual = true;
    out.draw_lyric = true;

    if (rel == 0 || pct >= 100) {
      out.is_overlap = true;
      out.visual_rect = full;
      out.lyric_rect = full;
    } else if (rel == 1) {
      // Lyrics on top, visual on bottom
      float const split_y = std::roundf(height * ratio);
      out.lyric_rect = D2D1::RectF(0.0f, 0.0f, width, split_y);
      out.visual_rect = D2D1::RectF(0.0f, split_y, width, height);
    } else if (rel == 2) {
      // Lyrics on bottom, visual on top
      float const split_y = std::roundf(height * (1.0f - ratio));
      out.visual_rect = D2D1::RectF(0.0f, 0.0f, width, split_y);
      out.lyric_rect = D2D1::RectF(0.0f, split_y, width, height);
    } else if (rel == 3) {
      // Lyrics on left, visual on right
      float const split_x = std::roundf(width * ratio);
      out.lyric_rect = D2D1::RectF(0.0f, 0.0f, split_x, height);
      out.visual_rect = D2D1::RectF(split_x, 0.0f, width, height);
    } else {
      // Lyrics on right, visual on left
      float const split_x = std::roundf(width * (1.0f - ratio));
      out.visual_rect = D2D1::RectF(0.0f, 0.0f, split_x, height);
      out.lyric_rect = D2D1::RectF(split_x, 0.0f, width, height);
    }
    return out;
  }

  return out;
}

} // namespace tt::visual
