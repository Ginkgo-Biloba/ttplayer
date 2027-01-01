#pragma once

#include "core/geometry.hpp"
#include "lyrics/lrc_parser.hpp"
#include "win/com_ptr.hpp"

#include <d2d1_1.h>
#include <dwrite_3.h>

#include <cstdint>
#include <optional>
#include <string>

namespace tt::app {

struct WindowLyricStyle {
  std::wstring font_family;
  int font_size = 14;
  int align = 1;       // 0=左, 1=中, 2=右
  int fade_mode = 1;   // 0=无, 1=1/16, 2=1/8, 3=1/4
  int line_space = 6;
  bool fade_current = true;
  bool karaoke = true;
  bool transparent = false;
  bool horizontal = false;
  std::uint32_t color_text = 0xFF80A6D5;
  std::uint32_t color_hilight = 0xFFFFFFFF;
  std::uint32_t color_bg = 0xFF1F314B;
};

class LyricView {
public:
  LyricView() = default;

  void invalidateFormatCache();

  bool isDragging() const { return dragging; }
  void beginDrag(int logical_x, int logical_y);
  void updateDrag(int logical_x, int logical_y);
  std::optional<std::int64_t> endDrag();
  void cancelDrag();

  void draw(
      ID2D1RenderTarget* rt,
      IDWriteFactory3* dwrite,
      tt::core::RectI const& bounds,
      tt::lyrics::Lyrics const* lyrics,
      std::wstring const& fallback_text,
      std::int64_t pos_us,
      std::int64_t advance_us,
      WindowLyricStyle const& style);

private:
  void ensureTextFormat(IDWriteFactory3* dwrite, std::wstring const& family_csv, float px_size);

  tt::win::ComPtr<IDWriteTextFormat> text_fmt;
  std::wstring cached_font;
  float cached_px = 0.0f;

  bool dragging = false;
  int drag_start_x = 0;
  int drag_start_y = 0;
  int drag_offset_x = 0;
  int drag_offset_y = 0;
  double drag_base_row = 0.0;
  double drag_base_x = 0.0;
  std::int64_t drag_target_us = 0;
  float last_row_h = 24.0f;
  size_t last_line_count = 0;
};

} // namespace tt::app
