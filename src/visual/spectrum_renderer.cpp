#include "visual/spectrum_renderer.hpp"

#include "win/com_ptr.hpp"

#include <algorithm>
#include <array>

namespace tt::visual {
namespace detail {

D2D1_COLOR_F argbToColorF(std::uint32_t argb) {
  float const r = static_cast<float>((argb >> 16) & 0xFFU) / 255.0f;
  float const g = static_cast<float>((argb >> 8) & 0xFFU) / 255.0f;
  float const b = static_cast<float>(argb & 0xFFU) / 255.0f;
  return D2D1::ColorF(r, g, b, 1.0f);
}

} // namespace detail

void drawSpectrumBars(
    ID2D1RenderTarget* rt,
    D2D1_RECT_F const& rect,
    tt::skin::VisualColors const& colors,
    std::vector<float> const& bins,
    std::vector<float> const& peaks,
    bool peak_hold,
    float bar_gap_px) {
  if (!rt || bins.empty())
    return;

  float const width = rect.right - rect.left;
  float const height = rect.bottom - rect.top;
  if (width <= 1.0f || height <= 1.0f)
    return;

  std::array<D2D1_GRADIENT_STOP, 3> stops{{
      {0.0f, detail::argbToColorF(colors.spectrum_btm)},
      {0.5f, detail::argbToColorF(colors.spectrum_mid)},
      {1.0f, detail::argbToColorF(colors.spectrum_top)},
  }};
  tt::win::ComPtr<ID2D1GradientStopCollection> stop_collection;
  HRESULT hr = rt->CreateGradientStopCollection(
      stops.data(),
      static_cast<UINT32>(stops.size()),
      D2D1_GAMMA_2_2,
      D2D1_EXTEND_MODE_CLAMP,
      &stop_collection);
  if (FAILED(hr) || !stop_collection)
    return;

  tt::win::ComPtr<ID2D1LinearGradientBrush> bar_brush;
  hr = rt->CreateLinearGradientBrush(
      D2D1::LinearGradientBrushProperties(
          D2D1::Point2F(rect.left, rect.bottom),
          D2D1::Point2F(rect.left, rect.top)),
      stop_collection.Get(),
      &bar_brush);
  if (FAILED(hr) || !bar_brush)
    return;

  tt::win::ComPtr<ID2D1SolidColorBrush> peak_brush;
  if (peak_hold)
    rt->CreateSolidColorBrush(detail::argbToColorF(colors.spectrum_peak), &peak_brush);

  int const count = static_cast<int>(bins.size());
  float const step = width / static_cast<float>(count);
  float const gap = (bar_gap_px > 0.0f && step > bar_gap_px + 1.0f) ? bar_gap_px : 0.0f;
  float const peak_h = std::clamp(height * 0.015f, 1.5f, 4.0f);

  D2D1_ANTIALIAS_MODE const prev_aa = rt->GetAntialiasMode();
  if (gap <= 0.0f)
    rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
  rt->PushAxisAlignedClip(rect, D2D1_ANTIALIAS_MODE_ALIASED);

  for (int i = 0; i < count; ++i) {
    float x0 = rect.left + step * static_cast<float>(i);
    float x1 = rect.left + step * static_cast<float>(i + 1);
    if (gap > 0.0f) {
      x0 += gap * 0.5f;
      x1 = std::max(x0 + 1.0f, x1 - gap * 0.5f);
    }

    float const v = std::clamp(bins[static_cast<size_t>(i)], 0.0f, 1.0f);
    float const bh = height * v;
    if (bh > 0.5f) {
      D2D1_RECT_F const bar_rect = D2D1::RectF(x0, rect.bottom - bh, x1, rect.bottom);
      rt->FillRectangle(bar_rect, bar_brush.Get());
    }

    if (peak_hold && peak_brush && static_cast<size_t>(i) < peaks.size()) {
      float const pv = std::clamp(peaks[static_cast<size_t>(i)], 0.0f, 1.0f);
      if (pv > 0.005f) {
        float const py_top = std::max(rect.top, rect.bottom - height * pv - peak_h);
        float const py_btm = std::min(rect.bottom, py_top + peak_h);
        if (py_btm > py_top)
          rt->FillRectangle(D2D1::RectF(x0, py_top, x1, py_btm), peak_brush.Get());
      }
    }
  }

  rt->PopAxisAlignedClip();
  if (gap <= 0.0f)
    rt->SetAntialiasMode(prev_aa);
}

} // namespace tt::visual
