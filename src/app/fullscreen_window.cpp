#include "app/fullscreen_window.hpp"
#include "skin_viewer/resource_ids.hpp"
#include "visual/spectrum.hpp"
#include "win/theme.hpp"

#include <algorithm>
#include <cmath>

namespace tt::app {
using VisualMode = tt::visual::VisualMode;
namespace detail {

wchar_t const* const kFullscreenClassName = L"TTPlayerRebuildFullscreenWindow";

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
  cover_d2d.Reset();
  swap_chain.reset();
  if (window_hwnd) {
    DestroyWindow(window_hwnd);
    window_hwnd = nullptr;
  }
}

bool FullscreenWindow::show(HMONITOR monitor, bool windowed, bool dark_title_bar) {
  if (!window_hwnd || !gfx)
    return false;

  MONITORINFO mi{};
  mi.cbSize = sizeof(mi);
  if (!GetMonitorInfoW(monitor, &mi))
    return false;

  bool const was_visible = (IsWindowVisible(window_hwnd) != FALSE);
  if (was_visible && is_windowed && !windowed) {
    if (GetWindowRect(window_hwnd, &saved_windowed_rect))
      has_windowed_rect = true;
  }

  is_windowed = windowed;

  DWORD style = windowed ? (WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN) : (WS_POPUP | WS_CLIPCHILDREN);
  if (was_visible)
    style |= WS_VISIBLE;
  SetWindowLongPtrW(window_hwnd, GWL_STYLE, static_cast<LONG_PTR>(style));

  DWORD ex_style = windowed ? WS_EX_APPWINDOW : WS_EX_APPWINDOW;
  SetWindowLongPtrW(window_hwnd, GWL_EXSTYLE, static_cast<LONG_PTR>(ex_style));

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
    x = static_cast<int>(mi.rcMonitor.left);
    y = static_cast<int>(mi.rcMonitor.top);
    w = std::max(1, static_cast<int>(mi.rcMonitor.right - mi.rcMonitor.left));
    h = std::max(1, static_cast<int>(mi.rcMonitor.bottom - mi.rcMonitor.top));
  }

  SetWindowPos(
      window_hwnd,
      HWND_TOP,
      x,
      y,
      w,
      h,
      SWP_FRAMECHANGED | SWP_NOACTIVATE);

  if (windowed)
    tt::win::applyWindowDarkTitleBar(window_hwnd, dark_title_bar);

  RECT crc{};
  GetClientRect(window_hwnd, &crc);
  int const cw = std::max(1, static_cast<int>(crc.right - crc.left));
  int const ch = std::max(1, static_cast<int>(crc.bottom - crc.top));
  width_px = cw;
  height_px = ch;

  if (swap_chain.width() == 0 || swap_chain.height() == 0) {
    if (!swap_chain.create(*gfx, window_hwnd, cw, ch))
      return false;
  } else if (swap_chain.width() != cw || swap_chain.height() != ch) {
    if (!swap_chain.resize(*gfx, cw, ch))
      return false;
  }

  ShowWindow(window_hwnd, SW_SHOW);
  SetForegroundWindow(window_hwnd);
  SetFocus(window_hwnd);
  return true;
}

void FullscreenWindow::hide() {
  if (window_hwnd && IsWindowVisible(window_hwnd)) {
    if (is_windowed && GetWindowRect(window_hwnd, &saved_windowed_rect))
      has_windowed_rect = true;
    ShowWindow(window_hwnd, SW_HIDE);
  }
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
    bool is_paused,
    float scope_line_width,
    int render_scale_percent,
    int dream_logical_pixels) {
  if (!isVisible())
    return;

  if (layout.draw_visual && visual_mode == VisualMode::Starfield) {
    D2D1_RECT_F const& vr = layout.visual_rect;
    float const vw = vr.right - vr.left;
    float const vh = vr.bottom - vr.top;
    if (vw > 1.0f && vh > 1.0f) {
      float const req_scale = static_cast<float>(std::clamp(render_scale_percent, 5, 100)) * 0.01f;
      float const min_dim = std::min(vw, vh);
      float const effective_scale = std::min(std::max(10.0f / std::max(1.0f, min_dim), req_scale), 1.0f);
      int const rt_w = std::max(8, static_cast<int>(std::roundf(vw * effective_scale)));
      int const rt_h = std::max(8, static_cast<int>(std::roundf(vh * effective_scale)));
      bool const is_playing = !is_paused && !bins.empty();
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
        starfield_renderer.drawToDeviceContext(dc, vr);
      } else {
      float const req_scale = static_cast<float>(std::clamp(render_scale_percent, 5, 100)) * 0.01f;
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
          scope_renderer.draw(target, target_rect, colors, waveform_samples, dt_sec, is_paused, fs_line_w);
        } else if (visual_mode != VisualMode::Off) {
          tt::visual::drawSpectrumBars(target, target_rect, colors, bins, peaks, peak_hold, 0.0f);
        }
      };

      bool drawn = false;
      if (use_offscreen) {
        if (!offscreen_rt || offscreen_w != rt_w || offscreen_h != rt_h) {
          offscreen_rt.Reset();
          offscreen_w = 0;
          offscreen_h = 0;
          HRESULT hr = dc->CreateCompatibleRenderTarget(
              D2D1::SizeF(static_cast<float>(rt_w), static_cast<float>(rt_h)),
              &offscreen_rt);
          if (SUCCEEDED(hr) && offscreen_rt) {
            offscreen_w = rt_w;
            offscreen_h = rt_h;
          }
        }
        if (offscreen_rt) {
          offscreen_rt->BeginDraw();
          offscreen_rt->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 1.0f));
          drawVisualInto(
              offscreen_rt.Get(),
              D2D1::RectF(0.0f, 0.0f, static_cast<float>(rt_w), static_cast<float>(rt_h)));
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
      }

      if (!drawn)
        drawVisualInto(dc, vr);
      }
    }
  }

  // layout.draw_lyric: M3 将在此接入全屏歌词渲染层；M2.5 阶段留空（分屏时保留黑底，重叠时不覆盖视觉）

  swap_chain.endDraw();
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
    case WM_GETMINMAXINFO:
      if (is_windowed) {
        auto* mmi = reinterpret_cast<MINMAXINFO*>(lparam);
        mmi->ptMinTrackSize.x = 320;
        mmi->ptMinTrackSize.y = 240;
        return 0;
      }
      break;
    case WM_SIZE:
      if (wparam != SIZE_MINIMIZED && gfx && swap_chain.width() > 0) {
        int const cw = static_cast<int>(LOWORD(lparam));
        int const ch = static_cast<int>(HIWORD(lparam));
        if (cw > 0 && ch > 0 && (cw != width_px || ch != height_px)) {
          width_px = cw;
          height_px = ch;
          swap_chain.resize(*gfx, cw, ch);
          if (delegate)
            delegate->onFullscreenPaintRequest();
        }
      }
      return 0;
    case WM_ENTERSIZEMOVE:
      SetTimer(window_hwnd, 100, frame_interval_ms, nullptr);
      return 0;
    case WM_EXITSIZEMOVE:
      KillTimer(window_hwnd, 100);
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
    case WM_LBUTTONUP:
      if (delegate) {
        delegate->onFullscreenCycleVisual();
        return 0;
      }
      break;
    case WM_RBUTTONUP:
      if (delegate) {
        POINT pt{};
        GetCursorPos(&pt);
        delegate->onFullscreenContextMenu(pt);
        return 0;
      }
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
