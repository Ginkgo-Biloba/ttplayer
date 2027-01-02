#include "app/fullscreen_window.hpp"
#include "core/fonts.hpp"
#include "core/logger.hpp"
#include "skin_viewer/resource_ids.hpp"
#include "visual/spectrum.hpp"
#include "win/dpi.hpp"
#include "win/theme.hpp"

#include <algorithm>
#include <cmath>

namespace tt::app {
using VisualMode = tt::visual::VisualMode;
namespace detail {

wchar_t const* const kFullscreenClassName = L"TTPlayerRebuildFullscreenWindow";

D2D1_COLOR_F fsArgbColor(std::uint32_t argb, float alpha_mul = 1.0f) noexcept {
  float const r = static_cast<float>((argb >> 16) & 0xFFU) / 255.0f;
  float const g = static_cast<float>((argb >> 8) & 0xFFU) / 255.0f;
  float const b = static_cast<float>(argb & 0xFFU) / 255.0f;
  return D2D1::ColorF(r, g, b, std::clamp(alpha_mul, 0.0f, 1.0f));
}

D2D1_COLOR_F fsLerpColor(std::uint32_t from_argb, std::uint32_t to_argb, float t, float alpha_mul) noexcept {
  float const k = std::clamp(t, 0.0f, 1.0f);
  float const r0 = static_cast<float>((from_argb >> 16) & 0xFFU) / 255.0f;
  float const g0 = static_cast<float>((from_argb >> 8) & 0xFFU) / 255.0f;
  float const b0 = static_cast<float>(from_argb & 0xFFU) / 255.0f;
  float const r1 = static_cast<float>((to_argb >> 16) & 0xFFU) / 255.0f;
  float const g1 = static_cast<float>((to_argb >> 8) & 0xFFU) / 255.0f;
  float const b1 = static_cast<float>(to_argb & 0xFFU) / 255.0f;
  return D2D1::ColorF(r0 + (r1 - r0) * k, g0 + (g1 - g0) * k, b0 + (b1 - b0) * k, std::clamp(alpha_mul, 0.0f, 1.0f));
}

bool rectsEqual(D2D1_RECT_F const& a, D2D1_RECT_F const& b) noexcept {
  return std::fabs(a.left - b.left) < 0.5f &&
         std::fabs(a.top - b.top) < 0.5f &&
         std::fabs(a.right - b.right) < 0.5f &&
         std::fabs(a.bottom - b.bottom) < 0.5f;
}

} // namespace detail

FullscreenWindow::~FullscreenWindow() {
  destroy();
}

bool FullscreenWindow::create(
    HINSTANCE instance,
    tt::render::GraphicsContext* gfx_in,
    IFullscreenDelegate* delegate_in) {
  if (window_hwnd)
    return true;
  if (!instance || !gfx_in)
    return false;

  app_instance = instance;
  gfx = gfx_in;
  delegate = delegate_in;

  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = wndProcSetup;
  wc.hInstance = app_instance;
  wc.hIcon = LoadIconW(app_instance, MAKEINTRESOURCEW(TT_IDR_APP_ICON));
  wc.hIconSm = LoadIconW(app_instance, MAKEINTRESOURCEW(TT_IDR_APP_ICON));
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
  wc.lpszClassName = detail::kFullscreenClassName;
  RegisterClassExW(&wc);

  window_hwnd = CreateWindowExW(
      WS_EX_APPWINDOW,
      detail::kFullscreenClassName,
      L"千千静听 - 视觉效果",
      WS_POPUP | WS_CLIPCHILDREN,
      0,
      0,
      320,
      240,
      nullptr,
      nullptr,
      app_instance,
      this);
  if (window_hwnd)
    starfield_renderer.initialize(gfx->d3dDevice(), gfx->d3dContext());
  return window_hwnd != nullptr;
}

void FullscreenWindow::destroy() {
  starfield_renderer.shutdown();
  scope_renderer.reset();
  offscreen_rt.Reset();
  offscreen_w = 0;
  offscreen_h = 0;
  releaseLayeredSurface();
  cover_d2d.Reset();
  swap_chain.reset();
  if (window_hwnd) {
    DestroyWindow(window_hwnd);
    window_hwnd = nullptr;
  }
}

void FullscreenWindow::releaseLayeredSurface() {
  layered_rt.Reset();
  if (layered_dc && layered_old_bmp) {
    SelectObject(layered_dc, layered_old_bmp);
    layered_old_bmp = nullptr;
  }
  if (layered_bmp) {
    DeleteObject(layered_bmp);
    layered_bmp = nullptr;
  }
  if (layered_dc) {
    DeleteDC(layered_dc);
    layered_dc = nullptr;
  }
  layered_w = 0;
  layered_h = 0;
}

bool FullscreenWindow::ensureLayeredSurface(int w, int h) {
  if (!gfx || !gfx->d2dFactory() || w <= 0 || h <= 0)
    return false;
  if (layered_dc && layered_bmp && layered_rt && layered_w == w && layered_h == h)
    return true;

  releaseLayeredSurface();
  BITMAPINFO bmi{};
  bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bmi.bmiHeader.biWidth = w;
  bmi.bmiHeader.biHeight = -h;
  bmi.bmiHeader.biPlanes = 1;
  bmi.bmiHeader.biBitCount = 32;
  bmi.bmiHeader.biCompression = BI_RGB;

  HDC screen_dc = GetDC(nullptr);
  layered_dc = CreateCompatibleDC(screen_dc);
  void* bits = nullptr;
  layered_bmp = CreateDIBSection(screen_dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
  ReleaseDC(nullptr, screen_dc);
  if (!layered_dc || !layered_bmp) {
    releaseLayeredSurface();
    return false;
  }
  layered_old_bmp = SelectObject(layered_dc, layered_bmp);

  D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
      D2D1_RENDER_TARGET_TYPE_DEFAULT,
      D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
      96.0f,
      96.0f);
  if (FAILED(gfx->d2dFactory()->CreateDCRenderTarget(&props, layered_rt.GetAddressOf())) || !layered_rt) {
    releaseLayeredSurface();
    return false;
  }
  RECT rc{0, 0, w, h};
  if (FAILED(layered_rt->BindDC(layered_dc, &rc))) {
    releaseLayeredSurface();
    return false;
  }
  layered_w = w;
  layered_h = h;
  return true;
}

bool FullscreenWindow::recreateHwnd(DWORD style, DWORD ex_style, int x, int y, int w, int h) {
  swap_chain.reset();
  releaseLayeredSurface();
  offscreen_rt.Reset();
  offscreen_w = 0;
  offscreen_h = 0;
  cover_d2d.Reset();
  if (window_hwnd) {
    SetWindowLongPtrW(window_hwnd, GWLP_USERDATA, 0);
    DestroyWindow(window_hwnd);
    window_hwnd = nullptr;
  }
  window_hwnd = CreateWindowExW(
      ex_style,
      detail::kFullscreenClassName,
      L"千千静听 - 全屏显示",
      style,
      x, y, std::max(1, w), std::max(1, h),
      nullptr,
      nullptr,
      app_instance,
      this);
  return window_hwnd != nullptr;
}

void FullscreenWindow::setDesktopTransparent(bool enabled) {
  if (desktop_transparent == enabled)
    return;
  desktop_transparent = enabled;
  if (!window_hwnd)
    return;

  bool const was_visible = (IsWindowVisible(window_hwnd) != FALSE);
  RECT wr{};
  GetWindowRect(window_hwnd, &wr);
  int x = wr.left;
  int y = wr.top;
  int w = std::max(1, static_cast<int>(wr.right - wr.left));
  int h = std::max(1, static_cast<int>(wr.bottom - wr.top));

  if (!is_windowed) {
    HMONITOR mon = MonitorFromWindow(window_hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(mon, &mi)) {
      RECT const& rc = enabled ? mi.rcWork : mi.rcMonitor;
      x = rc.left;
      y = rc.top;
      w = std::max(1, static_cast<int>(rc.right - rc.left));
      h = std::max(1, static_cast<int>(rc.bottom - rc.top));
    }
  }

  DWORD const style = (is_windowed && !enabled) ? (WS_POPUP | WS_THICKFRAME | WS_CLIPCHILDREN) : (WS_POPUP | WS_CLIPCHILDREN);
  DWORD const ex_style = enabled
      ? (WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW)
      : WS_EX_APPWINDOW;
  if (!recreateHwnd(style, ex_style, x, y, w, h))
    return;

  RECT crc{};
  GetClientRect(window_hwnd, &crc);
  int const cw = std::max(1, static_cast<int>(crc.right - crc.left));
  int const ch = std::max(1, static_cast<int>(crc.bottom - crc.top));
  width_px = cw;
  height_px = ch;

  if (enabled)
    ensureLayeredSurface(cw, ch);
  else
    swap_chain.create(*gfx, window_hwnd, cw, ch);

  if (was_visible) {
    if (enabled) {
      ShowWindow(window_hwnd, SW_SHOWNOACTIVATE);
      SetWindowPos(window_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    } else {
      ShowWindow(window_hwnd, SW_SHOW);
      SetWindowPos(window_hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
      SetForegroundWindow(window_hwnd);
      SetFocus(window_hwnd);
    }
  }
}

bool FullscreenWindow::show(HMONITOR monitor, bool windowed, bool dark_title_bar, bool desktop_transparent_in) {
  if (!window_hwnd || !gfx)
    return false;

  MONITORINFO mi{};
  mi.cbSize = sizeof(mi);
  if (!GetMonitorInfoW(monitor, &mi))
    return false;

  bool const was_visible = (IsWindowVisible(window_hwnd) != FALSE);
  bool const staying_windowed = (was_visible && is_windowed && windowed);
  if (was_visible && is_windowed && !windowed) {
    if (GetWindowRect(window_hwnd, &saved_windowed_rect))
      has_windowed_rect = true;
  }

  is_windowed = windowed;

  if (staying_windowed) {
    if (desktop_transparent != desktop_transparent_in)
      setDesktopTransparent(desktop_transparent_in);
    tt::win::applyWindowDarkTitleBar(window_hwnd, dark_title_bar);
    if (!desktop_transparent)
      SetForegroundWindow(window_hwnd);
    return true;
  }

  bool const trans_changed = (desktop_transparent != desktop_transparent_in);
  desktop_transparent = desktop_transparent_in;

  int x = 0;
  int y = 0;
  int w = 0;
  int h = 0;
  if (windowed) {
    if (has_windowed_rect) {
      x = saved_windowed_rect.left;
      y = saved_windowed_rect.top;
      w = std::max<int>(320, static_cast<int>(saved_windowed_rect.right - saved_windowed_rect.left));
      h = std::max<int>(240, static_cast<int>(saved_windowed_rect.bottom - saved_windowed_rect.top));
    } else {
      int const work_w = static_cast<int>(mi.rcWork.right - mi.rcWork.left);
      int const work_h = static_cast<int>(mi.rcWork.bottom - mi.rcWork.top);
      w = std::max(480, (work_w * 3) / 4);
      h = std::max(360, (work_h * 3) / 4);
      x = static_cast<int>(mi.rcWork.left) + (work_w - w) / 2;
      y = static_cast<int>(mi.rcWork.top) + (work_h - h) / 2;
    }
  } else {
    RECT const& target_rc = desktop_transparent ? mi.rcWork : mi.rcMonitor;
    x = static_cast<int>(target_rc.left);
    y = static_cast<int>(target_rc.top);
    w = std::max(1, static_cast<int>(target_rc.right - target_rc.left));
    h = std::max(1, static_cast<int>(target_rc.bottom - target_rc.top));
  }

  DWORD const style = (windowed && !desktop_transparent) ? (WS_POPUP | WS_THICKFRAME | WS_CLIPCHILDREN) : (WS_POPUP | WS_CLIPCHILDREN);
  DWORD const ex_style = desktop_transparent
      ? (WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW)
      : WS_EX_APPWINDOW;
  if (trans_changed) {
    if (!recreateHwnd(style, ex_style, x, y, w, h))
      return false;
  } else {
    DWORD cur_style = style | (was_visible ? WS_VISIBLE : 0);
    SetWindowLongPtrW(window_hwnd, GWL_STYLE, static_cast<LONG_PTR>(cur_style));
    SetWindowLongPtrW(window_hwnd, GWL_EXSTYLE, static_cast<LONG_PTR>(ex_style));
    SetWindowPos(window_hwnd, desktop_transparent ? HWND_TOPMOST : HWND_NOTOPMOST, x, y, w, h, SWP_FRAMECHANGED | SWP_NOACTIVATE);
  }

  if (windowed)
    tt::win::applyWindowDarkTitleBar(window_hwnd, dark_title_bar);

  RECT crc{};
  GetClientRect(window_hwnd, &crc);
  int const cw = std::max(1, static_cast<int>(crc.right - crc.left));
  int const ch = std::max(1, static_cast<int>(crc.bottom - crc.top));
  width_px = cw;
  height_px = ch;

  if (desktop_transparent) {
    swap_chain.reset();
    ensureLayeredSurface(cw, ch);
  } else {
    releaseLayeredSurface();
    if (swap_chain.width() == 0 || swap_chain.height() == 0) {
      if (!swap_chain.create(*gfx, window_hwnd, cw, ch))
        return false;
    } else if (swap_chain.width() != cw || swap_chain.height() != ch) {
      if (!swap_chain.resize(*gfx, cw, ch))
        return false;
    }
  }

  if (desktop_transparent) {
    ShowWindow(window_hwnd, SW_SHOWNOACTIVATE);
    SetWindowPos(window_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
  } else {
    ShowWindow(window_hwnd, SW_SHOW);
    SetWindowPos(window_hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    SetForegroundWindow(window_hwnd);
    SetFocus(window_hwnd);
  }
  return true;
}

void FullscreenWindow::hide() {
  if (window_hwnd && IsWindowVisible(window_hwnd)) {
    if (is_windowed && GetWindowRect(window_hwnd, &saved_windowed_rect))
      has_windowed_rect = true;
    ShowWindow(window_hwnd, SW_HIDE);
  }
  in_size_move = false;
  starfield_renderer.releaseTargets();
  scope_renderer.reset();
  offscreen_rt.Reset();
  offscreen_w = 0;
  offscreen_h = 0;
  releaseLayeredSurface();
  cover_d2d.Reset();
  cover_dirty = has_cover_decoded;
  swap_chain.reset();
  if (gfx)
    gfx->trim();
  TT_LOG_DEBUG(L"[Fullscreen] hide() released GPU targets and trimmed DXGI");
}

bool FullscreenWindow::isVisible() const {
  return window_hwnd && IsWindowVisible(window_hwnd) != FALSE;
}

void FullscreenWindow::setCoverBitmap(tt::win::DecodedBitmap const* decoded) {
  if (!decoded || decoded->width <= 0 || decoded->height <= 0 || decoded->pixels.empty()) {
    clearCoverBitmap();
    return;
  }
  cover_decoded = *decoded;
  has_cover_decoded = true;
  cover_dirty = true;
}

void FullscreenWindow::clearCoverBitmap() {
  cover_decoded = {};
  has_cover_decoded = false;
  cover_dirty = false;
  cover_d2d.Reset();
}

void FullscreenWindow::ensureCoverD2DBitmap(ID2D1DeviceContext* dc) {
  if (!dc || !has_cover_decoded || !cover_dirty)
    return;
  cover_d2d.Reset();
  D2D1_BITMAP_PROPERTIES props = D2D1::BitmapProperties(
      D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
  static_cast<ID2D1RenderTarget*>(dc)->CreateBitmap(
      D2D1::SizeU(
          static_cast<UINT32>(cover_decoded.width),
          static_cast<UINT32>(cover_decoded.height)),
      cover_decoded.pixels.data(),
      static_cast<UINT32>(cover_decoded.stride),
      &props,
      &cover_d2d);
  cover_dirty = false;
}

void FullscreenWindow::render(
    tt::visual::FullscreenLayout const& layout,
    tt::visual::VisualMode visual_mode,
    tt::skin::VisualColors const& colors,
    std::vector<float> const& bins,
    std::vector<float> const& peaks,
    bool peak_hold,
    std::vector<float> const& waveform_samples,
    float dt_sec,
    bool is_playing,
    bool is_paused,
    float scope_line_width,
    int render_scale_percent,
    int dream_logical_pixels,
    FullscreenLyricOptions const& lyric_opts) {
  if (!isVisible())
    return;

  // Transparent desktop lyrics mode: only active when no visual is drawn (LyricsOnly)
  if (desktop_transparent && !layout.draw_visual) {
    RECT wr{};
    GetWindowRect(window_hwnd, &wr);
    int const w = std::max(1, static_cast<int>(wr.right - wr.left));
    int const h = std::max(1, static_cast<int>(wr.bottom - wr.top));
    if (!ensureLayeredSurface(w, h) || !layered_rt)
      return;
    layered_rt->BeginDraw();
    // 1/255 alpha keeps the entire surface hit-testable for drag-seek & right-click while visually invisible
    layered_rt->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 1.0f / 255.0f));
    if (layout.draw_lyric) {
      drawLyricsLayer(layered_rt.Get(), layout, lyric_opts);
    } else {
      has_last_lyric_rect = false;
      last_lyric_count = 0;
    }
    layered_rt->EndDraw();

    POINT dst_pt{wr.left, wr.top};
    SIZE sz{w, h};
    POINT src_pt{0, 0};
    BLENDFUNCTION bf{};
    bf.BlendOp = AC_SRC_OVER;
    bf.SourceConstantAlpha = 255;
    bf.AlphaFormat = AC_SRC_ALPHA;
    UpdateLayeredWindow(window_hwnd, nullptr, &dst_pt, &sz, layered_dc, &src_pt, 0, &bf, ULW_ALPHA);
    return;
  }

  bool need_trim = false;
  if (!layout.draw_visual || visual_mode != VisualMode::Starfield) {
    if (starfield_renderer.hasTargets()) {
      starfield_renderer.releaseTargets();
      need_trim = true;
    }
  }
  if (!layout.draw_visual || visual_mode != VisualMode::Oscilloscope) {
    if (scope_renderer.hasTargets()) {
      scope_renderer.reset();
      need_trim = true;
    }
  }

  if (layout.draw_visual && visual_mode == VisualMode::Starfield) {
    D2D1_RECT_F const& vr = layout.visual_rect;
    float const vw = vr.right - vr.left;
    float const vh = vr.bottom - vr.top;
    if (vw > 1.0f && vh > 1.0f) {
      int rt_w = 0;
      int rt_h = 0;
      if (in_size_move && starfield_renderer.hasTargets()) {
        rt_w = starfield_renderer.renderWidth();
        rt_h = starfield_renderer.renderHeight();
      } else {
        float const req_scale = static_cast<float>(std::clamp(render_scale_percent, 20, 100)) * 0.01f;
        float const min_dim = std::min(vw, vh);
        float const effective_scale = std::min(std::max(10.0f / std::max(1.0f, min_dim), req_scale), 1.0f);
        rt_w = std::max(8, static_cast<int>(std::roundf(vw * effective_scale)));
        rt_h = std::max(8, static_cast<int>(std::roundf(vh * effective_scale)));
      }
      starfield_renderer.setMaxLogicalPixels(dream_logical_pixels);
      starfield_renderer.updateAndRender(rt_w, rt_h, dt_sec, is_playing, is_paused, bins, waveform_samples);
    }
  }

  ID2D1DeviceContext* dc = swap_chain.beginDraw();
  if (!dc)
    return;

  dc->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 1.0f));

  if (layout.draw_visual) {
    D2D1_RECT_F const& vr = layout.visual_rect;
    float const vw = vr.right - vr.left;
    float const vh = vr.bottom - vr.top;
    if (vw > 1.0f && vh > 1.0f) {
      if (visual_mode == VisualMode::Starfield) {
        if (offscreen_rt) {
          offscreen_rt.Reset();
          offscreen_w = 0;
          offscreen_h = 0;
          need_trim = true;
        }
        starfield_renderer.drawToDeviceContext(dc, vr);
      } else {
      float const req_scale = static_cast<float>(std::clamp(render_scale_percent, 20, 100)) * 0.01f;
      float const min_dim = std::min(vw, vh);
      float const effective_scale = std::min(std::max(10.0f / std::max(1.0f, min_dim), req_scale), 1.0f);

      int const rt_w = std::max(1, static_cast<int>(std::roundf(vw * effective_scale)));
      int const rt_h = std::max(1, static_cast<int>(std::roundf(vh * effective_scale)));
      bool const use_offscreen = (render_scale_percent < 100) && (rt_w < static_cast<int>(vw) || rt_h < static_cast<int>(vh));

      auto drawVisualInto = [&](ID2D1RenderTarget* target, D2D1_RECT_F const& target_rect) {
        float const tw = target_rect.right - target_rect.left;
        float const th = target_rect.bottom - target_rect.top;
        if (visual_mode == tt::visual::VisualMode::AlbumCover) {
          ensureCoverD2DBitmap(dc);
          if (cover_d2d) {
            D2D1_SIZE_F const csz = cover_d2d->GetSize();
            float const sc = std::min(tw / std::max(1.0f, csz.width), th / std::max(1.0f, csz.height));
            float const dw = csz.width * sc;
            float const dh = csz.height * sc;
            float const dx = target_rect.left + (tw - dw) * 0.5f;
            float const dy = target_rect.top + (th - dh) * 0.5f;
            target->PushAxisAlignedClip(target_rect, D2D1_ANTIALIAS_MODE_ALIASED);
            target->DrawBitmap(
                cover_d2d.Get(),
                D2D1::RectF(dx, dy, dx + dw, dy + dh),
                1.0f,
                D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
            target->PopAxisAlignedClip();
          }
        } else if (visual_mode == VisualMode::Oscilloscope) {
          float const fs_line_w = scope_line_width * (th / vh);
          scope_renderer.draw(target, target_rect, colors, waveform_samples, dt_sec, is_paused, fs_line_w, !in_size_move);
        } else if (visual_mode != VisualMode::Off) {
          tt::visual::drawSpectrumBars(target, target_rect, colors, bins, peaks, peak_hold, 0.0f);
        }
      };

      bool drawn = false;
      if (use_offscreen) {
        int const cur_w = (in_size_move && offscreen_rt && offscreen_w > 0) ? offscreen_w : rt_w;
        int const cur_h = (in_size_move && offscreen_rt && offscreen_h > 0) ? offscreen_h : rt_h;
        if (!offscreen_rt || offscreen_w != cur_w || offscreen_h != cur_h) {
          if (offscreen_rt)
            need_trim = true;
          offscreen_rt.Reset();
          offscreen_w = 0;
          offscreen_h = 0;
          HRESULT hr = dc->CreateCompatibleRenderTarget(
              D2D1::SizeF(static_cast<float>(cur_w), static_cast<float>(cur_h)),
              &offscreen_rt);
          if (SUCCEEDED(hr) && offscreen_rt) {
            offscreen_w = cur_w;
            offscreen_h = cur_h;
          }
        }
        if (offscreen_rt) {
          offscreen_rt->BeginDraw();
          offscreen_rt->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 1.0f));
          drawVisualInto(
              offscreen_rt.Get(),
              D2D1::RectF(0.0f, 0.0f, static_cast<float>(offscreen_w), static_cast<float>(offscreen_h)));
          if (SUCCEEDED(offscreen_rt->EndDraw())) {
            tt::win::ComPtr<ID2D1Bitmap> off_bmp;
            if (SUCCEEDED(offscreen_rt->GetBitmap(&off_bmp)) && off_bmp) {
              dc->DrawBitmap(
                  off_bmp.Get(),
                  vr,
                  1.0f,
                  D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
              drawn = true;
            }
          }
        }
      } else if (offscreen_rt) {
        offscreen_rt.Reset();
        offscreen_w = 0;
        offscreen_h = 0;
        need_trim = true;
      }

      if (!drawn)
        drawVisualInto(dc, vr);
      }
    }
  } else if (offscreen_rt) {
    offscreen_rt.Reset();
    offscreen_w = 0;
    offscreen_h = 0;
    need_trim = true;
  }

  if (layout.draw_lyric)
    drawLyricsLayer(dc, layout, lyric_opts);
  else
    has_last_lyric_rect = false;

  swap_chain.endDraw();
  if (need_trim && gfx) {
    gfx->trim();
    TT_LOG_DEBUG(L"[Fullscreen] render() trimmed DXGI after mode/target release (mode=%d, scale=%d%%)",
                 static_cast<int>(visual_mode), render_scale_percent);
  }
}

void FullscreenWindow::ensureLyricTextFormat(std::wstring const& family_csv, float px_size) {
  if (!gfx || !gfx->dwriteFactory())
    return;
  if (lyric_fmt && cached_lyric_font == family_csv && std::fabs(cached_lyric_px - px_size) < 0.1f)
    return;

  lyric_fmt.Reset();
  cached_lyric_font = family_csv;
  cached_lyric_px = px_size;

  IDWriteFactory3* dw = gfx->dwriteFactory();
  std::vector<std::wstring> families = tt::core::parseFontFamilyList(family_csv);
  std::wstring primary = families.empty() ? tt::core::kDefaultWin32Font : families.front();

  tt::win::ComPtr<IDWriteTextFormat> fmt;
  HRESULT hr = dw->CreateTextFormat(
      primary.c_str(),
      nullptr,
      DWRITE_FONT_WEIGHT_NORMAL,
      DWRITE_FONT_STYLE_NORMAL,
      DWRITE_FONT_STRETCH_NORMAL,
      px_size,
      L"zh-CN",
      fmt.GetAddressOf());
  if (FAILED(hr) || !fmt)
    return;

  fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
  fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

  tt::win::ComPtr<IDWriteFontFallbackBuilder> fb_builder;
  if (SUCCEEDED(dw->CreateFontFallbackBuilder(fb_builder.GetAddressOf())) && fb_builder) {
    static DWRITE_UNICODE_RANGE const kAllRange[] = {{0x0000, 0x10FFFF}};
    for (size_t i = 1; i < families.size(); ++i) {
      wchar_t const* fptr = families[i].c_str();
      fb_builder->AddMapping(kAllRange, 1, &fptr, 1);
    }
    for (size_t i = 0; i < tt::core::kDefaultFontChainCount; ++i) {
      wchar_t const* fptr = tt::core::kDefaultFontChain[i];
      fb_builder->AddMapping(kAllRange, 1, &fptr, 1);
    }
    tt::win::ComPtr<IDWriteFontFallback> sys_fb;
    if (SUCCEEDED(dw->GetSystemFontFallback(sys_fb.GetAddressOf())) && sys_fb)
      fb_builder->AddMappings(sys_fb.Get());
    tt::win::ComPtr<IDWriteFontFallback> fb;
    tt::win::ComPtr<IDWriteTextFormat1> fmt1;
    if (SUCCEEDED(fb_builder->CreateFontFallback(fb.GetAddressOf())) && fb &&
        SUCCEEDED(fmt.As(&fmt1)) && fmt1) {
      fmt1->SetFontFallback(fb.Get());
    }
  }

  lyric_fmt = std::move(fmt);
}

void FullscreenWindow::drawLyricsLayer(
    ID2D1RenderTarget* dc,
    tt::visual::FullscreenLayout const& layout,
    FullscreenLyricOptions const& opts) {
  if (!dc || !gfx || !gfx->dwriteFactory())
    return;

  D2D1_RECT_F const& lr = layout.lyric_rect;
  float const lw = lr.right - lr.left;
  float const lh = lr.bottom - lr.top;
  if (lw <= 4.0f || lh <= 4.0f)
    return;

  last_lyric_rect = {
      static_cast<LONG>(std::floor(lr.left)),
      static_cast<LONG>(std::floor(lr.top)),
      static_cast<LONG>(std::ceil(lr.right)),
      static_cast<LONG>(std::ceil(lr.bottom))};
  has_last_lyric_rect = true;
  last_lyric_count = opts.lyrics ? opts.lyrics->lines.size() : 0;

  bool const overlapping_visual = layout.draw_visual && detail::rectsEqual(layout.visual_rect, layout.lyric_rect);
  if (!overlapping_visual && !opts.transparent) {
    tt::win::ComPtr<ID2D1SolidColorBrush> bg_br;
    dc->CreateSolidColorBrush(detail::fsArgbColor(opts.color_bg, 1.0f), bg_br.GetAddressOf());
    if (bg_br)
      dc->FillRectangle(lr, bg_br.Get());
  }

  int const dpi = window_hwnd ? tt::win::windowDpi(window_hwnd) : 96;
  float const dpi_scale = static_cast<float>(dpi) / 96.0f;

  auto drawLyricsInto = [&](ID2D1RenderTarget* target, D2D1_RECT_F const& tr, float scale) {
    float const tw = tr.right - tr.left;
    float const th = tr.bottom - tr.top;
    float const base_px = std::max(4.0f, static_cast<float>(std::clamp(opts.font_size, 12, 96)) * dpi_scale * scale);
    ensureLyricTextFormat(opts.font_family, base_px);
    if (!lyric_fmt)
      return;

    DWRITE_TEXT_ALIGNMENT const dalign =
        (opts.align == 0) ? DWRITE_TEXT_ALIGNMENT_LEADING
                          : ((opts.align == 2) ? DWRITE_TEXT_ALIGNMENT_TRAILING : DWRITE_TEXT_ALIGNMENT_CENTER);
    lyric_fmt->SetTextAlignment(dalign);

    float const pad_x = std::max(2.0f, tw * 0.04f);
    float const usable_w = std::max(8.0f, tw - pad_x * 2.0f);
    float const row_h = std::max(6.0f, base_px * 1.38f + static_cast<float>(std::clamp(opts.line_space, 0, 64)) * dpi_scale * scale);
    float const center_y = tr.top + th * 0.5f;

    float fade_frac = 0.0f;
    if (opts.fade_mode == 1) fade_frac = 1.0f / 16.0f;
    else if (opts.fade_mode == 2) fade_frac = 1.0f / 8.0f;
    else if (opts.fade_mode == 3) fade_frac = 1.0f / 4.0f;

    auto drawSingleLine = [&](std::wstring const& text, float y_top, std::uint32_t col_base, bool do_karaoke, float prog) {
      if (text.empty())
        return;

      IDWriteFactory3* dw = gfx->dwriteFactory();
      tt::win::ComPtr<IDWriteTextLayout> tl;
      if (FAILED(dw->CreateTextLayout(
              text.c_str(),
              static_cast<UINT32>(text.size()),
              lyric_fmt.Get(),
              usable_w,
              row_h,
              tl.GetAddressOf())) || !tl)
        return;

      DWRITE_TEXT_METRICS tm{};
      tl->GetMetrics(&tm);
      if (opts.auto_font && tm.widthIncludingTrailingWhitespace > usable_w && tm.widthIncludingTrailingWhitespace > 1.0f) {
        float const fit_px = std::max(4.0f, base_px * (usable_w / tm.widthIncludingTrailingWhitespace) * 0.98f);
        DWRITE_TEXT_RANGE const all_range{0, static_cast<UINT32>(text.size())};
        tl->SetFontSize(fit_px, all_range);
        tl->GetMetrics(&tm);
      }

      float const draw_x = tr.left + pad_x;
      tt::win::ComPtr<ID2D1SolidColorBrush> base_br;
      target->CreateSolidColorBrush(detail::fsArgbColor(col_base, 1.0f), base_br.GetAddressOf());
      if (base_br)
        target->DrawTextLayout(D2D1::Point2F(draw_x, y_top), tl.Get(), base_br.Get());

      if (do_karaoke && prog > 0.001f) {
        float const text_w = std::max(1.0f, tm.widthIncludingTrailingWhitespace);
        float line_left = draw_x;
        if (opts.align == 1) line_left = draw_x + (usable_w - text_w) * 0.5f;
        else if (opts.align == 2) line_left = draw_x + (usable_w - text_w);
        float const played_w = text_w * std::clamp(prog, 0.0f, 1.0f);
        D2D1_RECT_F const clip_rc = D2D1::RectF(line_left, y_top, line_left + played_w, y_top + row_h);
        tt::win::ComPtr<ID2D1SolidColorBrush> hi_br;
        target->CreateSolidColorBrush(detail::fsArgbColor(opts.color_hilight, 1.0f), hi_br.GetAddressOf());
        if (hi_br) {
          target->PushAxisAlignedClip(clip_rc, D2D1_ANTIALIAS_MODE_ALIASED);
          target->DrawTextLayout(D2D1::Point2F(draw_x, y_top), tl.Get(), hi_br.Get());
          target->PopAxisAlignedClip();
        }
      }
    };

    target->PushAxisAlignedClip(tr, D2D1_ANTIALIAS_MODE_ALIASED);

    tt::win::ComPtr<ID2D1LinearGradientBrush> mask_brush;
    bool pushed_fade_layer = false;
    if (fade_frac > 0.0f && opts.lyrics && !opts.lyrics->empty()) {
      D2D1_GRADIENT_STOP const stops[4] = {
          {0.0f, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.0f)},
          {fade_frac, D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f)},
          {1.0f - fade_frac, D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f)},
          {1.0f, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.0f)},
      };
      tt::win::ComPtr<ID2D1GradientStopCollection> stop_col;
      if (SUCCEEDED(target->CreateGradientStopCollection(stops, 4, stop_col.GetAddressOf())) && stop_col) {
        if (SUCCEEDED(target->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(
                    D2D1::Point2F(tr.left, tr.top),
                    D2D1::Point2F(tr.left, tr.bottom)),
                stop_col.Get(),
                mask_brush.GetAddressOf())) && mask_brush) {
          D2D1_LAYER_PARAMETERS lp = D2D1::LayerParameters(
              tr,
              nullptr,
              D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
              D2D1::IdentityMatrix(),
              1.0f,
              mask_brush.Get());
          target->PushLayer(lp, nullptr);
          pushed_fade_layer = true;
        }
      }
    }

    if (!opts.lyrics || opts.lyrics->empty()) {
      if (!opts.fallback_text.empty())
        drawSingleLine(opts.fallback_text, center_y - row_h * 0.5f, opts.color_text, false, 0.0f);
    } else {
      auto const& lines = opts.lyrics->lines;
      std::optional<size_t> const cur_opt = opts.lyrics->lineAt(opts.pos_us, opts.advance_us);
      float const base_px_disp = std::max(4.0f, static_cast<float>(std::clamp(opts.font_size, 12, 96)) * dpi_scale);
      last_lyric_row_h = std::max(6.0f, base_px_disp * 1.38f + static_cast<float>(std::clamp(opts.line_space, 0, 64)) * dpi_scale);

      double scroll_row = 0.0;
      double cur_prog = 0.0;
      std::optional<size_t> display_cur = cur_opt;
      if (dragging_lyric && last_lyric_row_h > 1.0f && !lines.empty()) {
        double const dragged = lyric_drag_base_row - static_cast<double>(lyric_drag_offset_px) / static_cast<double>(last_lyric_row_h);
        scroll_row = std::clamp(dragged, 0.0, static_cast<double>(lines.size() - 1));
        size_t const idx = static_cast<size_t>(std::floor(scroll_row));
        double const frac = scroll_row - static_cast<double>(idx);
        display_cur = static_cast<size_t>(std::llround(scroll_row));
        std::int64_t const start_us = lines[idx].time_us;
        std::int64_t const end_us = opts.lyrics->lineEndUs(idx);
        std::int64_t const query_us = start_us + static_cast<std::int64_t>(std::llround(frac * static_cast<double>(std::max<std::int64_t>(0, end_us - start_us))));
        lyric_drag_target_us = std::max<std::int64_t>(0, query_us - opts.lyrics->offset_us - opts.advance_us);
      } else if (cur_opt.has_value()) {
        cur_prog = opts.lyrics->lineProgress(*cur_opt, opts.pos_us, opts.advance_us);
        scroll_row = static_cast<double>(*cur_opt) + cur_prog;
        lyric_drag_base_row = scroll_row;
      } else {
        lyric_drag_base_row = 0.0;
      }

      float const base_y = center_y - static_cast<float>(scroll_row) * row_h - row_h * 0.5f;
      int const first_vis = std::max(0, static_cast<int>(std::floor((tr.top - row_h - base_y) / row_h)));
      int const last_vis = std::min(
          static_cast<int>(lines.size()) - 1,
          static_cast<int>(std::ceil((tr.bottom + row_h - base_y) / row_h)));

      std::int64_t const query_us = opts.pos_us + opts.lyrics->offset_us + opts.advance_us;
      constexpr std::int64_t kFadeUs = 500000LL;

      for (int i = first_vis; i <= last_vis; ++i) {
        float const y_top = base_y + static_cast<float>(i) * row_h;
        bool const is_cur = display_cur.has_value() && (static_cast<size_t>(i) == *display_cur);
        if (is_cur) {
          if (!dragging_lyric && opts.karaoke)
            drawSingleLine(lines[static_cast<size_t>(i)].text, y_top, opts.color_text, true, static_cast<float>(cur_prog));
          else
            drawSingleLine(lines[static_cast<size_t>(i)].text, y_top, opts.color_hilight, false, 0.0f);
          continue;
        }

        std::uint32_t col = opts.color_text;
        bool use_lerp = false;
        float lerp_t = 0.0f;
        if (opts.fade_current && cur_opt.has_value()) {
          size_t const act = *cur_opt;
          std::int64_t const start_us = lines[act].time_us;
          std::int64_t const end_us = opts.lyrics->lineEndUs(act);
          if (static_cast<size_t>(i) + 1 == act) {
            std::int64_t const elapsed = query_us - start_us;
            if (elapsed >= 0 && elapsed < kFadeUs) {
              use_lerp = true;
              lerp_t = static_cast<float>(elapsed) / static_cast<float>(kFadeUs);
            }
          } else if (!opts.karaoke && static_cast<size_t>(i) == act + 1) {
            std::int64_t const rem = end_us - query_us;
            if (rem >= 0 && rem < kFadeUs) {
              use_lerp = true;
              lerp_t = static_cast<float>(rem) / static_cast<float>(kFadeUs);
            }
          }
        }

        if (use_lerp) {
          IDWriteFactory3* dw = gfx->dwriteFactory();
          tt::win::ComPtr<IDWriteTextLayout> tl;
          std::wstring const& text = lines[static_cast<size_t>(i)].text;
          if (!text.empty() && SUCCEEDED(dw->CreateTextLayout(
                  text.c_str(), static_cast<UINT32>(text.size()), lyric_fmt.Get(), usable_w, row_h, tl.GetAddressOf())) && tl) {
            DWRITE_TEXT_METRICS tm{};
            tl->GetMetrics(&tm);
            if (opts.auto_font && tm.widthIncludingTrailingWhitespace > usable_w && tm.widthIncludingTrailingWhitespace > 1.0f) {
              float const fit_px = std::max(4.0f, base_px * (usable_w / tm.widthIncludingTrailingWhitespace) * 0.98f);
              DWRITE_TEXT_RANGE const all_range{0, static_cast<UINT32>(text.size())};
              tl->SetFontSize(fit_px, all_range);
            }
            tt::win::ComPtr<ID2D1SolidColorBrush> br;
            target->CreateSolidColorBrush(detail::fsLerpColor(opts.color_hilight, opts.color_text, lerp_t, 1.0f), br.GetAddressOf());
            if (br)
              target->DrawTextLayout(D2D1::Point2F(tr.left + pad_x, y_top), tl.Get(), br.Get());
          }
        } else {
          drawSingleLine(lines[static_cast<size_t>(i)].text, y_top, col, false, 0.0f);
        }
      }
    }

    if (pushed_fade_layer)
      target->PopLayer();

    // Draw crisp horizontal guide line and target timestamp when dragging lyrics.
    if (dragging_lyric && opts.lyrics && !opts.lyrics->empty()) {
      tt::win::ComPtr<ID2D1SolidColorBrush> guide_br;
      target->CreateSolidColorBrush(detail::fsArgbColor(opts.color_hilight, 0.9f), guide_br.GetAddressOf());
      if (guide_br) {
        float const y_line = std::floor(center_y) + 0.5f;
        float const tick_h = std::max(2.0f, 3.0f * dpi_scale * scale);
        float const x_l = tr.left + 1.0f;
        float const x_r = tr.right - 1.0f;
        target->DrawLine(D2D1::Point2F(x_l, y_line), D2D1::Point2F(x_r, y_line), guide_br.Get(), 1.0f);
        target->DrawLine(D2D1::Point2F(x_l, y_line - tick_h), D2D1::Point2F(x_l, y_line + tick_h), guide_br.Get(), 1.0f);
        target->DrawLine(D2D1::Point2F(x_r, y_line - tick_h), D2D1::Point2F(x_r, y_line + tick_h), guide_br.Get(), 1.0f);

        std::int64_t const total_sec = std::max<std::int64_t>(0, lyric_drag_target_us / 1000000LL);
        std::int64_t const mins = total_sec / 60;
        std::int64_t const secs = total_sec % 60;
        wchar_t tbuf[32]{};
        swprintf_s(tbuf, L"%lld:%02lld", static_cast<long long>(mins), static_cast<long long>(secs));
        float const box_w = std::max(16.0f, (x_r - 2.0f) - x_l);
        tt::win::ComPtr<IDWriteTextLayout> time_tl;
        if (lyric_fmt &&
            SUCCEEDED(gfx->dwriteFactory()->CreateTextLayout(
                tbuf, static_cast<UINT32>(wcslen(tbuf)), lyric_fmt.Get(),
                box_w, std::max(16.0f, base_px * 2.0f), time_tl.GetAddressOf())) &&
            time_tl) {
          time_tl->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
          time_tl->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
          time_tl->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
          target->DrawTextLayout(D2D1::Point2F(x_l, y_line + 2.0f), time_tl.Get(), guide_br.Get());
        }
      }
    }

    target->PopAxisAlignedClip();
  };

  drawLyricsInto(dc, lr, 1.0f);
}

