#pragma once

#include "skin/skin_model.hpp"

#include <d2d1_1.h>

#include <vector>

namespace tt::visual {

void drawSpectrumBars(
    ID2D1RenderTarget* rt,
    D2D1_RECT_F const& rect,
    tt::skin::VisualColors const& colors,
    std::vector<float> const& bins,
    std::vector<float> const& peaks,
    bool peak_hold,
    float bar_gap_px = 1.0f);

} // namespace tt::visual
