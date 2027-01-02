#pragma once

#include "skin/skin_model.hpp"
#include "win/com_ptr.hpp"

#include <d2d1_1.h>

#include <vector>

namespace tt::visual {

class ScopeRenderer {
public:
  void reset();
  bool hasTargets() const { return rt_a != nullptr && rt_b != nullptr && target_w > 0 && target_h > 0; }

  void draw(
      ID2D1RenderTarget* rt,
      D2D1_RECT_F const& rect,
      tt::skin::VisualColors const& colors,
      std::vector<float> const& samples,
      float dt_sec,
      bool is_paused,
      float line_width = 1.5f,
      bool allow_resize = true);

private:
  bool ensureTargets(ID2D1RenderTarget* rt, int width_px, int height_px);

  ID2D1RenderTarget* bound_rt = nullptr;
  int target_w = 0;
  int target_h = 0;
  tt::win::ComPtr<ID2D1BitmapRenderTarget> rt_a;
  tt::win::ComPtr<ID2D1BitmapRenderTarget> rt_b;
  bool ping_pong = false;
};

} // namespace tt::visual
