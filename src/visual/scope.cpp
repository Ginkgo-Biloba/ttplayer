#include "visual/scope.hpp"

#include <algorithm>
#include <cmath>

namespace tt::visual {
namespace detail {

D2D1_COLOR_F argbToScopeColor(std::uint32_t argb) {
  float const r = static_cast<float>((argb >> 16) & 0xFFU) / 255.0f;
  float const g = static_cast<float>((argb >> 8) & 0xFFU) / 255.0f;
  float const b = static_cast<float>(argb & 0xFFU) / 255.0f;
  return D2D1::ColorF(r, g, b, 1.0f);
}

} // namespace detail

void ScopeRenderer::reset() {
  rt_a.Reset();
  rt_b.Reset();
  bound_rt = nullptr;
  target_w = 0;
  target_h = 0;
  ping_pong = false;
}

bool ScopeRenderer::ensureTargets(ID2D1RenderTarget* rt, int width_px, int height_px) {
  if (!rt || width_px <= 0 || height_px <= 0)
    return false;

  if (bound_rt == rt && target_w == width_px && target_h == height_px && rt_a && rt_b)
    return true;

  reset();
  D2D1_SIZE_F const sz = D2D1::SizeF(static_cast<float>(width_px), static_cast<float>(height_px));
  if (FAILED(rt->CreateCompatibleRenderTarget(sz, &rt_a)) || !rt_a)
    return false;
  if (FAILED(rt->CreateCompatibleRenderTarget(sz, &rt_b)) || !rt_b) {
    rt_a.Reset();
    return false;
  }

  rt_a->BeginDraw();
  rt_a->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
  rt_a->EndDraw();

  rt_b->BeginDraw();
  rt_b->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
  rt_b->EndDraw();

  bound_rt = rt;
  target_w = width_px;
  target_h = height_px;
  ping_pong = false;
  return true;
}

void ScopeRenderer::draw(
    ID2D1RenderTarget* rt,
    D2D1_RECT_F const& rect,
    tt::skin::VisualColors const& colors,
    std::vector<float> const& samples,
    float dt_sec,
    bool is_paused,
    float line_width,
    bool allow_resize) {
  if (!rt)
    return;

  float const rw = rect.right - rect.left;
  float const rh = rect.bottom - rect.top;
  if (rw <= 1.0f || rh <= 1.0f)
    return;

  int pw = std::max(2, static_cast<int>(std::roundf(rw)));
  int ph = std::max(2, static_cast<int>(std::roundf(rh)));
  if (!allow_resize && bound_rt == rt && rt_a && rt_b && target_w > 0 && target_h > 0) {
    pw = target_w;
    ph = target_h;
  }
  if (!ensureTargets(rt, pw, ph))
    return;

  ID2D1BitmapRenderTarget* prev_rt = ping_pong ? rt_b.Get() : rt_a.Get();
  ID2D1BitmapRenderTarget* cur_rt = ping_pong ? rt_a.Get() : rt_b.Get();

  if (is_paused) {
    tt::win::ComPtr<ID2D1Bitmap> frozen_bmp;
    if (SUCCEEDED(prev_rt->GetBitmap(&frozen_bmp)) && frozen_bmp) {
      rt->DrawBitmap(frozen_bmp.Get(), rect, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    }
    return;
  }

  cur_rt->BeginDraw();
  cur_rt->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));

  if (colors.scope_fade != tt::skin::ScopeFadeMode::Off) {
    tt::win::ComPtr<ID2D1Bitmap> prev_bmp;
    if (SUCCEEDED(prev_rt->GetBitmap(&prev_bmp)) && prev_bmp) {
      float per_sec_decay = 0.5f; // 1 秒后保留 60% 亮度
      if (colors.scope_fade == tt::skin::ScopeFadeMode::Slow)
        per_sec_decay = 0.8f;
      else if (colors.scope_fade == tt::skin::ScopeFadeMode::Fast)
        per_sec_decay = 0.2f;
      float const dt = std::clamp(dt_sec, 0.001f, 0.10f);
      float const decay = std::pow(per_sec_decay, dt);

      D2D1_RECT_F const dst_full = D2D1::RectF(0.0f, 0.0f, static_cast<float>(pw), static_cast<float>(ph));
      // Slight radial spread + center persistence for BlurScope glow trail
      float const spread = std::clamp(static_cast<float>(ph) * 0.05f, 0.8f, 2.2f);
      D2D1_RECT_F const dst_glow = D2D1::RectF(-spread, -spread, static_cast<float>(pw) + spread, static_cast<float>(ph) + spread);
      cur_rt->DrawBitmap(prev_bmp.Get(), dst_glow, decay * 0.45f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
      cur_rt->DrawBitmap(prev_bmp.Get(), dst_full, decay * 0.55f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    }
  }

  if (!samples.empty()) {
    tt::win::ComPtr<ID2D1SolidColorBrush> wave_brush;
    cur_rt->CreateSolidColorBrush(detail::argbToScopeColor(colors.blur_scope), &wave_brush);
    if (wave_brush) {
      float const w = static_cast<float>(pw);
      float const h = static_cast<float>(ph);
      float const mid_y = h * 0.5f;
      float const amp = h * 0.46f;
      float const stroke_w = std::clamp(line_width, 0.5f, 32.0f);

      size_t const n = samples.size();
      if (n == 1) {
        float const y = std::clamp(mid_y - samples[0] * amp, 0.5f, h - 0.5f);
        cur_rt->DrawLine(D2D1::Point2F(0.0f, y), D2D1::Point2F(w, y), wave_brush.Get(), stroke_w);
      } else {
        float const step_x = w / static_cast<float>(n - 1);
        D2D1_POINT_2F prev_pt = D2D1::Point2F(
            0.0f,
            std::clamp(mid_y - std::clamp(samples[0], -1.0f, 1.0f) * amp, 0.5f, h - 0.5f));
        for (size_t i = 1; i < n; ++i) {
          D2D1_POINT_2F const cur_pt = D2D1::Point2F(
              step_x * static_cast<float>(i),
              std::clamp(mid_y - std::clamp(samples[i], -1.0f, 1.0f) * amp, 0.5f, h - 0.5f));
          cur_rt->DrawLine(prev_pt, cur_pt, wave_brush.Get(), stroke_w);
          prev_pt = cur_pt;
        }
      }
    }
  }

  if (SUCCEEDED(cur_rt->EndDraw())) {
    ping_pong = !ping_pong;
    tt::win::ComPtr<ID2D1Bitmap> cur_bmp;
    if (SUCCEEDED(cur_rt->GetBitmap(&cur_bmp)) && cur_bmp) {
      rt->DrawBitmap(cur_bmp.Get(), rect, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    }
  }
}

} // namespace tt::visual
