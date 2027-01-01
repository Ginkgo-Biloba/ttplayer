#include "render/skin_renderer.hpp"
#include "visual/spectrum.hpp"
#include "core/fonts.hpp"
#include "core/text.hpp"

#include <algorithm>
#include <cmath>

namespace tt::render {
using VisualMode = tt::visual::VisualMode;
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
    tt::core::ControlState state,
    std::wstring_view align,
    bool single_frame) {
  if (!bmp || dst.empty())
    return;

  D2D1_SIZE_F const sz = bmp->GetSize();
  if (sz.width <= 0.0f || sz.height <= 0.0f)
    return;

  // Original TTPlayer SkinButton strips are 4-state horizontal strips
  // (Normal, Hover, Pressed, Disabled) drawn at native frame dimensions;
  // <title> and <toolbar> are single-frame images.
  int const frames = (!single_frame && sz.width >= 4.0f) ? 4 : 1;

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
  float const fh = sz.height;
  D2D1_RECT_F const src = D2D1::RectF(
      fw * static_cast<float>(frame_idx),
      0.0f,
      fw * static_cast<float>(frame_idx + 1),
      fh);

  bool const align_right = (align.find(L"right") != std::wstring_view::npos);
  float const left = (align_right && static_cast<float>(dst.width) > fw)
      ? (static_cast<float>(dst.right()) - fw)
      : static_cast<float>(dst.left());
  float const top = static_cast<float>(dst.top());
  D2D1_RECT_F const target_rect = D2D1::RectF(left, top, left + fw, top + fh);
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
      return L"第一首 - 歌手";
    case SampleTextMode::LongTitle:
      return L"超长标题测试：千千静听高分屏排版与省略号截断演示 (320kbps MP3)";
    case SampleTextMode::CjkMixed:
      return L"千千靜聽 / あいうえお / 한글 / English Mix";
  }
  return L"TTPlayer";
}

} // namespace detail

void SkinBitmapSet::clear() {
  entries.clear();
}

