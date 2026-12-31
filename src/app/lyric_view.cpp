#include "app/lyric_view.hpp"

#include "core/fonts.hpp"

#include <algorithm>
#include <cmath>
#include <cwchar>

namespace tt::app {

namespace detail {

D2D1_COLOR_F lyricArgbColor(std::uint32_t argb, float alpha_mul)
{
  float const a = (static_cast<float>((argb >> 24) & 0xFFU) / 255.0f) * alpha_mul;
  float const r = static_cast<float>((argb >> 16) & 0xFFU) / 255.0f;
  float const g = static_cast<float>((argb >> 8) & 0xFFU) / 255.0f;
  float const b = static_cast<float>(argb & 0xFFU) / 255.0f;
  return D2D1::ColorF(r, g, b, a);
}

std::uint32_t lyricBlendArgb(std::uint32_t a, std::uint32_t b, float t)
{
  t = std::clamp(t, 0.0f, 1.0f);
  auto lerpCh = [t](std::uint32_t ca, std::uint32_t cb) -> std::uint32_t {
    return static_cast<std::uint32_t>(std::lround(static_cast<float>(ca) + (static_cast<float>(cb) - static_cast<float>(ca)) * t));
  };
  return (lerpCh((a >> 24) & 0xFFU, (b >> 24) & 0xFFU) << 24) |
         (lerpCh((a >> 16) & 0xFFU, (b >> 16) & 0xFFU) << 16) |
         (lerpCh((a >> 8) & 0xFFU, (b >> 8) & 0xFFU) << 8) |
         lerpCh(a & 0xFFU, b & 0xFFU);
}

} // namespace detail

void LyricView::invalidateFormatCache()
{
  text_fmt.Reset();
  cached_font.clear();
  cached_px = 0.0f;
}

void LyricView::beginDrag(int logical_y)
{
  if (last_line_count == 0)
    return;
  dragging = true;
  drag_start_y = logical_y;
  drag_offset_y = 0;
}

void LyricView::updateDrag(int logical_y)
{
  if (!dragging)
    return;
  drag_offset_y = logical_y - drag_start_y;
}

std::optional<std::int64_t> LyricView::endDrag()
{
  if (!dragging)
    return std::nullopt;
  dragging = false;
  drag_offset_y = 0;
  if (last_line_count == 0)
    return std::nullopt;
  return drag_target_us;
}

void LyricView::cancelDrag()
{
  dragging = false;
  drag_offset_y = 0;
}

void LyricView::ensureTextFormat(IDWriteFactory3* dwrite, std::wstring const& family_csv, float px_size)
{
  if (!dwrite)
    return;
  if (text_fmt && cached_font == family_csv && std::fabs(cached_px - px_size) < 0.25f)
    return;

  text_fmt.Reset();
  cached_font = family_csv;
  cached_px = px_size;

  std::vector<std::wstring> const user_fonts = tt::core::parseFontFamilyList(family_csv);
  wchar_t const* primary_font = user_fonts.empty() ? tt::core::kDefaultFontChain[0] : user_fonts[0].c_str();

  if (FAILED(dwrite->CreateTextFormat(
          primary_font,
          nullptr,
          DWRITE_FONT_WEIGHT_NORMAL,
          DWRITE_FONT_STYLE_NORMAL,
          DWRITE_FONT_STRETCH_NORMAL,
          std::max(8.0f, px_size),
          L"zh-CN",
          text_fmt.GetAddressOf())) ||
      !text_fmt)
  {
    return;
  }

  text_fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
  text_fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);

  tt::win::ComPtr<IDWriteFontFallbackBuilder> fb_builder;
  if (SUCCEEDED(dwrite->CreateFontFallbackBuilder(fb_builder.GetAddressOf())) && fb_builder)
  {
    DWRITE_UNICODE_RANGE const kAllRange{0x0000, 0x10FFFF};
    if (user_fonts.size() > 1)
    {
      std::vector<wchar_t const*> extra;
      extra.reserve(user_fonts.size() - 1);
      for (size_t i = 1; i < user_fonts.size(); ++i)
        extra.push_back(user_fonts[i].c_str());
      fb_builder->AddMapping(&kAllRange, 1, extra.data(), static_cast<UINT32>(extra.size()));
    }
    fb_builder->AddMapping(
        &kAllRange, 1,
        const_cast<wchar_t const**>(tt::core::kDefaultFontChain),
        static_cast<UINT32>(tt::core::kDefaultFontChainCount));
    tt::win::ComPtr<IDWriteFontFallback> sys_fb;
    if (SUCCEEDED(dwrite->GetSystemFontFallback(sys_fb.GetAddressOf())) && sys_fb)
      fb_builder->AddMappings(sys_fb.Get());
    tt::win::ComPtr<IDWriteFontFallback> fb;
    tt::win::ComPtr<IDWriteTextFormat1> fmt1;
    if (SUCCEEDED(fb_builder->CreateFontFallback(fb.GetAddressOf())) && fb &&
        SUCCEEDED(text_fmt->QueryInterface(IID_PPV_ARGS(fmt1.GetAddressOf()))) && fmt1)
    {
      fmt1->SetFontFallback(fb.Get());
    }
  }
}