LRESULT CALLBACK FullscreenWindow::wndProcSetup(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
  if (msg == WM_NCCREATE) {
    auto const* cs = reinterpret_cast<CREATESTRUCTW const*>(lparam);
    auto* self = static_cast<FullscreenWindow*>(cs->lpCreateParams);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(wndProcThunk));
    self->window_hwnd = hwnd;
    return self->wndProc(msg, wparam, lparam);
  }
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

LRESULT CALLBACK FullscreenWindow::wndProcThunk(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
  auto* self = reinterpret_cast<FullscreenWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  if (self)
    return self->wndProc(msg, wparam, lparam);
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

LRESULT FullscreenWindow::wndProc(UINT msg, WPARAM wparam, LPARAM lparam) {
  switch (msg) {
    case WM_NCCALCSIZE:
      if (is_windowed && wparam == TRUE)
        return 0;
      break;
    case WM_NCHITTEST:
      if (desktop_transparent)
        return HTTRANSPARENT;
      if (is_windowed) {
        LRESULT const base = DefWindowProcW(window_hwnd, msg, wparam, lparam);
        if (base == HTCLIENT) {
          POINT pt{static_cast<short>(LOWORD(lparam)), static_cast<short>(HIWORD(lparam))};
          RECT rc{};
          GetWindowRect(window_hwnd, &rc);
          constexpr int kBorder = 6;
          bool const left = (pt.x >= rc.left && pt.x < rc.left + kBorder);
          bool const right = (pt.x < rc.right && pt.x >= rc.right - kBorder);
          bool const top = (pt.y >= rc.top && pt.y < rc.top + kBorder);
          bool const bottom = (pt.y < rc.bottom && pt.y >= rc.bottom - kBorder);
          if (top && left) return HTTOPLEFT;
          if (top && right) return HTTOPRIGHT;
          if (bottom && left) return HTBOTTOMLEFT;
          if (bottom && right) return HTBOTTOMRIGHT;
          if (left) return HTLEFT;
          if (right) return HTRIGHT;
          if (top) return HTTOP;
          if (bottom) return HTBOTTOM;
        }
        return base;
      }
      break;
    case WM_GETMINMAXINFO:
      if (is_windowed) {
        auto* mmi = reinterpret_cast<MINMAXINFO*>(lparam);
        mmi->ptMinTrackSize.x = 320;
        mmi->ptMinTrackSize.y = 240;
        return 0;
      }
      break;
    case WM_SIZE:
      if (wparam != SIZE_MINIMIZED && gfx && (desktop_transparent || swap_chain.width() > 0)) {
        int const cw = static_cast<int>(LOWORD(lparam));
        int const ch = static_cast<int>(HIWORD(lparam));
        if (cw > 0 && ch > 0 && (cw != width_px || ch != height_px)) {
          width_px = cw;
          height_px = ch;
          if (!desktop_transparent)
            swap_chain.resize(*gfx, cw, ch);
          if (delegate)
            delegate->onFullscreenPaintRequest();
        }
      }
      return 0;
    case WM_NCLBUTTONDOWN:
      if (is_windowed &&
          (wparam == HTCAPTION || (wparam >= HTLEFT && wparam <= HTBOTTOMRIGHT))) {
        bool const is_resize_hit = (wparam >= HTLEFT && wparam <= HTBOTTOMRIGHT);
        if (is_resize_hit)
          in_size_move = true;
        SetTimer(window_hwnd, 100, frame_interval_ms, nullptr);
        LRESULT const res = DefWindowProcW(window_hwnd, msg, wparam, lparam);
        KillTimer(window_hwnd, 100);
        if (in_size_move) {
          in_size_move = false;
          if (gfx)
            gfx->trim();
          if (delegate)
            delegate->onFullscreenPaintRequest();
        }
        return res;
      }
      break;
    case WM_ENTERSIZEMOVE:
      in_size_move = true;
      SetTimer(window_hwnd, 100, frame_interval_ms, nullptr);
      return 0;
    case WM_EXITSIZEMOVE:
      in_size_move = false;
      KillTimer(window_hwnd, 100);
      if (gfx)
        gfx->trim();
      TT_LOG_DEBUG(L"[Fullscreen] WM_EXITSIZEMOVE final=%dx%d", width_px, height_px);
      if (delegate)
        delegate->onFullscreenPaintRequest();
      return 0;
    case WM_TIMER:
      if (wparam == 100 && delegate) {
        delegate->onFullscreenTimerTick();
        return 0;
      }
      break;
    case WM_CLOSE:
      if (delegate)
        delegate->onFullscreenExitRequest();
      return 0;
    case WM_ERASEBKGND:
      return 1;
    case WM_PAINT: {
      PAINTSTRUCT ps{};
      BeginPaint(window_hwnd, &ps);
      EndPaint(window_hwnd, &ps);
      if (delegate)
        delegate->onFullscreenPaintRequest();
      return 0;
    }
    case WM_KEYDOWN:
      if (wparam == VK_ESCAPE && delegate) {
        delegate->onFullscreenExitRequest();
        return 0;
      }
      break;
    case WM_LBUTTONDOWN: {
      lbutton_down = true;
      dragging_lyric = false;
      lyric_drag_start_y = static_cast<short>(HIWORD(lparam));
      lyric_drag_offset_px = 0;
      SetCapture(window_hwnd);
      return 0;
    }
    case WM_RBUTTONDOWN: {
      rbutton_down = true;
      dragging_window = false;
      if (is_windowed) {
        GetCursorPos(&drag_start_cursor);
        GetWindowRect(window_hwnd, &drag_start_rect);
      }
      SetCapture(window_hwnd);
      return 0;
    }
    case WM_MOUSEMOVE: {
      if (rbutton_down && is_windowed) {
        POINT cur{};
        GetCursorPos(&cur);
        int const dx = cur.x - drag_start_cursor.x;
        int const dy = cur.y - drag_start_cursor.y;
        int const drag_thresh = std::max(1, MulDiv(3, tt::win::windowDpi(window_hwnd), 96));
        if (!dragging_window && (std::abs(dx) > drag_thresh || std::abs(dy) > drag_thresh))
          dragging_window = true;
        if (dragging_window) {
          SetWindowPos(
              window_hwnd,
              nullptr,
              drag_start_rect.left + dx,
              drag_start_rect.top + dy,
              0,
              0,
              SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        return 0;
      }
      if (lbutton_down && has_last_lyric_rect && last_lyric_count > 0) {
        int const cur_y = static_cast<short>(HIWORD(lparam));
        int const dy = cur_y - lyric_drag_start_y;
        int const drag_thresh = std::max(1, MulDiv(4, tt::win::windowDpi(window_hwnd), 96));
        if (!dragging_lyric && std::abs(dy) > drag_thresh) {
          dragging_lyric = true;
          SetCursor(LoadCursorW(nullptr, IDC_HAND));
        }
        if (dragging_lyric) {
          lyric_drag_offset_px = dy;
          if (delegate)
            delegate->onFullscreenPaintRequest();
        }
        return 0;
      }
      break;
    }
    case WM_LBUTTONUP: {
      if (lbutton_down) {
        bool const was_drag = dragging_lyric;
        lbutton_down = false;
        dragging_lyric = false;
        lyric_drag_offset_px = 0;
        if (GetCapture() == window_hwnd)
          ReleaseCapture();
        SetCursor(LoadCursorW(nullptr, IDC_ARROW));
        if (was_drag && delegate && last_lyric_count > 0 && last_lyric_row_h > 1.0f) {
          delegate->onFullscreenLyricSeek(lyric_drag_target_us);
        } else if (!was_drag && delegate) {
          delegate->onFullscreenCycleVisual();
        }
        return 0;
      }
      if (delegate) {
        delegate->onFullscreenCycleVisual();
        return 0;
      }
      break;
    }
    case WM_RBUTTONUP: {
      bool const was_win_drag = dragging_window;
      rbutton_down = false;
      dragging_window = false;
      if (GetCapture() == window_hwnd)
        ReleaseCapture();
      if (!was_win_drag && delegate) {
        POINT pt{};
        GetCursorPos(&pt);
        delegate->onFullscreenContextMenu(pt);
      }
      return 0;
    }
    case WM_SETCURSOR:
      if (LOWORD(lparam) == HTCLIENT) {
        SetCursor(LoadCursorW(nullptr, dragging_lyric ? IDC_HAND : IDC_ARROW));
        return TRUE;
      }
      break;
    case WM_CAPTURECHANGED:
      lbutton_down = false;
      rbutton_down = false;
      dragging_window = false;
      dragging_lyric = false;
      lyric_drag_offset_px = 0;
      SetCursor(LoadCursorW(nullptr, IDC_ARROW));
      break;
    case WM_DESTROY:
      starfield_renderer.shutdown();
      scope_renderer.reset();
      offscreen_rt.Reset();
      offscreen_w = 0;
      offscreen_h = 0;
      cover_d2d.Reset();
      swap_chain.reset();
      window_hwnd = nullptr;
      return 0;
  }
  return DefWindowProcW(window_hwnd, msg, wparam, lparam);
}

} // namespace tt::app
