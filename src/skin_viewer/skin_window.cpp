#include "skin_viewer/skin_window.hpp"
#include "skin_viewer/resource_ids.hpp"
#include "win/dpi.hpp"
#include "win/wic_decoder.hpp"

#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace tt::viewer {

namespace detail {

static wchar_t const* kSkinHostClassName = L"TTPlayer.SkinHostWindow";

enum ContextMenuCmd {
  CmdOpenSkin = 40001,
  CmdOpenConsole = 40002,
  CmdExit = 40003
};

static bool rectsAreDocked(RECT const& a, RECT const& b, int tol) {
  bool const x_overlap = a.left < b.right + tol && a.right > b.left - tol;
  bool const y_overlap = a.top < b.bottom + tol && a.bottom > b.top - tol;
  bool const touch_h = (std::abs(a.right - b.left) <= tol || std::abs(a.left - b.right) <= tol) && y_overlap;
  bool const touch_v = (std::abs(a.bottom - b.top) <= tol || std::abs(a.top - b.bottom) <= tol) && x_overlap;
  return touch_h || touch_v;
}

} // namespace detail

SkinHostWindow::~SkinHostWindow() {
  destroy();
}

void SkinHostWindow::registerClass(HINSTANCE instance_in) {
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = wndProc;
  wc.hInstance = instance_in;
  wc.hIcon = LoadIconW(instance_in, MAKEINTRESOURCEW(TT_IDR_APP_ICON));
  wc.hIconSm = static_cast<HICON>(LoadImageW(
      instance_in, MAKEINTRESOURCEW(TT_IDR_APP_ICON), IMAGE_ICON,
      GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.lpszClassName = detail::kSkinHostClassName;
  RegisterClassExW(&wc);
}

bool SkinHostWindow::create(
    HINSTANCE instance_in,
    tt::render::GraphicsContext& gfxin,
    tt::skin::SkinWindowKind window_kindin,
    HostCallbacks callbacksin) {
  gfx = &gfxin;
  window_kind = window_kindin;
  callbacks = std::move(callbacksin);

  DWORD const ex_style = WS_EX_LAYERED | (window_kind == tt::skin::SkinWindowKind::Player ? 0 : WS_EX_TOOLWINDOW);
  window_hwnd = CreateWindowExW(
      ex_style,
      detail::kSkinHostClassName,
      L"千千静听",
      WS_POPUP,
      CW_USEDEFAULT,
      CW_USEDEFAULT,
      320,
      140,
      nullptr,
      nullptr,
      instance_in,
      this);
  return window_hwnd != nullptr;
}

void SkinHostWindow::destroy() {
  target.reset();
  if (window_hwnd) {
    DestroyWindow(window_hwnd);
    window_hwnd = nullptr;
  }
}

void SkinHostWindow::setModel(
    tt::skin::SkinModel const* modelin,
    tt::render::SkinBitmapSet* bitmapsin) {
  model = modelin;
  bitmaps = bitmapsin;
  skin_win = model ? model->findWindow(window_kind) : nullptr;
  rebuildControls();
  updateWindowSizeForDpi();
  redraw();
}

void SkinHostWindow::setVisible(bool visiblein) {
  visible = visiblein;
  if (!window_hwnd)
    return;
  if (visible && skin_win) {
    ShowWindow(window_hwnd, SW_SHOWNA);
    redraw();
  } else {
    ShowWindow(window_hwnd, SW_HIDE);
  }
}

bool SkinHostWindow::isVisible() const {
  return visible && skin_win != nullptr;
}

void SkinHostWindow::setUserScale(float scale_in) {
  user_scale = scale_in;
  updateWindowSizeForDpi();
  redraw();
}

void SkinHostWindow::setTextMode(tt::render::SampleTextMode mode_in) {
  render_state.text_mode = mode_in;
  redraw();
}

void SkinHostWindow::setShowHitBoxes(bool show_in) {
  render_state.show_hit_boxes = show_in;
  redraw();
}

void SkinHostWindow::setPlaying(bool playing_in) {
  render_state.is_playing = playing_in;
  redraw();
}

HWND SkinHostWindow::hwnd() const {
  return window_hwnd;
}

tt::skin::SkinWindowKind SkinHostWindow::kind() const {
  return window_kind;
}

tt::core::SizeI SkinHostWindow::designSize() const {
  if (!skin_win || !bitmaps)
    return {320, 140};
  return tt::render::SkinRenderer::resolveDesignSize(*skin_win, *bitmaps);
}

void SkinHostWindow::rebuildControls() {
  controls.clear();
  active_control_idx = -1;
  render_state.button_states.clear();
  if (!skin_win)
    return;

  for (auto const& ctrl : skin_win->controls) {
    if (ctrl.bounds.empty())
      continue;
    if (ctrl.type == tt::skin::SkinControlType::Button) {
      ControlBinding b;
      b.tag = ctrl.tag;
      b.is_slider = false;
      b.button = tt::core::ButtonController(ctrl.bounds, ctrl.command);
      controls.push_back(std::move(b));
    } else if (ctrl.type == tt::skin::SkinControlType::Slider) {
      ControlBinding b;
      b.tag = ctrl.tag;
      b.is_slider = true;
      bool const commit_release = (ctrl.tag == L"progress");
      b.slider = tt::core::SliderController(ctrl.bounds, ctrl.command, commit_release);
      float thumb_ext = 0.0f;
      if (bitmaps && !ctrl.thumb_image.empty()) {
        tt::core::SizeI const tsz = bitmaps->getImageSize(ctrl.thumb_image);
        thumb_ext = ctrl.vertical ? static_cast<float>(tsz.height)
                                  : static_cast<float>(tsz.width) / 4.0f;
      }
      b.slider.setVertical(ctrl.vertical, thumb_ext);
      b.slider.setValue(0.35f);
      render_state.slider_values[ctrl.tag] = 0.35f;
      controls.push_back(std::move(b));
    }
  }
}

void SkinHostWindow::updateWindowSizeForDpi() {
  if (!window_hwnd || !skin_win || !bitmaps)
    return;
  int const dpi = tt::win::windowDpi(window_hwnd);
  float const scale = user_scale > 0.0f ? user_scale : static_cast<float>(dpi) / 96.0f;
  tt::core::SizeI const dsz = designSize();
  int const px_w = std::max(1, static_cast<int>(std::lround(static_cast<float>(dsz.width) * scale)));
  int const px_h = std::max(1, static_cast<int>(std::lround(static_cast<float>(dsz.height) * scale)));

  SetWindowPos(window_hwnd, nullptr, 0, 0, px_w, px_h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
  tt::win::clampWindowToVisibleWorkArea(window_hwnd);
}

void SkinHostWindow::redraw() {
  if (!window_hwnd || !gfx || !model || !skin_win || !bitmaps || !visible)
    return;

  RECT rc{};
  GetWindowRect(window_hwnd, &rc);
  int const w = rc.right - rc.left;
  int const h = rc.bottom - rc.top;
  if (w <= 0 || h <= 0)
    return;

  if (!target.ensureSize(*gfx, w, h))
    return;

  int const dpi = tt::win::windowDpi(window_hwnd);
  float const scale = user_scale > 0.0f ? user_scale : static_cast<float>(dpi) / 96.0f;

  ID2D1DCRenderTarget* rt = target.beginDraw();
  if (!rt)
    return;

  tt::render::SkinRenderer::drawSkinWindow(
      rt,
      gfx->dwriteFactory(),
      *model,
      *skin_win,
      *bitmaps,
      render_state,
      scale);

  POINT pos{rc.left, rc.top};
  target.endDrawAndPresent(window_hwnd, &pos, 255);
}

bool SkinHostWindow::saveScreenshot(std::filesystem::path const& path) const {
  if (!target.bits() || target.width() <= 0 || target.height() <= 0)
    return false;
  return tt::win::savePbgraToPng(
      path,
      target.width(),
      target.height(),
      target.width() * 4,
      target.bits());
}

void SkinHostWindow::handlePointer(tt::core::PointerEventType type, POINT client_pt) {
  if (!window_hwnd || !skin_win)
    return;

  int const dpi = tt::win::windowDpi(window_hwnd);
  float const scale = user_scale > 0.0f ? user_scale : static_cast<float>(dpi) / 96.0f;
  tt::core::PointF const design_pt{
    static_cast<float>(client_pt.x) / scale,
    static_cast<float>(client_pt.y) / scale
  };
  tt::core::PointerEvent const ev{type, design_pt};

  bool dirty = false;
  if (active_control_idx >= 0 && active_control_idx < static_cast<int>(controls.size())) {
    auto& binding = controls[static_cast<size_t>(active_control_idx)];
    std::optional<tt::core::ActionEvent> action;
    if (binding.is_slider) {
      action = binding.slider.handlePointer(ev);
      render_state.slider_values[binding.tag] = binding.slider.value();
      if (!binding.slider.hasCapture())
        active_control_idx = -1;
    } else {
      auto const prev = binding.button.state();
      action = binding.button.handlePointer(ev);
      render_state.button_states[binding.tag] = binding.button.state();
      if (prev != binding.button.state())
        dirty = true;
      if (!binding.button.hasCapture())
        active_control_idx = -1;
    }
    dirty = true;
    if (action.has_value() && callbacks.on_command)
      callbacks.on_command(action->command, this);
    if (dirty)
      redraw();
    return;
  }

  // Hit test controls in reverse draw order
  int hit_idx = -1;
  for (int i = static_cast<int>(controls.size()) - 1; i >= 0; --i) {
    auto const& b = controls[static_cast<size_t>(i)];
    if (!b.is_slider) {
      if (b.tag == L"pause" && !render_state.is_playing)
        continue;
      if (b.tag == L"play" && render_state.is_playing)
        continue;
    }
    tt::core::RectI const& r = b.is_slider ? b.slider.bounds() : b.button.bounds();
    if (design_pt.x >= static_cast<float>(r.left()) &&
        design_pt.x < static_cast<float>(r.right()) &&
        design_pt.y >= static_cast<float>(r.top()) &&
        design_pt.y < static_cast<float>(r.bottom())) {
      hit_idx = i;
      break;
    }
  }

  for (int i = 0; i < static_cast<int>(controls.size()); ++i) {
    auto& b = controls[static_cast<size_t>(i)];
    if (i == hit_idx) {
      if (b.is_slider) {
        auto const action = b.slider.handlePointer(ev);
        render_state.slider_values[b.tag] = b.slider.value();
        if (b.slider.hasCapture()) {
          active_control_idx = i;
          SetCapture(window_hwnd);
        }
        if (action.has_value() && callbacks.on_command)
          callbacks.on_command(action->command, this);
        dirty = true;
      } else {
        auto const prev = b.button.state();
        auto const action = b.button.handlePointer(ev);
        render_state.button_states[b.tag] = b.button.state();
        if (prev != b.button.state())
          dirty = true;
        if (b.button.hasCapture()) {
          active_control_idx = i;
          SetCapture(window_hwnd);
        }
        if (action.has_value() && callbacks.on_command)
          callbacks.on_command(action->command, this);
      }
    } else if (!b.is_slider && b.button.state() != tt::core::ControlState::Normal) {
      b.button.handlePointer({tt::core::PointerEventType::Leave, design_pt});
      render_state.button_states[b.tag] = b.button.state();
      dirty = true;
    }
  }

  if (type == tt::core::PointerEventType::ButtonDown && hit_idx < 0) {
    dragging_window = true;
    GetCursorPos(&drag_start_cursor);
    GetWindowRect(window_hwnd, &drag_start_rect);
    collectDockedSiblings();
    SetCapture(window_hwnd);
  }

  if (dirty)
    redraw();
}

void SkinHostWindow::collectDockedSiblings() {
  docked_peers.clear();
  if (window_kind != tt::skin::SkinWindowKind::Player || !callbacks.get_siblings)
    return;

  auto const& siblings = callbacks.get_siblings();
  for (SkinHostWindow* peer : siblings) {
    if (!peer || peer == this || !peer->isVisible() || !peer->hwnd())
      continue;
    RECT pr{};
    GetWindowRect(peer->hwnd(), &pr);
    if (detail::rectsAreDocked(drag_start_rect, pr, 3))
      docked_peers.push_back({peer->hwnd(), pr});
  }
}

void SkinHostWindow::applySnapAndMove(POINT screen_pt) {
  int dx = screen_pt.x - drag_start_cursor.x;
  int dy = screen_pt.y - drag_start_cursor.y;

  int const w = drag_start_rect.right - drag_start_rect.left;
  int const h = drag_start_rect.bottom - drag_start_rect.top;
  int nx = drag_start_rect.left + dx;
  int ny = drag_start_rect.top + dy;

  int constexpr kSnapDist = 10;
  HMONITOR const mon = MonitorFromWindow(window_hwnd, MONITOR_DEFAULTTONEAREST);
  MONITORINFO mi{};
  mi.cbSize = sizeof(mi);
  if (GetMonitorInfoW(mon, &mi)) {
    RECT const& wa = mi.rcWork;
    if (std::abs(nx - wa.left) <= kSnapDist)
      nx = wa.left;
    else if (std::abs((nx + w) - wa.right) <= kSnapDist)
      nx = wa.right - w;

    if (std::abs(ny - wa.top) <= kSnapDist)
      ny = wa.top;
    else if (std::abs((ny + h) - wa.bottom) <= kSnapDist)
      ny = wa.bottom - h;
  }

  if (callbacks.get_siblings) {
    auto const& siblings = callbacks.get_siblings();
    for (SkinHostWindow* peer : siblings) {
      if (!peer || peer == this || !peer->isVisible() || !peer->hwnd())
        continue;
      bool is_docked_child = false;
      for (auto const& dp : docked_peers) {
        if (dp.hwnd == peer->hwnd()) {
          is_docked_child = true;
          break;
        }
      }
      if (is_docked_child)
        continue;

      RECT pr{};
      GetWindowRect(peer->hwnd(), &pr);
      bool const y_near = ny < pr.bottom + kSnapDist && (ny + h) > pr.top - kSnapDist;
      bool const x_near = nx < pr.right + kSnapDist && (nx + w) > pr.left - kSnapDist;
      if (y_near) {
        if (std::abs((nx + w) - pr.left) <= kSnapDist)
          nx = pr.left - w;
        else if (std::abs(nx - pr.right) <= kSnapDist)
          nx = pr.right;
      }
      if (x_near) {
        if (std::abs((ny + h) - pr.top) <= kSnapDist)
          ny = pr.top - h;
        else if (std::abs(ny - pr.bottom) <= kSnapDist)
          ny = pr.bottom;
      }
    }
  }

  dx = nx - drag_start_rect.left;
  dy = ny - drag_start_rect.top;
  SetWindowPos(window_hwnd, nullptr, nx, ny, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);

  for (auto const& dp : docked_peers) {
    SetWindowPos(
        dp.hwnd,
        nullptr,
        dp.start_rect.left + dx,
        dp.start_rect.top + dy,
        0,
        0,
        SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
  }
}

void SkinHostWindow::showContextMenu(POINT screen_pt) {
  HMENU menu = CreatePopupMenu();
  if (!menu)
    return;

  AppendMenuW(menu, MF_STRING, detail::CmdOpenSkin, L"打开皮肤包 (.skn)...");
  AppendMenuW(menu, MF_STRING, detail::CmdOpenConsole, L"打开控制台 / 查看诊断 (F2)");
  AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(menu, MF_STRING, detail::CmdExit, L"退出 SkinViewer");

  SetForegroundWindow(window_hwnd);
  UINT const cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screen_pt.x, screen_pt.y, 0, window_hwnd, nullptr);
  DestroyMenu(menu);

  if (cmd == detail::CmdOpenSkin && callbacks.on_open_skin)
    callbacks.on_open_skin();
  else if (cmd == detail::CmdOpenConsole && callbacks.on_open_console)
    callbacks.on_open_console();
  else if (cmd == detail::CmdExit && callbacks.on_exit)
    callbacks.on_exit();
}

LRESULT CALLBACK SkinHostWindow::wndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
  SkinHostWindow* self = nullptr;
  if (msg == WM_NCCREATE) {
    auto const* cs = reinterpret_cast<CREATESTRUCTW const*>(lparam);
    self = static_cast<SkinHostWindow*>(cs->lpCreateParams);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    self->window_hwnd = hwnd;
  } else {
    self = reinterpret_cast<SkinHostWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  }

  if (self)
    return self->handleMessage(msg, wparam, lparam);
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

LRESULT SkinHostWindow::handleMessage(UINT msg, WPARAM wparam, LPARAM lparam) {
  switch (msg) {
    case WM_MOUSEMOVE: {
      if (!tracking_mouse) {
        TRACKMOUSEEVENT tme{};
        tme.cbSize = sizeof(tme);
        tme.dwFlags = TME_LEAVE;
        tme.hwndTrack = window_hwnd;
        TrackMouseEvent(&tme);
        tracking_mouse = true;
      }
      if (dragging_window) {
        POINT pt{};
        GetCursorPos(&pt);
        applySnapAndMove(pt);
        return 0;
      }
      POINT const pt{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
      handlePointer(tt::core::PointerEventType::Move, pt);
      return 0;
    }

    case WM_MOUSELEAVE:
      tracking_mouse = false;
      handlePointer(tt::core::PointerEventType::Leave, {-1, -1});
      return 0;

    case WM_LBUTTONDOWN: {
      POINT const pt{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
      handlePointer(tt::core::PointerEventType::ButtonDown, pt);
      return 0;
    }

    case WM_LBUTTONUP: {
      if (dragging_window) {
        dragging_window = false;
        docked_peers.clear();
        ReleaseCapture();
        return 0;
      }
      POINT const pt{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
      handlePointer(tt::core::PointerEventType::ButtonUp, pt);
      if (active_control_idx < 0 && GetCapture() == window_hwnd)
        ReleaseCapture();
      return 0;
    }

    case WM_CAPTURECHANGED:
      if (dragging_window) {
        dragging_window = false;
        docked_peers.clear();
      }
      if (active_control_idx >= 0)
        handlePointer(tt::core::PointerEventType::CaptureLost, {-1, -1});
      return 0;

    case WM_RBUTTONUP: {
      POINT pt{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
      ClientToScreen(window_hwnd, &pt);
      showContextMenu(pt);
      return 0;
    }

    case WM_KEYDOWN:
      if (wparam == VK_F2 && callbacks.on_open_console) {
        callbacks.on_open_console();
        return 0;
      }
      break;

    case WM_DPICHANGED:
      updateWindowSizeForDpi();
      redraw();
      return 0;

    case WM_CLOSE:
      if (window_kind == tt::skin::SkinWindowKind::Player && callbacks.on_exit)
        callbacks.on_exit();
      else
        setVisible(false);
      return 0;
  }
  return DefWindowProcW(window_hwnd, msg, wparam, lparam);
}

} // namespace tt::viewer