void LyricView::draw(
    ID2D1RenderTarget* rt,
    IDWriteFactory3* dwrite,
    tt::core::RectI const& bounds,
    tt::lyrics::Lyrics const* lyrics,
    std::wstring const& fallback_text,
    std::int64_t pos_us,
    std::int64_t advance_us,
    WindowLyricStyle const& style)
{
  if (!rt || !dwrite || bounds.width <= 2 || bounds.height <= 2)
    return;

  D2D1_RECT_F const tr = D2D1::RectF(
      static_cast<float>(bounds.left()),
      static_cast<float>(bounds.top()),
      static_cast<float>(bounds.right()),
      static_cast<float>(bounds.bottom()));
  float const tw = tr.right - tr.left;
  float const th = tr.bottom - tr.top;

  last_line_count = lyrics ? lyrics->lines.size() : 0;

  if (!style.transparent)
  {
    tt::win::ComPtr<ID2D1SolidColorBrush> bg_br;
    rt->CreateSolidColorBrush(detail::lyricArgbColor(style.color_bg, 1.0f), bg_br.GetAddressOf());
    if (bg_br)
      rt->FillRectangle(tr, bg_br.Get());
  }
  else
  {
    // Invisible 1/255 alpha keeps transparent lyric area hit-testable for drag-seek & right-click
    tt::win::ComPtr<ID2D1SolidColorBrush> hit_br;
    rt->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, 1.0f / 255.0f), hit_br.GetAddressOf());
    if (hit_br)
      rt->FillRectangle(tr, hit_br.Get());
  }

  float const base_px = static_cast<float>(std::clamp(style.font_size, 8, 48));
  ensureTextFormat(dwrite, style.font_family, base_px);
  if (!text_fmt)
    return;

  DWRITE_TEXT_ALIGNMENT const dalign =
      (style.align == 0) ? DWRITE_TEXT_ALIGNMENT_LEADING
                         : ((style.align == 2) ? DWRITE_TEXT_ALIGNMENT_TRAILING : DWRITE_TEXT_ALIGNMENT_CENTER);
  text_fmt->SetTextAlignment(dalign);

  float const pad_x = std::max(6.0f, tw * 0.04f);
  float const usable_w = std::max(8.0f, tw - pad_x * 2.0f);
  float const row_h = std::max(14.0f, base_px * 1.38f + static_cast<float>(std::clamp(style.line_space, 0, 32)));
  last_row_h = row_h;
  float const center_y = tr.top + th * 0.5f;

  float fade_frac = 0.0f;
  if (style.fade_mode == 1) fade_frac = 1.0f / 16.0f;
  else if (style.fade_mode == 2) fade_frac = 1.0f / 8.0f;
  else if (style.fade_mode == 3) fade_frac = 1.0f / 4.0f;

  rt->PushAxisAlignedClip(tr, D2D1_ANTIALIAS_MODE_ALIASED);

  bool pushed_fade_layer = false;
  if (fade_frac > 0.001f && th > 8.0f)
  {
    D2D1_GRADIENT_STOP stops[4]{
        {0.0f, D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f)},
        {fade_frac, D2D1::ColorF(0.0f, 0.0f, 0.0f, 1.0f)},
        {1.0f - fade_frac, D2D1::ColorF(0.0f, 0.0f, 0.0f, 1.0f)},
        {1.0f, D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f)},
    };
    tt::win::ComPtr<ID2D1GradientStopCollection> stop_col;
    if (SUCCEEDED(rt->CreateGradientStopCollection(stops, 4, stop_col.GetAddressOf())) && stop_col)
    {
      tt::win::ComPtr<ID2D1LinearGradientBrush> mask_brush;
      if (SUCCEEDED(rt->CreateLinearGradientBrush(
              D2D1::LinearGradientBrushProperties(
                  D2D1::Point2F(tr.left, tr.top),
                  D2D1::Point2F(tr.left, tr.bottom)),
              stop_col.Get(),
              mask_brush.GetAddressOf())) &&
          mask_brush)
      {
        D2D1_LAYER_PARAMETERS lp = D2D1::LayerParameters(
            tr,
            nullptr,
            D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
            D2D1::IdentityMatrix(),
            1.0f,
            mask_brush.Get());
        rt->PushLayer(lp, nullptr);
        pushed_fade_layer = true;
      }
    }
  }

  auto drawSingleLine = [&](std::wstring const& text, float y_top, std::uint32_t col_base, bool do_karaoke, float prog) {
    if (text.empty())
      return;
    tt::win::ComPtr<IDWriteTextLayout> tl;
    if (FAILED(dwrite->CreateTextLayout(
            text.c_str(),
            static_cast<UINT32>(text.size()),
            text_fmt.Get(),
            usable_w,
            row_h,
            tl.GetAddressOf())) ||
        !tl)
    {
      return;
    }

    DWRITE_TEXT_METRICS tm{};
    tl->GetMetrics(&tm);
    float const draw_x = tr.left + pad_x;
    tt::win::ComPtr<ID2D1SolidColorBrush> base_br;
    rt->CreateSolidColorBrush(detail::lyricArgbColor(col_base, 1.0f), base_br.GetAddressOf());
    if (base_br)
      rt->DrawTextLayout(D2D1::Point2F(draw_x, y_top), tl.Get(), base_br.Get());

    if (do_karaoke && prog > 0.001f)
    {
      float const text_w = std::max(1.0f, tm.widthIncludingTrailingWhitespace);
      float line_left = draw_x;
      if (style.align == 1) line_left = draw_x + (usable_w - text_w) * 0.5f;
      else if (style.align == 2) line_left = draw_x + (usable_w - text_w);
      float const played_w = text_w * std::clamp(prog, 0.0f, 1.0f);
      if (played_w > 0.5f)
      {
        D2D1_RECT_F const clip_rc = D2D1::RectF(line_left, y_top, line_left + played_w, y_top + row_h);
        tt::win::ComPtr<ID2D1SolidColorBrush> hi_br;
        rt->CreateSolidColorBrush(detail::lyricArgbColor(style.color_hilight, 1.0f), hi_br.GetAddressOf());
        if (hi_br)
        {
          rt->PushAxisAlignedClip(clip_rc, D2D1_ANTIALIAS_MODE_ALIASED);
          rt->DrawTextLayout(D2D1::Point2F(draw_x, y_top), tl.Get(), hi_br.Get());
          rt->PopAxisAlignedClip();
        }
      }
    }
  };

  if (!lyrics || lyrics->empty())
  {
    if (!fallback_text.empty())
      drawSingleLine(fallback_text, center_y - row_h * 0.5f, style.color_text, false, 0.0f);
  }
  else
  {
    auto const& lines = lyrics->lines;
    std::optional<size_t> const cur_opt = lyrics->lineAt(pos_us, advance_us);

    double scroll_row = 0.0;
    double cur_prog = 0.0;
    std::optional<size_t> display_cur = cur_opt;
    if (dragging && row_h > 1.0f && !lines.empty())
    {
      double const dragged = drag_base_row - static_cast<double>(drag_offset_y) / static_cast<double>(row_h);
      scroll_row = std::clamp(dragged, 0.0, static_cast<double>(lines.size() - 1));
      size_t const idx = static_cast<size_t>(std::floor(scroll_row));
      double const frac = scroll_row - static_cast<double>(idx);
      display_cur = static_cast<size_t>(std::llround(scroll_row));
      std::int64_t const start_us = lines[idx].time_us;
      std::int64_t const end_us = lyrics->lineEndUs(idx);
      std::int64_t const query_us = start_us + static_cast<std::int64_t>(std::llround(frac * static_cast<double>(std::max<std::int64_t>(0, end_us - start_us))));
      drag_target_us = std::max<std::int64_t>(0, query_us - lyrics->offset_us - advance_us);
    }
    else if (cur_opt.has_value())
    {
      cur_prog = lyrics->lineProgress(*cur_opt, pos_us, advance_us);
      scroll_row = static_cast<double>(*cur_opt) + cur_prog;
      drag_base_row = scroll_row;
    }
    else
    {
      drag_base_row = 0.0;
    }

    float const base_y = center_y - static_cast<float>(scroll_row) * row_h - row_h * 0.5f;
    int const first_vis = std::max(0, static_cast<int>(std::floor((tr.top - row_h - base_y) / row_h)));
    int const last_vis = std::min(static_cast<int>(lines.size()) - 1, static_cast<int>(std::ceil((tr.bottom + row_h - base_y) / row_h)));
    std::int64_t const query_us = pos_us + lyrics->offset_us + advance_us;
    constexpr std::int64_t kFadeCurrentUs = 500000LL;

    for (int i = first_vis; i <= last_vis; ++i)
    {
      float const y_top = base_y + static_cast<float>(i) * row_h;
      bool const is_cur = display_cur.has_value() && static_cast<size_t>(i) == *display_cur;

      std::uint32_t col = style.color_text;
      bool do_karaoke = false;
      float prog = 0.0f;

      if (dragging)
      {
        col = is_cur ? style.color_hilight : style.color_text;
      }
      else if (is_cur)
      {
        if (style.karaoke)
        {
          col = style.color_text;
          do_karaoke = true;
          prog = static_cast<float>(cur_prog);
        }
        else if (style.fade_current)
        {
          std::int64_t const elapsed = std::max<std::int64_t>(0, query_us - lines[static_cast<size_t>(i)].time_us);
          float const blend = std::clamp(static_cast<float>(elapsed) / static_cast<float>(kFadeCurrentUs), 0.0f, 1.0f);
          col = detail::lyricBlendArgb(style.color_text, style.color_hilight, blend);
        }
        else
        {
          col = style.color_hilight;
        }
      }
      else if (style.fade_current && cur_opt.has_value() && static_cast<size_t>(i) + 1 == *cur_opt)
      {
        std::int64_t const elapsed = std::max<std::int64_t>(0, query_us - lines[*cur_opt].time_us);
        if (elapsed < kFadeCurrentUs)
        {
          float const blend = 1.0f - static_cast<float>(elapsed) / static_cast<float>(kFadeCurrentUs);
          col = detail::lyricBlendArgb(style.color_text, style.color_hilight, blend);
        }
      }

      drawSingleLine(lines[static_cast<size_t>(i)].text, y_top, col, do_karaoke, prog);
    }
  }

  if (pushed_fade_layer)
    rt->PopLayer();

  // Draw drag-seek guide line & M:SS label using the same font as lyrics and the same color as the line
  if (dragging && lyrics && !lyrics->empty())
  {
    tt::win::ComPtr<ID2D1SolidColorBrush> guide_br;
    rt->CreateSolidColorBrush(detail::lyricArgbColor(style.color_hilight, 0.85f), guide_br.GetAddressOf());
    if (guide_br)
    {
      float const y_line = std::floor(center_y) + 0.5f;
      float const x_l = tr.left + 8.0f;
      float const x_r = tr.right - 8.0f;
      rt->DrawLine(
          D2D1::Point2F(x_l, y_line),
          D2D1::Point2F(x_r, y_line),
          guide_br.Get(),
          1.0f);
      int const total_sec = static_cast<int>(std::max<std::int64_t>(0, drag_target_us) / 1000000LL);
      wchar_t ts_buf[32]{};
      swprintf_s(ts_buf, L"%d:%02d", total_sec / 60, total_sec % 60);
      std::wstring const ts(ts_buf);
      float const box_w = std::max(16.0f, x_r - x_l);
      tt::win::ComPtr<IDWriteTextLayout> ts_tl;
      if (text_fmt &&
          SUCCEEDED(dwrite->CreateTextLayout(
              ts.c_str(),
              static_cast<UINT32>(ts.size()),
              text_fmt.Get(),
              box_w,
              std::max(16.0f, row_h * 1.5f),
              ts_tl.GetAddressOf())) &&
          ts_tl)
      {
        ts_tl->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        ts_tl->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
        ts_tl->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
        rt->DrawTextLayout(D2D1::Point2F(x_l, y_line + 2.0f), ts_tl.Get(), guide_br.Get());
      }
    }
  }

  rt->PopAxisAlignedClip();
}

} // namespace tt::app