void SkinBitmapSet::loadFromModel(tt::skin::SkinModel const& model) {
  auto icon_it = entries.find(L"__APP_ICON__");
  std::optional<Entry> preserved_icon;
  if (icon_it != entries.end())
    preserved_icon = std::move(icon_it->second);

  entries.clear();
  if (preserved_icon)
    entries.emplace(L"__APP_ICON__", std::move(*preserved_icon));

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

void SkinBitmapSet::loadAppIcon(HINSTANCE instance, UINT resource_id) {
  if (!instance)
    return;
  HICON hicon = static_cast<HICON>(LoadImageW(
      instance, MAKEINTRESOURCEW(resource_id), IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR));
  if (!hicon)
    return;

  ICONINFO ii{};
  if (GetIconInfo(hicon, &ii)) {
    BITMAP bm{};
    if (ii.hbmColor && GetObjectW(ii.hbmColor, sizeof(bm), &bm) == sizeof(bm) && bm.bmWidth > 0 && bm.bmHeight > 0) {
      int const w = bm.bmWidth;
      int const h = bm.bmHeight;
      BITMAPINFO bmi{};
      bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
      bmi.bmiHeader.biWidth = w;
      bmi.bmiHeader.biHeight = -h;
      bmi.bmiHeader.biPlanes = 1;
      bmi.bmiHeader.biBitCount = 32;
      bmi.bmiHeader.biCompression = BI_RGB;

      std::vector<std::uint8_t> pixels(static_cast<size_t>(w * h * 4), 0);
      HDC hdc = GetDC(nullptr);
      GetDIBits(hdc, ii.hbmColor, 0, static_cast<UINT>(h), pixels.data(), &bmi, DIB_RGB_COLORS);
      ReleaseDC(nullptr, hdc);

      for (size_t i = 0; i + 3 < pixels.size(); i += 4) {
        std::uint8_t const a = pixels[i + 3];
        if (a < 255) {
          pixels[i + 0] = static_cast<std::uint8_t>((pixels[i + 0] * a + 127) / 255);
          pixels[i + 1] = static_cast<std::uint8_t>((pixels[i + 1] * a + 127) / 255);
          pixels[i + 2] = static_cast<std::uint8_t>((pixels[i + 2] * a + 127) / 255);
        }
      }

      Entry entry;
      entry.decoded.width = w;
      entry.decoded.height = h;
      entry.decoded.stride = w * 4;
      entry.decoded.has_alpha = true;
      entry.decoded.pixels = std::move(pixels);
      entries[L"__APP_ICON__"] = std::move(entry);
    }
    if (ii.hbmColor) DeleteObject(ii.hbmColor);
    if (ii.hbmMask) DeleteObject(ii.hbmMask);
  }
  DestroyIcon(hicon);
}

void SkinBitmapSet::setDynamicBitmap(std::wstring const& name, tt::win::DecodedBitmap decoded) {
  if (decoded.width <= 0 || decoded.height <= 0 || decoded.pixels.empty()) {
    entries.erase(name);
    return;
  }
  Entry entry;
  entry.decoded = std::move(decoded);
  entries[name] = std::move(entry);
}

void SkinBitmapSet::clearDynamicBitmap(std::wstring const& name) {
  entries.erase(name);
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

  tt::core::SizeI design_sz = resolveDesignSize(win, bitmaps);
  if (state.override_design_size.width > 0 && state.override_design_size.height > 0)
    design_sz = state.override_design_size;
  tt::core::RectI const dst_full{0, 0, design_sz.width, design_sz.height};

  if (state.hide_skin_chrome && win.kind == tt::skin::SkinWindowKind::Lyric) {
    if (state.custom_lyric_draw)
      state.custom_lyric_draw(rt, dwrite, dst_full);
    return;
  }

  if (state.mini_lyric_mode && win.kind == tt::skin::SkinWindowKind::Lyric) {
    if (!state.clear_lyric_bg) {
      tt::win::ComPtr<ID2D1SolidColorBrush> bg_br;
      rt->CreateSolidColorBrush(detail::argbToD2DColor(model.lyric_colors.bkgnd, 1.0f), bg_br.GetAddressOf());
      if (bg_br)
        rt->FillRectangle(detail::toD2DRect(dst_full), bg_br.Get());
    }
    tt::core::RectI const inner{
        2, 2,
        std::max(0, design_sz.width - 4),
        std::max(0, design_sz.height - 4)};
    if (state.custom_lyric_draw && inner.width > 0 && inner.height > 0)
      state.custom_lyric_draw(rt, dwrite, inner);

    std::uint32_t lt_col = model.lyric_colors.text;
    std::uint32_t rb_col = model.lyric_colors.text;
    if (model.lyric_colors.mini_border_left_top != 0U &&
        model.lyric_colors.mini_border_right_bottom != 0U) {
      lt_col = model.lyric_colors.mini_border_left_top;
      rb_col = model.lyric_colors.mini_border_right_bottom;
    }
    tt::win::ComPtr<ID2D1SolidColorBrush> lt_br;
    tt::win::ComPtr<ID2D1SolidColorBrush> rb_br;
    rt->CreateSolidColorBrush(detail::argbToD2DColor(lt_col, 1.0f), lt_br.GetAddressOf());
    rt->CreateSolidColorBrush(detail::argbToD2DColor(rb_col, 1.0f), rb_br.GetAddressOf());
    float const w = static_cast<float>(design_sz.width);
    float const h = static_cast<float>(design_sz.height);
    if (lt_br && w >= 2.0f && h >= 2.0f) {
      rt->DrawLine(D2D1::Point2F(0.5f, h - 0.5f), D2D1::Point2F(0.5f, 0.5f), lt_br.Get(), 1.0f);
      rt->DrawLine(D2D1::Point2F(0.5f, 0.5f), D2D1::Point2F(w - 0.5f, 0.5f), lt_br.Get(), 1.0f);
    }
    if (rb_br && w >= 2.0f && h >= 2.0f) {
      rt->DrawLine(D2D1::Point2F(w - 0.5f, 0.5f), D2D1::Point2F(w - 0.5f, h - 0.5f), rb_br.Get(), 1.0f);
      rt->DrawLine(D2D1::Point2F(w - 0.5f, h - 0.5f), D2D1::Point2F(0.5f, h - 0.5f), rb_br.Get(), 1.0f);
    }
    return;
  }

  tt::core::SizeI const bg_design_sz = bitmaps.getImageSize(win.image);

  // If lyric area background transparency is active, carve out the LyricArea rect when drawing the skin background
  tt::core::RectI lyric_hole{};
  if (state.clear_lyric_bg && win.kind == tt::skin::SkinWindowKind::Lyric) {
    for (auto const& raw_ctrl : win.controls) {
      if (raw_ctrl.type == tt::skin::SkinControlType::LyricArea) {
        lyric_hole = detail::anchorControlBounds(raw_ctrl, bg_design_sz, design_sz);
        break;
      }
    }
  }

  // 1. Background image (or 9-patch if resize_rect is defined)
  if (ID2D1Bitmap* bg = bitmaps.getBitmap(rt, win.image)) {
    D2D1_SIZE_F const bg_sz = bg->GetSize();
    tt::core::RectI const src_full{0, 0, static_cast<int>(bg_sz.width), static_cast<int>(bg_sz.height)};
    auto drawBg = [&]() {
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
    };

    if (!lyric_hole.empty()) {
      // Draw background in 4 non-overlapping strips around lyric_hole so the hole stays alpha=0
      tt::core::RectI const strips[4] = {
        {dst_full.left(), dst_full.top(), dst_full.width, std::max(0, lyric_hole.top() - dst_full.top())},
        {dst_full.left(), lyric_hole.bottom(), dst_full.width, std::max(0, dst_full.bottom() - lyric_hole.bottom())},
        {dst_full.left(), lyric_hole.top(), std::max(0, lyric_hole.left() - dst_full.left()), lyric_hole.height},
        {lyric_hole.right(), lyric_hole.top(), std::max(0, dst_full.right() - lyric_hole.right()), lyric_hole.height}
      };
      for (auto const& st_rc : strips) {
        if (st_rc.empty())
          continue;
        rt->PushAxisAlignedClip(detail::toD2DRect(st_rc), D2D1_ANTIALIAS_MODE_ALIASED);
        drawBg();
        rt->PopAxisAlignedClip();
      }
    } else {
      drawBg();
    }
  }

  tt::skin::SkinControl const* scrollbar_ctrl = nullptr;
  for (auto const& c : win.controls) {
    if (c.type == tt::skin::SkinControlType::Scrollbar) {
      scrollbar_ctrl = &c;
      break;
    }
  }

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
      if (state.use_live_data) {
        if (ctrl.tag == L"mute" && state.is_muted)
          continue;
        if (ctrl.tag == L"unmute" && !state.is_muted)
          continue;
      }
      std::wstring const& mode_tag = state.use_live_data ? state.active_play_mode_tag : std::wstring(L"mode_random");
      if (ctrl.tag.rfind(L"mode_", 0) == 0 && ctrl.tag != mode_tag)
        continue;

      tt::core::ControlState st = tt::core::ControlState::Normal;
      auto const it = state.button_states.find(ctrl.tag);
      if (it != state.button_states.end())
        st = it->second;
      ID2D1Bitmap* bmp = bitmaps.getBitmap(rt, ctrl.image);
      bool const single_frame = (ctrl.tag == L"title" || ctrl.tag == L"toolbar");
      detail::drawSlicedButton(rt, bmp, ctrl.bounds, st, ctrl.align, single_frame);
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
      std::wstring const& led_str = state.use_live_data ? state.led_text : std::wstring(L"00:02");
      detail::drawLedTime(rt, bmp, ctrl.bounds, led_str, ctrl.align);
    } else if (ctrl.type == tt::skin::SkinControlType::Icon) {
      ID2D1Bitmap* icon_bmp = ctrl.image.empty() ? nullptr : bitmaps.getBitmap(rt, ctrl.image);
      if (!icon_bmp)
        icon_bmp = bitmaps.getBitmap(rt, L"__APP_ICON__");
      if (icon_bmp)
        rt->DrawBitmap(icon_bmp, detail::toD2DRect(ctrl.bounds), 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    } else if (ctrl.type == tt::skin::SkinControlType::Text && dwrite) {
      tt::win::ComPtr<IDWriteTextFormat> fmt;
      std::wstring_view raw_font = !state.ui_font_family.empty()
          ? std::wstring_view(state.ui_font_family)
          : std::wstring_view(ctrl.font);
      std::vector<std::wstring> const families = tt::core::parseFontFamilyList(raw_font);
      wchar_t const* font_name = families.empty() ? L"" : families.front().c_str();
      float const raw_sz = ctrl.font_size > 0 ? static_cast<float>(ctrl.font_size) : 12.0f;
      // Skin XML font_size follows Win32 GDI positive lfHeight (cell height), which is ~20% smaller in em-size.
      float font_sz = raw_sz * 0.80f;
      if (ctrl.bounds.height > 0)
        font_sz = std::min(font_sz, static_cast<float>(ctrl.bounds.height) * 0.86f);
      font_sz = std::max(8.0f, font_sz);
      if (SUCCEEDED(dwrite->CreateTextFormat(
              font_name,
              nullptr,
              DWRITE_FONT_WEIGHT_NORMAL,
              DWRITE_FONT_STYLE_NORMAL,
              DWRITE_FONT_STRETCH_NORMAL,
              font_sz,
              L"zh-CN",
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

        tt::win::ComPtr<IDWriteFontFallbackBuilder> fb_builder;
        if (SUCCEEDED(dwrite->CreateFontFallbackBuilder(&fb_builder)) && fb_builder) {
          static DWRITE_UNICODE_RANGE const kAllRange{0x0000, 0x10FFFF};
          if (families.size() > 1) {
            std::vector<wchar_t const*> custom_ptrs;
            custom_ptrs.reserve(families.size());
            for (auto const& f : families)
              custom_ptrs.push_back(f.c_str());
            fb_builder->AddMapping(
                &kAllRange, 1,
                custom_ptrs.data(),
                static_cast<UINT32>(custom_ptrs.size()));
          }
          fb_builder->AddMapping(
              &kAllRange, 1,
              const_cast<wchar_t const**>(tt::core::kDefaultFontChain),
              static_cast<UINT32>(tt::core::kDefaultFontChainCount));
          tt::win::ComPtr<IDWriteFontFallback> sys_fb;
          if (SUCCEEDED(dwrite->GetSystemFontFallback(&sys_fb)) && sys_fb)
            fb_builder->AddMappings(sys_fb.Get());
          tt::win::ComPtr<IDWriteFontFallback> fb;
          tt::win::ComPtr<IDWriteTextFormat1> fmt1;
          if (SUCCEEDED(fb_builder->CreateFontFallback(&fb)) && fb &&
              SUCCEEDED(fmt.As(&fmt1)) && fmt1) {
            fmt1->SetFontFallback(fb.Get());
          }
        }

        tt::win::ComPtr<ID2D1SolidColorBrush> brush;
        rt->CreateSolidColorBrush(detail::argbToD2DColor(ctrl.color, 1.0f), &brush);
        wchar_t const* text_ptr = nullptr;
        if (state.use_live_data) {
          if (ctrl.tag == L"info")
            text_ptr = state.live_info_text.c_str();
          else if (ctrl.tag == L"status")
            text_ptr = state.live_status_text.c_str();
          else if (ctrl.tag == L"stereo")
            text_ptr = state.live_stereo_text.c_str();
          else
            text_ptr = detail::sampleTextForTag(ctrl.tag, state.text_mode);
        } else {
          text_ptr = detail::sampleTextForTag(ctrl.tag, state.text_mode);
        }
        if (brush && text_ptr && *text_ptr != L'\0') {
          D2D1_RECT_F const box = detail::toD2DRect(ctrl.bounds);
          if (state.use_live_data && ctrl.tag == L"info") {
            float const box_h = box.bottom - box.top;
            float const box_w = box.right - box.left;
            float const voff = std::clamp(state.info_vertical_offset_px, 0.0f, box_h);
            if (voff > 0.01f && !state.live_info_next_text.empty()) {
              rt->PushAxisAlignedClip(box, D2D1_ANTIALIAS_MODE_ALIASED);
              D2D1_RECT_F cur_box = D2D1::RectF(box.left, box.top - voff, box.right, box.bottom - voff);
              D2D1_RECT_F nxt_box = D2D1::RectF(box.left, box.top + box_h - voff, box.right, box.bottom + box_h - voff);
              rt->DrawText(text_ptr, static_cast<UINT32>(wcslen(text_ptr)), fmt.Get(), cur_box, brush.Get());
              rt->DrawText(state.live_info_next_text.c_str(), static_cast<UINT32>(state.live_info_next_text.size()), fmt.Get(), nxt_box, brush.Get());
              rt->PopAxisAlignedClip();
            } else {
              UINT32 const len = static_cast<UINT32>(wcslen(text_ptr));
              tt::win::ComPtr<IDWriteTextLayout> layout;
              if (SUCCEEDED(dwrite->CreateTextLayout(text_ptr, len, fmt.Get(), 4096.0f, box_h, &layout)) && layout) {
                DWRITE_TEXT_METRICS tm{};
                layout->GetMetrics(&tm);
                if (tm.width > box_w + 2.0f) {
                  float const gap = 36.0f;
                  float const cycle = tm.width + gap;
                  float const off = std::fmod(std::max(0.0f, state.info_scroll_px), cycle);
                  rt->PushAxisAlignedClip(box, D2D1_ANTIALIAS_MODE_ALIASED);
                  rt->DrawTextLayout(D2D1::Point2F(box.left - off, box.top), layout.Get(), brush.Get());
                  rt->DrawTextLayout(D2D1::Point2F(box.left - off + cycle, box.top), layout.Get(), brush.Get());
                  rt->PopAxisAlignedClip();
                } else {
                  rt->DrawText(text_ptr, len, fmt.Get(), box, brush.Get());
                }
              } else {
                rt->DrawText(text_ptr, len, fmt.Get(), box, brush.Get());
              }
            }
          } else {
            rt->DrawText(text_ptr, static_cast<UINT32>(wcslen(text_ptr)), fmt.Get(), box, brush.Get());
          }
        }
      }
    } else if (ctrl.type == tt::skin::SkinControlType::Visual) {
      if (state.use_live_data && state.visual_mode == tt::visual::VisualMode::Off)
        continue; // Visual off
      if (state.use_live_data && state.visual_mode == tt::visual::VisualMode::AlbumCover) {
        if (ID2D1Bitmap* cov = bitmaps.getBitmap(rt, L"__LIVE_COVER__")) {
          D2D1_SIZE_F const csz = cov->GetSize();
          float const bw = static_cast<float>(ctrl.bounds.width);
          float const bh = static_cast<float>(ctrl.bounds.height);
          float const sc = std::min(bw / std::max(1.0f, csz.width), bh / std::max(1.0f, csz.height));
          float const dw = csz.width * sc;
          float const dh = csz.height * sc;
          float const dx = static_cast<float>(ctrl.bounds.x) + (bw - dw) * 0.5f;
          float const dy = static_cast<float>(ctrl.bounds.y) + (bh - dh) * 0.5f;
          rt->DrawBitmap(cov, D2D1::RectF(dx, dy, dx + dw, dy + dh), 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        }
        continue;
      }
      D2D1_RECT_F const vis_rect = D2D1::RectF(
          static_cast<float>(ctrl.bounds.x),
          static_cast<float>(ctrl.bounds.y),
          static_cast<float>(ctrl.bounds.right()),
          static_cast<float>(ctrl.bounds.bottom()));
      if (state.use_live_data) {
        if (state.visual_mode == VisualMode::Starfield && state.starfield_renderer) {
          state.starfield_renderer->drawToRenderTarget(rt, vis_rect);
        } else if (state.visual_mode == VisualMode::Oscilloscope && state.scope_renderer) {
          float const mini_line_w = std::max(
              0.6f,
              state.scope_line_width * std::min(1.0f, static_cast<float>(ctrl.bounds.height) / 480.0f));
          state.scope_renderer->draw(
              rt,
              vis_rect,
              model.visual_colors,
              state.waveform_samples,
              state.visual_dt_sec,
              state.is_paused,
              mini_line_w);
        } else if (!state.spectrum_bins.empty()) {
          tt::visual::drawSpectrumBars(
              rt,
              vis_rect,
              model.visual_colors,
              state.spectrum_bins,
              state.spectrum_peaks,
              state.spectrum_peak_hold,
              0.0f);
        }
      } else {
        std::vector<float> const sample_bins{
            0.30f, 0.52f, 0.78f, 0.64f, 0.88f, 0.71f,
            0.46f, 0.60f, 0.82f, 0.55f, 0.38f, 0.24f};
        std::vector<float> const sample_peaks{
            0.40f, 0.62f, 0.88f, 0.72f, 0.94f, 0.80f,
            0.58f, 0.68f, 0.90f, 0.64f, 0.48f, 0.34f};
        tt::visual::drawSpectrumBars(
            rt,
            vis_rect,
            model.visual_colors,
            sample_bins,
            sample_peaks,
            true,
            1.5f);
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
          int const up_f = std::clamp(state.playlist_sb_up_frame, 0, 2);
          int const dn_f = std::clamp(state.playlist_sb_down_frame, 0, 2);
          D2D1_RECT_F const src_up = D2D1::RectF(bw * static_cast<float>(up_f), 0.0f, bw * static_cast<float>(up_f + 1), bh);
          D2D1_RECT_F const src_dn = D2D1::RectF(bw * static_cast<float>(dn_f), bh, bw * static_cast<float>(dn_f + 1), bsz.height);
          rt->DrawBitmap(sb_btn, D2D1::RectF(sb_x, sb_y, sb_x + bw, sb_y + bh), 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, &src_up);
          rt->DrawBitmap(sb_btn, D2D1::RectF(sb_x, sb_y + sb_h - bh, sb_x + bw, sb_y + sb_h), 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, &src_dn);
        }
        float const arrow_h = sb_btn ? (sb_btn->GetSize().height / 2.0f) : 14.0f;
        if (sb_thumb) {
          D2D1_SIZE_F const tsz = sb_thumb->GetSize();
          float const tw = tsz.width / 3.0f;
          float const track_h = std::max(0.0f, sb_h - arrow_h * 2.0f);
          float const th = state.use_live_data
              ? std::clamp(track_h * state.playlist_thumb_ratio, std::min(tsz.height, std::max(14.0f, track_h * 0.2f)), std::max(14.0f, track_h))
              : std::min(tsz.height, std::max(12.0f, sb_h * 0.4f));
          float const travel = std::max(0.0f, track_h - th);
          float const ty = sb_y + arrow_h + (state.use_live_data ? travel * std::clamp(state.playlist_scroll_ratio, 0.0f, 1.0f) : 0.0f);
          int const tf = std::clamp(state.playlist_sb_thumb_frame, 0, 2);
          float const sx0 = tw * static_cast<float>(tf);
          float const sx1 = sx0 + tw;
          float const src_h = tsz.height;
          if (th <= src_h || src_h <= 4.0f) {
            D2D1_RECT_F const src_t = D2D1::RectF(sx0, 0.0f, sx1, src_h);
            rt->DrawBitmap(sb_thumb, D2D1::RectF(sb_x, ty, sb_x + tw, ty + th), 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, &src_t);
          } else {
            float center = 0.0f;
            if (scrollbar_ctrl->thumb_resize_center > 0) {
              center = std::clamp(static_cast<float>(scrollbar_ctrl->thumb_resize_center), 1.0f, src_h);
            } else {
              float const cap = std::clamp(std::floor(src_h / 6.0f), 2.0f, 6.0f);
              center = std::max(1.0f, src_h - cap * 2.0f);
            }
            float const top_cap = std::floor((src_h - center) * 0.5f);
            float const bottom_cap = src_h - top_cap - center;
            float const dst_center = std::max(0.0f, th - top_cap - bottom_cap);
            if (top_cap > 0.0f) {
              D2D1_RECT_F const s_top = D2D1::RectF(sx0, 0.0f, sx1, top_cap);
              D2D1_RECT_F const d_top = D2D1::RectF(sb_x, ty, sb_x + tw, ty + top_cap);
              rt->DrawBitmap(sb_thumb, d_top, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, &s_top);
            }
            if (dst_center > 0.0f) {
              float const cy = ty + top_cap;
              if (scrollbar_ctrl->thumb_resize_tile) {
                for (float written = 0.0f; written < dst_center;) {
                  float const chunk = std::min(center, dst_center - written);
                  D2D1_RECT_F const s_mid = D2D1::RectF(sx0, top_cap, sx1, top_cap + chunk);
                  D2D1_RECT_F const d_mid = D2D1::RectF(sb_x, cy + written, sb_x + tw, cy + written + chunk);
                  rt->DrawBitmap(sb_thumb, d_mid, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, &s_mid);
                  written += chunk;
                }
              } else {
                D2D1_RECT_F const s_mid = D2D1::RectF(sx0, top_cap, sx1, top_cap + center);
                D2D1_RECT_F const d_mid = D2D1::RectF(sb_x, cy, sb_x + tw, cy + dst_center);
                rt->DrawBitmap(sb_thumb, d_mid, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, &s_mid);
              }
            }
            if (bottom_cap > 0.0f) {
              D2D1_RECT_F const s_bot = D2D1::RectF(sx0, src_h - bottom_cap, sx1, src_h);
              D2D1_RECT_F const d_bot = D2D1::RectF(sb_x, ty + th - bottom_cap, sb_x + tw, ty + th);
              rt->DrawBitmap(sb_thumb, d_bot, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, &s_bot);
            }
          }
        }
      }

      if (state.use_live_data && state.custom_playlist_draw) {
        tt::core::RectI list_bounds = ctrl.bounds;
        list_bounds.width = std::max(0, ctrl.bounds.width - sb_w);
        state.custom_playlist_draw(rt, dwrite, ctrl.bounds, list_bounds, sb_w);
      } else if (dwrite && text_brush) {
        tt::win::ComPtr<IDWriteTextFormat> fmt;
        if (SUCCEEDED(dwrite->CreateTextFormat(L"Microsoft YaHei UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 12.0f, L"", &fmt))) {
          fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
          fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
          wchar_t const* rows[] = {
            L"1. 第一首 - 歌手        03:45",
            detail::sampleTextForTag(L"info", state.text_mode),
            L"3. 千千静听 (Sample)    04:12"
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
      if (state.custom_lyric_draw) {
        state.custom_lyric_draw(rt, dwrite, ctrl.bounds);
      } else {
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
              L"千千静听 歌词预览",
              detail::sampleTextForTag(L"info", state.text_mode),
              L"音乐随心听"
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
