#include "render/skin_renderer.hpp"

#include <algorithm>
#include <cmath>

namespace tt::render {

namespace detail {

static D2D1_RECT_F toD2DRect(tt::core::RectI const& r) {
  return D2D1::RectF(
      static_cast<float>(r.left()),
      static_cast<float>(r.top()),
      static_cast<float>(r.right()),
      static_cast<float>(r.bottom()));
}

static D2D1_COLOR_F argbToD2DColor(std::uint32_t argb, float alpha_override = -1.0f) {
  float const a = alpha_override >= 0.0f ? alpha_override : static_cast<float>((argb >> 24) & 0xFFU) / 255.0f;
  float const r = static_cast<float>((argb >> 16) & 0xFFU) / 255.0f;
  float const g = static_cast<float>((argb >> 8) & 0xFFU) / 255.0f;
  float const b = static_cast<float>(argb & 0xFFU) / 255.0f;
  return D2D1::ColorF(r, g, b, a);
}

static tt::core::RectI anchorControlBounds(
    tt::skin::SkinControl const& ctrl,
    tt::core::SizeI const& bg_sz,
    tt::core::SizeI const& win_sz) {
  tt::core::RectI r = ctrl.bounds;
  if (bg_sz.width <= 0 || bg_sz.height <= 0)
    return r;

  int const dw = win_sz.width - bg_sz.width;
  int const dh = win_sz.height - bg_sz.height;
  if (dw == 0 && dh == 0)
    return r;

  bool const has_left = ctrl.align.find(L"left") != std::wstring::npos;
  bool const has_right = ctrl.align.find(L"right") != std::wstring::npos;
  bool const has_top = ctrl.align.find(L"top") != std::wstring::npos;
  bool const has_bottom = ctrl.align.find(L"bottom") != std::wstring::npos;

  if (ctrl.type == tt::skin::SkinControlType::PlaylistArea ||
      ctrl.type == tt::skin::SkinControlType::LyricArea) {
    r.width = std::max(0, r.width + dw);
    r.height = std::max(0, r.height + dh);
    return r;
  }

  if (has_right && has_left)
    r.width = std::max(0, r.width + dw);
  else if (has_right)
    r.x += dw;

  if (has_bottom && has_top)
    r.height = std::max(0, r.height + dh);
  else if (has_bottom)
    r.y += dh;

  return r;
}

static void drawSlicedButton(
    ID2D1RenderTarget* rt,
    ID2D1Bitmap* bmp,
    tt::core::RectI const& dst,
    tt::core::ControlState state) {
  if (!bmp || dst.empty())
    return;

  D2D1_SIZE_F const sz = bmp->GetSize();
  if (sz.width <= 0.0f || sz.height <= 0.0f)
    return;

  // TTPlayer button strips are fixed 4-state (Normal, Hover, Pressed, Disabled)
  // unless it is a single-frame image matching the control width.
  int const frames = (dst.width > 0 && sz.width >= static_cast<float>(dst.width) * 3.5f) ? 4 : 1;

  int frame_idx = 0;
  if (frames == 4) {
    switch (state) {
      case tt::core::ControlState::Normal:
        frame_idx = 0;
        break;
      case tt::core::ControlState::Hover:
        frame_idx = 1;
        break;
      case tt::core::ControlState::Pressed:
        frame_idx = 2;
        break;
      case tt::core::ControlState::Disabled:
        frame_idx = 3;
        break;
    }
  }

  float const fw = sz.width / static_cast<float>(frames);
  D2D1_RECT_F const src = D2D1::RectF(
      fw * static_cast<float>(frame_idx),
      0.0f,
      fw * static_cast<float>(frame_idx + 1),
      sz.height);
  D2D1_RECT_F target_rect = toD2DRect(dst);
  if (frames == 1 && sz.height > static_cast<float>(dst.height)) {
    target_rect.right = target_rect.left + fw;
    target_rect.bottom = target_rect.top + sz.height;
  }
  rt->DrawBitmap(bmp, target_rect, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, &src);
}

static void drawLedTime(
    ID2D1RenderTarget* rt,
    ID2D1Bitmap* bmp,
    tt::core::RectI const& dst,
    std::wstring_view text,
    std::wstring_view align) {
  if (!bmp || dst.empty() || text.empty())
    return;

  D2D1_SIZE_F const sz = bmp->GetSize();
  // Original number.bmp always has 12 glyphs: '0'..'9', ':', '-'
  int constexpr glyph_count = 12;
  float const gw = sz.width / static_cast<float>(glyph_count);
  float const gh = sz.height;
  float const total_w = gw * static_cast<float>(text.size());

  float start_x = static_cast<float>(dst.x);
  if (align == L"right")
    start_x = static_cast<float>(dst.right()) - total_w;
  else if (align == L"center")
    start_x = static_cast<float>(dst.x) + (static_cast<float>(dst.width) - total_w) * 0.5f;

  float const start_y = static_cast<float>(dst.y) + (static_cast<float>(dst.height) - gh) * 0.5f;
  for (size_t i = 0; i < text.size(); ++i) {
    wchar_t const ch = text[i];
    int idx = -1;
    if (ch >= L'0' && ch <= L'9')
      idx = ch - L'0';
    else if (ch == L':')
      idx = 10;
    else if (ch == L'-')
      idx = 11;

    if (idx < 0 || idx >= glyph_count)
      continue;

    D2D1_RECT_F const src = D2D1::RectF(gw * static_cast<float>(idx), 0.0f, gw * static_cast<float>(idx + 1), gh);
    D2D1_RECT_F const drect = D2D1::RectF(
        start_x + gw * static_cast<float>(i),
        start_y,
        start_x + gw * static_cast<float>(i + 1),
        start_y + gh);
    rt->DrawBitmap(bmp, drect, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, &src);
  }
}

static wchar_t const* sampleTextForTag(std::wstring_view tag, SampleTextMode mode) {
  if (tag == L"stereo")
    return L"Stereo";
  if (tag == L"status")
    return L"Playing";
  if (tag == L"title")
    return L"TTPlayer";

  switch (mode) {
    case SampleTextMode::Normal:
      return L"\u7B2C\u4E00\u9996 - \u6B4C\u624B";
    case SampleTextMode::LongTitle:
      return L"\u8D85\u957F\u6807\u9898\u6D4B\u8BD5\uFF1A\u5343\u5343\u9759\u542C\u9AD8\u5206\u5C4F\u6392\u7248\u4E0E\u7701\u7565\u53F7\u622A\u65AD\u6F14\u793A (320kbps MP3)";
    case SampleTextMode::CjkMixed:
      return L"\u5343\u5343\u9759\u807D / \u3042\u3044\u3046\u3048\u304A / \uD55C\uAE00 / English Mix";
  }
  return L"TTPlayer";
}

} // namespace detail

void SkinBitmapSet::clear() {
  entries.clear();
}

void SkinBitmapSet::loadFromModel(tt::skin::SkinModel const& model) {
  entries.clear();
  for (auto const& kv : model.images) {
    tt::win::DecodedBitmap decoded;
    if (tt::win::decodeImageFromMemory(
            kv.second.bytes,
            model.metadata.transparent_color,
            true,
            decoded)) {
      Entry entry;
      entry.decoded = std::move(decoded);
      entries.emplace(kv.first, std::move(entry));
    }
  }
}

ID2D1Bitmap* SkinBitmapSet::getBitmap(ID2D1RenderTarget* rt, std::wstring const& name) {
  if (!rt || name.empty())
    return nullptr;
  auto it = entries.find(name);
  if (it == entries.end())
    return nullptr;

  Entry& entry = it->second;
  if (entry.d2d_bitmap && entry.owner_rt == rt)
    return entry.d2d_bitmap.Get();

  entry.d2d_bitmap.Reset();
  entry.owner_rt = rt;

  D2D1_BITMAP_PROPERTIES const props = D2D1::BitmapProperties(
      D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
      96.0f,
      96.0f);

  HRESULT const hr = rt->CreateBitmap(
      D2D1::SizeU(static_cast<UINT32>(entry.decoded.width), static_cast<UINT32>(entry.decoded.height)),
      entry.decoded.pixels.data(),
      static_cast<UINT32>(entry.decoded.stride),
      &props,
      &entry.d2d_bitmap);
  if (FAILED(hr))
    return nullptr;

  return entry.d2d_bitmap.Get();
}

tt::core::SizeI SkinBitmapSet::getImageSize(std::wstring const& name) const {
  auto const it = entries.find(name);
  if (it == entries.end())
    return {};
  return {it->second.decoded.width, it->second.decoded.height};
}

tt::core::SizeI SkinRenderer::resolveDesignSize(
    tt::skin::SkinWindow const& win,
    SkinBitmapSet const& bitmaps) {
  if (win.bounds.width > 0 && win.bounds.height > 0)
    return {win.bounds.width, win.bounds.height};
  tt::core::SizeI const bg = bitmaps.getImageSize(win.image);
  if (bg.width > 0 && bg.height > 0)
    return bg;
  return {320, 140};
}

void SkinRenderer::drawSkinWindow(
    ID2D1RenderTarget* rt,
    IDWriteFactory3* dwrite,
    tt::skin::SkinModel const& model,
    tt::skin::SkinWindow const& win,
    SkinBitmapSet& bitmaps,
    WindowRenderState const& state,
    float total_scale) {
  (void)model;
  if (!rt)
    return;

  rt->SetTransform(D2D1::Matrix3x2F::Scale(total_scale, total_scale));
  rt->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));

  tt::core::SizeI const design_sz = resolveDesignSize(win, bitmaps);
  tt::core::RectI const dst_full{0, 0, design_sz.width, design_sz.height};

  // 1. Background image (or 9-patch if resize_rect is defined)
  if (ID2D1Bitmap* bg = bitmaps.getBitmap(rt, win.image)) {
    D2D1_SIZE_F const bg_sz = bg->GetSize();
    tt::core::RectI const src_full{0, 0, static_cast<int>(bg_sz.width), static_cast<int>(bg_sz.height)};
    if (win.has_resize_rect && !win.resize_rect.empty()) {
      tt::core::InsetsI const insets{
        win.resize_rect.left(),
        win.resize_rect.top(),
        std::max(0, src_full.width - win.resize_rect.right()),
        std::max(0, src_full.height - win.resize_rect.bottom())
      };
      auto const slices = tt::core::computeNinePatch(src_full, dst_full, insets);
      for (auto const& slice : slices) {
        if (slice.src.empty() || slice.dst.empty())
          continue;
        D2D1_RECT_F const sr = detail::toD2DRect(slice.src);
        rt->DrawBitmap(bg, detail::toD2DRect(slice.dst), 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, &sr);
      }
    } else {
      rt->DrawBitmap(bg, detail::toD2DRect(dst_full), 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
    }
  }

  tt::skin::SkinControl const* scrollbar_ctrl = nullptr;
  for (auto const& c : win.controls) {
    if (c.type == tt::skin::SkinControlType::Scrollbar) {
      scrollbar_ctrl = &c;
      break;
    }
  }

  tt::core::SizeI const bg_design_sz = bitmaps.getImageSize(win.image);

  // 2. Controls
  for (auto const& raw_ctrl : win.controls) {
    if (raw_ctrl.bounds.empty())
      continue;
    tt::skin::SkinControl ctrl = raw_ctrl;
    ctrl.bounds = detail::anchorControlBounds(raw_ctrl, bg_design_sz, design_sz);

    if (ctrl.type == tt::skin::SkinControlType::Button) {
      if (ctrl.tag == L"pause" && !state.is_playing)
        continue;
      if (ctrl.tag == L"play" && state.is_playing)
        continue;
      if (ctrl.tag.rfind(L"mode_", 0) == 0 && ctrl.tag != L"mode_random")
        continue;

      tt::core::ControlState st = tt::core::ControlState::Normal;
      auto const it = state.button_states.find(ctrl.tag);
      if (it != state.button_states.end())
        st = it->second;
      ID2D1Bitmap* bmp = bitmaps.getBitmap(rt, ctrl.image);
      detail::drawSlicedButton(rt, bmp, ctrl.bounds, st);
    } else if (ctrl.type == tt::skin::SkinControlType::Slider) {
      float val = 0.5f;
      auto const it = state.slider_values.find(ctrl.tag);
      if (it != state.slider_values.end())
        val = std::clamp(it->second, 0.0f, 1.0f);

      ID2D1Bitmap* thumb = bitmaps.getBitmap(rt, ctrl.thumb_image);
      float tw = 0.0f;
      float th = 0.0f;
      if (thumb) {
        D2D1_SIZE_F const tsz = thumb->GetSize();
        tw = tsz.width / 4.0f; // Always 4-state horizontal strip
        th = tsz.height;
      }
      float const logical_tw = thumb ? tw : 1.0f;
      float const logical_th = thumb ? th : 1.0f;

      float thumb_left = static_cast<float>(ctrl.bounds.left());
      float thumb_top = static_cast<float>(ctrl.bounds.top());
      if (ctrl.vertical) {
        thumb_left += (static_cast<float>(ctrl.bounds.width) - tw) * 0.5f;
        thumb_top = static_cast<float>(ctrl.bounds.bottom()) - th -
                    val * std::max(0.0f, static_cast<float>(ctrl.bounds.height) - th);
      } else {
        thumb_left += val * std::max(0.0f, static_cast<float>(ctrl.bounds.width) - tw);
        thumb_top += (static_cast<float>(ctrl.bounds.height) - th) * 0.5f;
      }

      if (ID2D1Bitmap* bar = bitmaps.getBitmap(rt, ctrl.bar_image)) {
        D2D1_SIZE_F const bsz = bar->GetSize();
        float const bx = static_cast<float>(ctrl.bounds.left()) + (static_cast<float>(ctrl.bounds.width) - bsz.width) * 0.5f;
        float const by = static_cast<float>(ctrl.bounds.top()) + (static_cast<float>(ctrl.bounds.height) - bsz.height) * 0.5f;
        rt->DrawBitmap(bar, D2D1::RectF(bx, by, bx + bsz.width, by + bsz.height), 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
      }

      // Draw fill_image centered at its own pixel dimensions, clipped by thumb center
      if (ID2D1Bitmap* fill = bitmaps.getBitmap(rt, ctrl.fill_image)) {
        D2D1_SIZE_F const fsz = fill->GetSize();
        float const fill_left = static_cast<float>(ctrl.bounds.left()) + (static_cast<float>(ctrl.bounds.width) - fsz.width) * 0.5f;
        float const fill_top = static_cast<float>(ctrl.bounds.top()) + (static_cast<float>(ctrl.bounds.height) - fsz.height) * 0.5f;
        if (ctrl.vertical) {
          float const fill_start = thumb_top + logical_th * 0.5f;
          float const sy = std::clamp(fill_start - fill_top, 0.0f, fsz.height);
          float const filled = fsz.height - sy;
          if (filled > 0.0f) {
            D2D1_RECT_F const src = D2D1::RectF(0.0f, sy, fsz.width, fsz.height);
            D2D1_RECT_F const dst = D2D1::RectF(fill_left, fill_top + sy, fill_left + fsz.width, fill_top + fsz.height);
            rt->DrawBitmap(fill, dst, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, &src);
          }
        } else {
          float const fill_end = thumb_left + logical_tw * 0.5f;
          float const filled = std::clamp(fill_end - fill_left, 0.0f, fsz.width);
          if (filled > 0.0f) {
            D2D1_RECT_F const src = D2D1::RectF(0.0f, 0.0f, filled, fsz.height);
            D2D1_RECT_F const dst = D2D1::RectF(fill_left, fill_top, fill_left + filled, fill_top + fsz.height);
            rt->DrawBitmap(fill, dst, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, &src);
          }
        }
      }

      if (thumb && tw > 0.0f && th > 0.0f) {
        D2D1_RECT_F const src = D2D1::RectF(0.0f, 0.0f, tw, th);
        D2D1_RECT_F const dst = D2D1::RectF(thumb_left, thumb_top, thumb_left + tw, thumb_top + th);
        rt->DrawBitmap(thumb, dst, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, &src);
      }
    } else if (ctrl.type == tt::skin::SkinControlType::Led) {
      ID2D1Bitmap* bmp = bitmaps.getBitmap(rt, ctrl.image);
      detail::drawLedTime(rt, bmp, ctrl.bounds, L"00:02", ctrl.align);
    } else if (ctrl.type == tt::skin::SkinControlType::Icon) {
      if (ID2D1Bitmap* icon_bmp = bitmaps.getBitmap(rt, ctrl.image))
        rt->DrawBitmap(icon_bmp, detail::toD2DRect(ctrl.bounds), 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
    } else if (ctrl.type == tt::skin::SkinControlType::Text && dwrite) {
      tt::win::ComPtr<IDWriteTextFormat> fmt;
      wchar_t const* font_name = ctrl.font.empty() ? L"Microsoft YaHei UI" : ctrl.font.c_str();
      float const font_sz = ctrl.font_size > 0 ? static_cast<float>(ctrl.font_size) : 12.0f;
      if (SUCCEEDED(dwrite->CreateTextFormat(
              font_name,
              nullptr,
              DWRITE_FONT_WEIGHT_NORMAL,
              DWRITE_FONT_STYLE_NORMAL,
              DWRITE_FONT_STRETCH_NORMAL,
              font_sz,
              L"",
              &fmt))) {
        if (ctrl.align == L"right")
          fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
        else if (ctrl.align == L"center")
          fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);

        tt::win::ComPtr<IDWriteInlineObject> ellipsis;
        dwrite->CreateEllipsisTrimmingSign(fmt.Get(), &ellipsis);
        DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        fmt->SetTrimming(&trimming, ellipsis.Get());

        tt::win::ComPtr<ID2D1SolidColorBrush> brush;
        rt->CreateSolidColorBrush(detail::argbToD2DColor(ctrl.color, 1.0f), &brush);
        wchar_t const* sample = detail::sampleTextForTag(ctrl.tag, state.text_mode);
        if (brush)
          rt->DrawText(sample, static_cast<UINT32>(wcslen(sample)), fmt.Get(), detail::toD2DRect(ctrl.bounds), brush.Get());
      }
    } else if (ctrl.type == tt::skin::SkinControlType::Visual) {
      tt::win::ComPtr<ID2D1SolidColorBrush> brush;
      rt->CreateSolidColorBrush(D2D1::ColorF(0.25f, 0.85f, 0.95f, 0.8f), &brush);
      if (brush) {
        int const bars = 12;
        float const bw = static_cast<float>(ctrl.bounds.width) / static_cast<float>(bars);
        for (int i = 0; i < bars; ++i) {
          float const ratio = 0.25f + 0.65f * static_cast<float>((i * 7 + 3) % 10) / 10.0f;
          float const bh = static_cast<float>(ctrl.bounds.height) * ratio;
          D2D1_RECT_F const r = D2D1::RectF(
              static_cast<float>(ctrl.bounds.x) + bw * static_cast<float>(i) + 1.0f,
              static_cast<float>(ctrl.bounds.bottom()) - bh,
              static_cast<float>(ctrl.bounds.x) + bw * static_cast<float>(i + 1) - 1.0f,
              static_cast<float>(ctrl.bounds.bottom()));
          rt->FillRectangle(r, brush.Get());
        }
      }
    } else if (ctrl.type == tt::skin::SkinControlType::PlaylistArea) {
      tt::win::ComPtr<ID2D1SolidColorBrush> bg_brush;
      tt::win::ComPtr<ID2D1SolidColorBrush> sel_brush;
      tt::win::ComPtr<ID2D1SolidColorBrush> text_brush;
      tt::win::ComPtr<ID2D1SolidColorBrush> hi_brush;
      rt->CreateSolidColorBrush(detail::argbToD2DColor(model.playlist_colors.bkgnd, 1.0f), &bg_brush);
      rt->CreateSolidColorBrush(detail::argbToD2DColor(model.playlist_colors.select_bg, 0.35f), &sel_brush);
      rt->CreateSolidColorBrush(detail::argbToD2DColor(model.playlist_colors.text, 1.0f), &text_brush);
      rt->CreateSolidColorBrush(detail::argbToD2DColor(model.playlist_colors.hilight, 1.0f), &hi_brush);

      if (bg_brush)
        rt->FillRectangle(detail::toD2DRect(ctrl.bounds), bg_brush.Get());

      int sb_w = 0;
      if (scrollbar_ctrl) {
        ID2D1Bitmap* sb_bar = bitmaps.getBitmap(rt, scrollbar_ctrl->bar_image);
        ID2D1Bitmap* sb_btn = bitmaps.getBitmap(rt, scrollbar_ctrl->buttons_image);
        ID2D1Bitmap* sb_thumb = bitmaps.getBitmap(rt, scrollbar_ctrl->thumb_image);
        if (sb_bar)
          sb_w = static_cast<int>(sb_bar->GetSize().width);
        else if (sb_thumb)
          sb_w = static_cast<int>(sb_thumb->GetSize().width / 3.0f);
        else
          sb_w = 14;

        float const sb_x = static_cast<float>(ctrl.bounds.right() - sb_w);
        float const sb_y = static_cast<float>(ctrl.bounds.top());
        float const sb_h = static_cast<float>(ctrl.bounds.height);
        if (sb_bar)
          rt->DrawBitmap(sb_bar, D2D1::RectF(sb_x, sb_y, sb_x + static_cast<float>(sb_w), sb_y + sb_h), 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
        if (sb_btn) {
          D2D1_SIZE_F const bsz = sb_btn->GetSize();
          float const bw = bsz.width / 3.0f;
          float const bh = bsz.height / 2.0f;
          D2D1_RECT_F const src_up = D2D1::RectF(0.0f, 0.0f, bw, bh);
          D2D1_RECT_F const src_dn = D2D1::RectF(0.0f, bh, bw, bsz.height);
          rt->DrawBitmap(sb_btn, D2D1::RectF(sb_x, sb_y, sb_x + bw, sb_y + bh), 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, &src_up);
          rt->DrawBitmap(sb_btn, D2D1::RectF(sb_x, sb_y + sb_h - bh, sb_x + bw, sb_y + sb_h), 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, &src_dn);
        }
        if (sb_thumb) {
          D2D1_SIZE_F const tsz = sb_thumb->GetSize();
          float const tw = tsz.width / 3.0f;
          float const th = std::min(tsz.height, std::max(12.0f, sb_h * 0.4f));
          D2D1_RECT_F const src_t = D2D1::RectF(0.0f, 0.0f, tw, tsz.height);
          rt->DrawBitmap(sb_thumb, D2D1::RectF(sb_x, sb_y + 16.0f, sb_x + tw, sb_y + 16.0f + th), 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, &src_t);
        }
      }

      if (dwrite && text_brush) {
        tt::win::ComPtr<IDWriteTextFormat> fmt;
        if (SUCCEEDED(dwrite->CreateTextFormat(L"Microsoft YaHei UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 12.0f, L"", &fmt))) {
          fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
          fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
          wchar_t const* rows[] = {
            L"1. \u7B2C\u4E00\u9996 - \u6B4C\u624B        03:45",
            detail::sampleTextForTag(L"info", state.text_mode),
            L"3. \u5343\u5343\u9759\u542C (Sample)    04:12"
          };
          float const row_h = 18.0f;
          for (int r = 0; r < 3; ++r) {
            float const ry = static_cast<float>(ctrl.bounds.top() + 4) + row_h * static_cast<float>(r);
            if (ry + row_h > static_cast<float>(ctrl.bounds.bottom()))
              break;
            D2D1_RECT_F const row_rc = D2D1::RectF(
                static_cast<float>(ctrl.bounds.left() + 6),
                ry,
                static_cast<float>(ctrl.bounds.right() - sb_w - 4),
                ry + row_h);
            if (r == 1 && sel_brush)
              rt->FillRectangle(row_rc, sel_brush.Get());
            ID2D1SolidColorBrush* br = (r == 1 && hi_brush) ? hi_brush.Get() : text_brush.Get();
            rt->DrawText(rows[r], static_cast<UINT32>(wcslen(rows[r])), fmt.Get(), row_rc, br);
          }
        }
      }
    } else if (ctrl.type == tt::skin::SkinControlType::LyricArea) {
      tt::win::ComPtr<ID2D1SolidColorBrush> bg_brush;
      tt::win::ComPtr<ID2D1SolidColorBrush> text_brush;
      tt::win::ComPtr<ID2D1SolidColorBrush> hi_brush;
      rt->CreateSolidColorBrush(detail::argbToD2DColor(model.lyric_colors.bkgnd, 1.0f), &bg_brush);
      rt->CreateSolidColorBrush(detail::argbToD2DColor(model.lyric_colors.text, 1.0f), &text_brush);
      rt->CreateSolidColorBrush(detail::argbToD2DColor(model.lyric_colors.hilight, 1.0f), &hi_brush);

      if (bg_brush)
        rt->FillRectangle(detail::toD2DRect(ctrl.bounds), bg_brush.Get());

      if (dwrite && text_brush) {
        tt::win::ComPtr<IDWriteTextFormat> fmt;
        if (SUCCEEDED(dwrite->CreateTextFormat(L"Microsoft YaHei UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 13.0f, L"", &fmt))) {
          fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
          fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
          fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
          wchar_t const* lines[] = {
            L"\u5343\u5343\u9759\u542C \u6B4C\u8BCD\u9884\u89C8",
            detail::sampleTextForTag(L"info", state.text_mode),
            L"\u97F3\u4E50\u968F\u5FC3\u542C"
          };
          float const line_h = 22.0f;
          float const cy = static_cast<float>(ctrl.bounds.top()) + (static_cast<float>(ctrl.bounds.height) - line_h * 3.0f) * 0.5f;
          for (int i = 0; i < 3; ++i) {
            D2D1_RECT_F const lrc = D2D1::RectF(
                static_cast<float>(ctrl.bounds.left() + 4),
                cy + line_h * static_cast<float>(i),
                static_cast<float>(ctrl.bounds.right() - 4),
                cy + line_h * static_cast<float>(i + 1));
            ID2D1SolidColorBrush* br = (i == 1 && hi_brush) ? hi_brush.Get() : text_brush.Get();
            rt->DrawText(lines[i], static_cast<UINT32>(wcslen(lines[i])), fmt.Get(), lrc, br);
          }
        }
      }
    }
  }

  // 3. Optional hit-box overlay for layout inspection
  if (state.show_hit_boxes) {
    tt::win::ComPtr<ID2D1SolidColorBrush> box_brush;
    rt->CreateSolidColorBrush(D2D1::ColorF(1.0f, 0.2f, 0.2f, 0.85f), &box_brush);
    if (box_brush) {
      float const stroke = 1.0f / std::max(0.5f, total_scale);
      for (auto const& raw_ctrl : win.controls) {
        if (!raw_ctrl.bounds.empty()) {
          tt::core::RectI const anchored = detail::anchorControlBounds(raw_ctrl, bg_design_sz, design_sz);
          rt->DrawRectangle(detail::toD2DRect(anchored), box_brush.Get(), stroke);
        }
      }
    }
  }
}

} // namespace tt::render
