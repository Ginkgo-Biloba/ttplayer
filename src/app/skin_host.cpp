#include "app/skin_host.hpp"
#include "core/fonts.hpp"
#include "skin_viewer/resource_ids.hpp"
#include "win/dpi.hpp"
#include "win/theme.hpp"

#include <commctrl.h>
#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace tt::app {

namespace detail {

constexpr wchar_t const* kHostWindowClass = L"TTPlayerRebuildSkinWindow";
constexpr int kSnapThresholdPx = 10;

bool nearEdge(int a, int b)
{
  return std::abs(a - b) <= kSnapThresholdPx;
}

bool rangesOverlap(int a1, int a2, int b1, int b2)
{
  return std::min(a2, b2) - std::max(a1, b1) >= -kSnapThresholdPx;
}

bool areRectsDocked(RECT const& a, RECT const& b)
{
  bool const h_touch = nearEdge(a.right, b.left) || nearEdge(a.left, b.right);
  bool const v_touch = nearEdge(a.bottom, b.top) || nearEdge(a.top, b.bottom);
  if (h_touch && rangesOverlap(a.top, a.bottom, b.top, b.bottom))
    return true;
  if (v_touch && rangesOverlap(a.left, a.right, b.left, b.right))
    return true;
  return false;
}

} // namespace detail

SkinHost::~SkinHost()
{
  destroy();
}

void SkinHost::registerClass(HINSTANCE instance_in)
{
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.style = CS_DBLCLKS;
  wc.lpfnWndProc = &SkinHost::wndProc;
  wc.hInstance = instance_in;
  wc.hIcon = LoadIconW(instance_in, MAKEINTRESOURCEW(TT_IDR_APP_ICON));
  wc.hIconSm = static_cast<HICON>(LoadImageW(
      instance_in, MAKEINTRESOURCEW(TT_IDR_APP_ICON), IMAGE_ICON,
      GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.lpszClassName = detail::kHostWindowClass;
  RegisterClassExW(&wc);
}

bool SkinHost::create(
    HINSTANCE instance_in,
    tt::render::GraphicsContext& gfx_in,
    tt::skin::SkinWindowKind kind_in,
    ISkinHostDelegate* delegate_in,
    HWND owner_hwnd)
{
  gfx = &gfx_in;
  window_kind = kind_in;
  delegate = delegate_in;
  render_state.use_live_data = true;
  render_state.scope_renderer = &scope_renderer;
  starfield_renderer.initialize(gfx_in.d3dDevice(), gfx_in.d3dContext());
  render_state.starfield_renderer = &starfield_renderer;

  DWORD ex_style = WS_EX_LAYERED;
  if (kind_in != tt::skin::SkinWindowKind::Player && kind_in != tt::skin::SkinWindowKind::Mini)
    ex_style |= WS_EX_TOOLWINDOW;

  window_hwnd = CreateWindowExW(
      ex_style,
      detail::kHostWindowClass,
      L"千千静听",
      WS_POPUP,
      100, 100, 320, 140,
      owner_hwnd,
      nullptr,
      instance_in,
      this);

  if (window_hwnd)
  {
    DragAcceptFiles(window_hwnd, TRUE);
    tooltip_hwnd = CreateWindowExW(
        WS_EX_TOPMOST,
        TOOLTIPS_CLASSW,
        nullptr,
        WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP,
        CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
        window_hwnd,
        nullptr,
        instance_in,
        nullptr);
    if (tooltip_hwnd)
    {
      TOOLINFOW ti{};
      ti.cbSize = sizeof(ti);
      ti.uFlags = TTF_SUBCLASS | TTF_IDISHWND;
      ti.hwnd = window_hwnd;
      ti.uId = reinterpret_cast<UINT_PTR>(window_hwnd);
      ti.lpszText = const_cast<LPWSTR>(L"");
      SendMessageW(tooltip_hwnd, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&ti));
      SendMessageW(tooltip_hwnd, TTM_SETMAXTIPWIDTH, 0, 520);
    }
  }

  return window_hwnd != nullptr;
}

void SkinHost::destroy()
{
  if (inline_edit_hwnd)
  {
    DestroyWindow(inline_edit_hwnd);
    inline_edit_hwnd = nullptr;
  }
  if (inline_edit_font)
  {
    DeleteObject(inline_edit_font);
    inline_edit_font = nullptr;
  }
  if (menu_tooltip_hwnd)
  {
    DestroyWindow(menu_tooltip_hwnd);
    menu_tooltip_hwnd = nullptr;
  }
  if (tooltip_hwnd)
  {
    DestroyWindow(tooltip_hwnd);
    tooltip_hwnd = nullptr;
  }
  if (window_hwnd)
  {
    DestroyWindow(window_hwnd);
    window_hwnd = nullptr;
  }
  target.reset();
}

void SkinHost::setModel(
    tt::skin::SkinModel const* model_in,
    tt::render::SkinBitmapSet* bitmaps_in)
{
  model = model_in;
  bitmaps = bitmaps_in;
  skin_win = model ? model->findWindow(window_kind) : nullptr;
  render_state.override_design_size = {};
  rebuildControls();
  updateWindowSizeForDpi();
  redraw();
}

void SkinHost::setVisible(bool visible_in)
{
  visible = visible_in;
  if (!window_hwnd)
    return;
  if (visible && skin_win)
  {
    ShowWindow(window_hwnd, SW_SHOW);
    redraw();
  }
  else
  {
    ShowWindow(window_hwnd, SW_HIDE);
  }
}

bool SkinHost::isVisible() const
{
  return visible && skin_win != nullptr;
}

void SkinHost::setTopmost(bool topmost)
{
  if (!window_hwnd)
    return;
  SetWindowPos(
      window_hwnd,
      topmost ? HWND_TOPMOST : HWND_NOTOPMOST,
      0, 0, 0, 0,
      SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
}

void SkinHost::setAlpha(std::uint8_t alpha_in)
{
  window_alpha = alpha_in;
  redraw();
}

float SkinHost::effectiveScale() const
{
  if (custom_scale_percent > 0)
    return static_cast<float>(custom_scale_percent) / 100.0f;
  int const dpi = window_hwnd ? tt::win::windowDpi(window_hwnd) : 96;
  return static_cast<float>(dpi) / 96.0f;
}

void SkinHost::setCustomScalePercent(int percent)
{
  if (custom_scale_percent == percent)
    return;
  custom_scale_percent = percent;
  updateWindowSizeForDpi();
  redraw();
}

void SkinHost::setButtonToggled(std::wstring const& tag, bool toggled)
{
  auto it = std::find(toggled_buttons.begin(), toggled_buttons.end(), tag);
  if (toggled && it == toggled_buttons.end())
    toggled_buttons.push_back(tag);
  else if (!toggled && it != toggled_buttons.end())
    toggled_buttons.erase(it);

  render_state.button_states[tag] = toggled ? tt::core::ControlState::Pressed : tt::core::ControlState::Normal;
  redraw();
}

void SkinHost::setPosition(int x, int y)
{
  if (!window_hwnd)
    return;
  SetWindowPos(window_hwnd, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
  tt::win::clampWindowToVisibleWorkArea(window_hwnd);
}

void SkinHost::setMiniLyricMode(bool enable, int fixed_design_height)
{
  render_state.mini_lyric_mode = enable;
  mini_lyric_fixed_h = enable ? std::max(16, fixed_design_height) : 0;
  rebuildControls();
}

void SkinHost::setDesignSizeOverride(int w, int h)
{
  if (w <= 0 || h <= 0)
    return;
  if (window_kind == tt::skin::SkinWindowKind::Lyric && render_state.mini_lyric_mode)
  {
    int const fh = mini_lyric_fixed_h > 0 ? mini_lyric_fixed_h : std::max(16, h);
    render_state.override_design_size = {std::max(50, w), fh};
  }
  else
  {
    tt::core::SizeI const min_d = designSize();
    render_state.override_design_size = {std::max(min_d.width, w), std::max(min_d.height, h)};
  }
  rebuildControls();
  updateWindowSizeForDpi();
  redraw();
}

POINT SkinHost::position() const
{
  POINT pt{100, 100};
  if (window_hwnd)
  {
    RECT rc{};
    if (GetWindowRect(window_hwnd, &rc))
      pt = {rc.left, rc.top};
  }
  return pt;
}

void SkinHost::setSliderValue(std::wstring const& tag, float val)
{
  float const clamped = std::clamp(val, 0.0f, 1.0f);
  render_state.slider_values[tag] = clamped;
  for (auto& b : controls)
  {
    if (b.is_slider && b.tag == tag && !b.slider.hasCapture())
      b.slider.setValue(clamped);
  }
}

bool SkinHost::isSliderDragging(std::wstring const& tag) const
{
  for (auto const& b : controls)
  {
    if (b.is_slider && b.tag == tag)
      return b.slider.hasCapture();
  }
  return false;
}

bool SkinHost::hitTestVisualAtScreenPoint(POINT screen_pt) const
{
  if (!skin_win || !window_hwnd)
    return false;
  tt::core::PointI const pt = screenToDesignPoint(screen_pt);
  for (auto const& c : skin_win->controls)
  {
    if (c.type == tt::skin::SkinControlType::Visual && c.bounds.contains(pt))
      return true;
  }
  return false;
}

tt::core::PointI SkinHost::screenToDesignPoint(POINT screen_pt) const
{
  if (!window_hwnd)
    return {};
  POINT client_pt = screen_pt;
  ScreenToClient(window_hwnd, &client_pt);
  float const scale = effectiveScale();
  return {
      static_cast<int>(std::lround(static_cast<float>(client_pt.x) / scale)),
      static_cast<int>(std::lround(static_cast<float>(client_pt.y) / scale))};
}

tt::core::RectI SkinHost::lyricAreaBoundsPublic() const
{
  if (!skin_win)
    return {};
  if (render_state.mini_lyric_mode)
  {
    tt::core::SizeI const cur = (render_state.override_design_size.width > 0 && render_state.override_design_size.height > 0)
        ? render_state.override_design_size
        : designSize();
    if (render_state.hide_skin_chrome)
      return {0, 0, cur.width, cur.height};
    // Leave thin border band (left/top/bottom 4px, right 5px) so dragging the edge moves/resizes the mini lyric bar.
    int const pad_l = 4;
    int const pad_r = 5;
    int const pad_v = std::min(4, std::max(1, cur.height / 5));
    return {pad_l, pad_v, std::max(0, cur.width - pad_l - pad_r), std::max(0, cur.height - pad_v * 2)};
  }
  if (render_state.hide_skin_chrome)
  {
    tt::core::SizeI const cur = (render_state.override_design_size.width > 0 && render_state.override_design_size.height > 0)
        ? render_state.override_design_size
        : designSize();
    return {0, 0, cur.width, cur.height};
  }
  for (auto const& c : skin_win->controls)
  {
    if (c.type == tt::skin::SkinControlType::LyricArea)
      return anchorControlBounds(c);
  }
  return {};
}

RECT SkinHost::lyricAreaScreenRect() const
{
  RECT out{};
  if (!window_hwnd)
    return out;
  tt::core::RectI const area = lyricAreaBoundsPublic();
  if (area.width <= 0 || area.height <= 0)
    return out;
  float const scale = effectiveScale();
  RECT wr{};
  if (!GetWindowRect(window_hwnd, &wr))
    return out;
  out.left = wr.left + static_cast<LONG>(std::lround(static_cast<float>(area.x) * scale));
  out.top = wr.top + static_cast<LONG>(std::lround(static_cast<float>(area.y) * scale));
  out.right = std::min(wr.right, wr.left + static_cast<LONG>(std::lround(static_cast<float>(area.x + area.width) * scale)));
  out.bottom = std::min(wr.bottom, wr.top + static_cast<LONG>(std::lround(static_cast<float>(area.y + area.height) * scale)));
  return out;
}

bool SkinHost::isScreenPointInLeftPlaylistPane(POINT screen_pt) const
{
  if (!window_hwnd || window_kind != tt::skin::SkinWindowKind::Playlist)
    return false;
  tt::core::PointI const design_pt = screenToDesignPoint(screen_pt);
  tt::core::RectI const r = playlistListBounds();
  int const split_x = r.left() + (delegate ? 0 : 0);
  (void)split_x;
  return r.contains(design_pt) && (!delegate || delegate->hitTestPlaylistRow(design_pt, r) < 0) &&
         (delegate ? !delegate->isOnPlaylistSplitter(design_pt, r) : true) &&
         (design_pt.x - r.left()) < 160; // Narrow check: left of right tracks pane
}

RECT SkinHost::controlScreenRect(std::wstring_view tag) const
{
  RECT out{};
  if (!window_hwnd)
    return out;
  float const scale = effectiveScale();
  for (auto const& b : controls)
  {
    if (b.tag == tag)
    {
      tt::core::RectI const& r = b.is_slider ? b.slider.bounds() : b.button.bounds();
      POINT tl{static_cast<int>(std::lround(r.left() * scale)), static_cast<int>(std::lround(r.top() * scale))};
      POINT br{static_cast<int>(std::lround(r.right() * scale)), static_cast<int>(std::lround(r.bottom() * scale))};
      ClientToScreen(window_hwnd, &tl);
      ClientToScreen(window_hwnd, &br);
      out = {tl.x, tl.y, br.x, br.y};
      break;
    }
  }
  return out;
}

tt::core::SizeI SkinHost::designSize() const
{
  if (!skin_win || !bitmaps)
    return {320, 140};
  return tt::render::SkinRenderer::resolveDesignSize(*skin_win, *bitmaps);
}

tt::core::SizeI SkinHost::activeDesignSize() const
{
  if (render_state.override_design_size.width > 0 && render_state.override_design_size.height > 0)
    return render_state.override_design_size;
  return designSize();
}

tt::core::RectI SkinHost::anchorControlBounds(tt::skin::SkinControl const& ctrl) const
{
  tt::core::SizeI const bg_sz = (skin_win && bitmaps) ? bitmaps->getImageSize(skin_win->image) : designSize();
  tt::core::SizeI const dsz = activeDesignSize();
  if (bg_sz.width <= 0 || bg_sz.height <= 0)
    return ctrl.bounds;
  int const dw = dsz.width - bg_sz.width;
  int const dh = dsz.height - bg_sz.height;
  if (dw == 0 && dh == 0)
    return ctrl.bounds;

  tt::core::RectI r = ctrl.bounds;
  if (ctrl.type == tt::skin::SkinControlType::PlaylistArea ||
      ctrl.type == tt::skin::SkinControlType::LyricArea)
  {
    r.width = std::max(0, r.width + dw);
    r.height = std::max(0, r.height + dh);
    return r;
  }

  bool const has_left = ctrl.align.find(L"left") != std::wstring::npos;
  bool const has_right = ctrl.align.find(L"right") != std::wstring::npos;
  bool const has_top = ctrl.align.find(L"top") != std::wstring::npos;
  bool const has_bottom = ctrl.align.find(L"bottom") != std::wstring::npos;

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

void SkinHost::rebuildControls()
{
  controls.clear();
  active_control_idx = -1;
  render_state.button_states.clear();
  if (!skin_win)
    return;
  if (window_kind == tt::skin::SkinWindowKind::Lyric && render_state.mini_lyric_mode)
    return;

  for (auto const& ctrl : skin_win->controls)
  {
    if (ctrl.bounds.empty())
      continue;
    tt::core::RectI const anchored = anchorControlBounds(ctrl);
    if (ctrl.type == tt::skin::SkinControlType::Button)
    {
      tt::core::RectI btn_rc = anchored;
      bool const single_frame = (ctrl.tag == L"title" || ctrl.tag == L"toolbar");
      if (!single_frame && bitmaps && !ctrl.image.empty())
      {
        tt::core::SizeI const isz = bitmaps->getImageSize(ctrl.image);
        if (isz.width >= 4 && isz.height > 0)
        {
          int const fw = isz.width / 4;
          int const fh = isz.height;
          bool const align_right = (ctrl.align.find(L"right") != std::wstring::npos);
          int const left = (align_right && anchored.width > fw) ? (anchored.right() - fw) : anchored.left();
          btn_rc = {left, anchored.top(), fw, fh};
        }
      }
      ControlBinding b;
      b.tag = ctrl.tag;
      b.is_slider = false;
      b.button = tt::core::ButtonController(btn_rc, ctrl.command);
      controls.push_back(std::move(b));
    }
    else if (ctrl.type == tt::skin::SkinControlType::Slider)
    {
      ControlBinding b;
      b.tag = ctrl.tag;
      b.is_slider = true;
      bool const commit_release = (ctrl.tag == L"progress");
      b.slider = tt::core::SliderController(anchored, ctrl.command, commit_release);
      float thumb_ext = 0.0f;
      if (bitmaps && !ctrl.thumb_image.empty())
      {
        tt::core::SizeI const tsz = bitmaps->getImageSize(ctrl.thumb_image);
        thumb_ext = ctrl.vertical ? static_cast<float>(tsz.height)
                                  : static_cast<float>(tsz.width) / 4.0f;
      }
      b.slider.setVertical(ctrl.vertical, thumb_ext);
      auto it = render_state.slider_values.find(ctrl.tag);
      if (it != render_state.slider_values.end())
        b.slider.setValue(it->second);
      else
      {
        float const def_val = (ctrl.tag == L"volume") ? 0.8f : ((window_kind == tt::skin::SkinWindowKind::Equalizer) ? 0.5f : 0.0f);
        b.slider.setValue(def_val);
        render_state.slider_values[ctrl.tag] = def_val;
      }
      controls.push_back(std::move(b));
    }
  }
}

void SkinHost::updateWindowSizeForDpi()
{
  if (!window_hwnd || !skin_win || !bitmaps)
    return;
  float const scale = effectiveScale();
  tt::core::SizeI const dsz = activeDesignSize();
  int const px_w = std::max(1, static_cast<int>(std::lround(static_cast<float>(dsz.width) * scale)));
  int const px_h = std::max(1, static_cast<int>(std::lround(static_cast<float>(dsz.height) * scale)));

  resizing_window = true;
  SetWindowPos(window_hwnd, nullptr, 0, 0, px_w, px_h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
  resizing_window = false;
  tt::win::clampWindowToVisibleWorkArea(window_hwnd);
  if (delegate)
    delegate->onSkinWindowMovedOrSized(this);
}

void SkinHost::beginPlaylistInlineEdit(
    int list_index,
    int row_height,
    int left_pane_width,
    std::wstring const& initial_text,
    std::function<void(std::wstring const& text, bool accepted)> on_finish)
{
  if (!window_hwnd || list_index < 0)
    return;

  if (inline_edit_hwnd)
  {
    DestroyWindow(inline_edit_hwnd);
    inline_edit_hwnd = nullptr;
  }
  if (inline_edit_font)
  {
    DeleteObject(inline_edit_font);
    inline_edit_font = nullptr;
  }

  tt::core::RectI const list_rc = playlistListBounds();
  if (list_rc.empty())
    return;

  float const scale = effectiveScale();
  POINT pt_tl{
      static_cast<int>(std::lround(static_cast<float>(list_rc.left() + 2) * scale)),
      static_cast<int>(std::lround(static_cast<float>(list_rc.top() + list_index * row_height + 1) * scale))};
  ClientToScreen(window_hwnd, &pt_tl);
  int const ew = std::max(40, static_cast<int>(std::lround(static_cast<float>(left_pane_width - 5) * scale)));
  int const eh = std::max(16, static_cast<int>(std::lround(static_cast<float>(row_height - 2) * scale)));

  struct InlineEditCtx {
    SkinHost* host = nullptr;
    std::function<void(std::wstring const&, bool)> cb;
    bool finished = false;
  };
  auto* ctx = new InlineEditCtx{this, std::move(on_finish), false};

  HWND ed = CreateWindowExW(
      WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
      L"EDIT",
      initial_text.c_str(),
      WS_POPUP | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
      pt_tl.x, pt_tl.y, ew, eh,
      window_hwnd, nullptr, GetModuleHandleW(nullptr), nullptr);
  if (!ed)
  {
    delete ctx;
    return;
  }
  inline_edit_hwnd = ed;

  auto families = tt::core::parseFontFamilyList(render_state.ui_font_family);
  wchar_t const* face = families.empty() ? tt::core::kDefaultWin32Font : families.front().c_str();
  int const dpi = tt::win::windowDpi(window_hwnd);
  inline_edit_font = CreateFontW(
      -MulDiv(9, dpi, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
      DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
      CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face);
  SendMessageW(ed, WM_SETFONT, reinterpret_cast<WPARAM>(inline_edit_font), TRUE);
  SendMessageW(ed, EM_SETSEL, 0, -1);

  SetWindowSubclass(
      ed,
      [](HWND hw, UINT m, WPARAM wp, LPARAM lp, UINT_PTR sub_id, DWORD_PTR ref) -> LRESULT {
        auto* c = reinterpret_cast<InlineEditCtx*>(ref);
        auto finish = [&](bool accept) {
          if (!c || c->finished)
            return;
          c->finished = true;
          int const len = GetWindowTextLengthW(hw);
          std::wstring txt(static_cast<size_t>(len + 1), L'\0');
          GetWindowTextW(hw, txt.data(), len + 1);
          txt.resize(static_cast<size_t>(len));
          if (c->host && c->host->inline_edit_hwnd == hw)
            c->host->inline_edit_hwnd = nullptr;
          auto cb = std::move(c->cb);
          DestroyWindow(hw);
          if (cb)
            cb(txt, accept);
        };
        if (m == WM_KEYDOWN)
        {
          if (wp == VK_RETURN) { finish(true); return 0; }
          if (wp == VK_ESCAPE) { finish(false); return 0; }
        }
        else if (m == WM_KILLFOCUS)
        {
          finish(true);
          return 0;
        }
        else if (m == WM_NCDESTROY)
        {
          RemoveWindowSubclass(hw, nullptr, sub_id);
          delete c;
        }
        return DefSubclassProc(hw, m, wp, lp);
      },
      1,
      reinterpret_cast<DWORD_PTR>(ctx));

  SetFocus(ed);
}

void SkinHost::redraw()
{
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

  float const scale = effectiveScale();

  if (render_state.visual_mode == tt::visual::VisualMode::Starfield)
  {
    for (auto const& c : skin_win->controls)
    {
      if (c.type == tt::skin::SkinControlType::Visual)
      {
        int const vw = std::max(8, static_cast<int>(std::roundf(static_cast<float>(c.bounds.width) * scale)));
        int const vh = std::max(8, static_cast<int>(std::roundf(static_cast<float>(c.bounds.height) * scale)));
        starfield_renderer.setMaxLogicalPixels(render_state.dream_logical_pixels);
        starfield_renderer.updateAndRender(
            vw,
            vh,
            render_state.visual_dt_sec,
            render_state.is_playing,
            render_state.is_paused,
            render_state.spectrum_bins,
            render_state.waveform_samples);
        break;
      }
    }
  }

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
  target.endDrawAndPresent(window_hwnd, &pos, window_alpha);
}

tt::core::RectI SkinHost::playlistListBounds() const
{
  if (!skin_win || !bitmaps)
    return {};
  int sb_w = 0;
  for (auto const& c : skin_win->controls)
  {
    if (c.type == tt::skin::SkinControlType::Scrollbar)
    {
      sb_w = bitmaps->getImageSize(c.bar_image).width;
      if (sb_w <= 0)
        sb_w = bitmaps->getImageSize(c.thumb_image).width / 3;
      if (sb_w <= 0)
        sb_w = 14;
      break;
    }
  }
  for (auto const& c : skin_win->controls)
  {
    if (c.type == tt::skin::SkinControlType::PlaylistArea)
    {
      tt::core::RectI r = anchorControlBounds(c);
      r.width = std::max(0, r.width - sb_w);
      return r;
    }
  }
  return {};
}

tt::core::RectI SkinHost::playlistScrollbarRect(int& out_arrow_h) const
{
  out_arrow_h = 14;
  if (!skin_win || !bitmaps)
    return {};
  int sb_w = 0;
  for (auto const& c : skin_win->controls)
  {
    if (c.type == tt::skin::SkinControlType::Scrollbar)
    {
      sb_w = bitmaps->getImageSize(c.bar_image).width;
      if (sb_w <= 0)
        sb_w = bitmaps->getImageSize(c.thumb_image).width / 3;
      if (sb_w <= 0)
        sb_w = 14;
      int const bh = bitmaps->getImageSize(c.buttons_image).height / 2;
      if (bh > 0)
        out_arrow_h = bh;
      break;
    }
  }
  for (auto const& c : skin_win->controls)
  {
    if (c.type == tt::skin::SkinControlType::PlaylistArea)
    {
      tt::core::RectI r = anchorControlBounds(c);
      return {r.right() - sb_w, r.top(), sb_w, r.height};
    }
  }
  return {};
}

void SkinHost::computeScrollbarThumb(
    tt::core::RectI const& sb_rc,
    int arrow_h,
    float& out_ty,
    float& out_th,
    float& out_travel) const
{
  float thumb_img_h = 24.0f;
  if (skin_win && bitmaps)
  {
    for (auto const& c : skin_win->controls)
    {
      if (c.type == tt::skin::SkinControlType::Scrollbar)
      {
        int const h = bitmaps->getImageSize(c.thumb_image).height;
        if (h > 0)
          thumb_img_h = static_cast<float>(h);
        break;
      }
    }
  }
  float const sb_y = static_cast<float>(sb_rc.top());
  float const sb_h = static_cast<float>(sb_rc.height);
  float const track_h = std::max(0.0f, sb_h - static_cast<float>(arrow_h) * 2.0f);
  out_th = std::clamp(
      track_h * render_state.playlist_thumb_ratio,
      std::min(thumb_img_h, std::max(14.0f, track_h * 0.2f)),
      std::max(14.0f, track_h));
  out_travel = std::max(0.0f, track_h - out_th);
  out_ty = sb_y + static_cast<float>(arrow_h) + out_travel * std::clamp(render_state.playlist_scroll_ratio, 0.0f, 1.0f);
}

void SkinHost::handlePointer(tt::core::PointerEventType type, POINT client_pt)
{
  if (!window_hwnd || !skin_win)
    return;

  float const scale = effectiveScale();
  tt::core::PointF const design_pt{
      static_cast<float>(client_pt.x) / scale,
      static_cast<float>(client_pt.y) / scale};
  tt::core::PointerEvent const ev{type, design_pt};

  if (dragging_lyric)
  {
    int const lx = static_cast<int>(std::lround(design_pt.x));
    int const ly = static_cast<int>(std::lround(design_pt.y));
    if (type == tt::core::PointerEventType::Move)
    {
      if (delegate)
        delegate->onLyricDragMove(lx, ly);
      SetCursor(LoadCursorW(nullptr, IDC_HAND));
      redraw();
    }
    else if (type == tt::core::PointerEventType::ButtonUp)
    {
      dragging_lyric = false;
      if (GetCapture() == window_hwnd)
        ReleaseCapture();
      SetCursor(LoadCursorW(nullptr, IDC_ARROW));
      if (delegate)
        delegate->onLyricDragEnd();
      redraw();
    }
    return;
  }

  bool dirty = false;
  if (active_control_idx >= 0 && active_control_idx < static_cast<int>(controls.size()))
  {
    auto& binding = controls[static_cast<size_t>(active_control_idx)];
    std::wstring const tag = binding.tag;
    bool const is_slider = binding.is_slider;
    tt::core::RectI const toolbar_bounds = is_slider ? tt::core::RectI{} : binding.button.bounds();
    std::optional<tt::core::ActionEvent> action;
    if (is_slider)
    {
      action = binding.slider.handlePointer(ev);
      render_state.slider_values[tag] = binding.slider.value();
      if (!binding.slider.hasCapture())
      {
        active_control_idx = -1;
        if (GetCapture() == window_hwnd)
          ReleaseCapture();
      }
    }
    else
    {
      auto const prev = binding.button.state();
      action = binding.button.handlePointer(ev);
      render_state.button_states[tag] = binding.button.state();
      if (prev != binding.button.state())
        dirty = true;
      if (!binding.button.hasCapture())
      {
        active_control_idx = -1;
        if (GetCapture() == window_hwnd)
          ReleaseCapture();
      }
    }
    dirty = true;
    if (action.has_value() && delegate)
      delegate->onSkinCommand(action->command, tag, action->value, action->is_preview, this);
    if (type == tt::core::PointerEventType::ButtonUp && tag == L"toolbar" && delegate)
    {
      tt::core::RectI const& tr = toolbar_bounds;
      if (tr.width > 0 && tr.contains(tt::core::PointI{static_cast<int>(design_pt.x), static_cast<int>(design_pt.y)}))
      {
        int const sub_idx = std::clamp(static_cast<int>((design_pt.x - tr.left()) * 7.0f / static_cast<float>(tr.width)), 0, 6);
        int const sub_w = tr.width / 7;
        POINT tl{static_cast<int>(std::lround((tr.left() + sub_idx * sub_w) * scale)),
                 static_cast<int>(std::lround(tr.top() * scale))};
        POINT br{static_cast<int>(std::lround((tr.left() + (sub_idx + 1) * sub_w) * scale)),
                 static_cast<int>(std::lround(tr.bottom() * scale))};
        ClientToScreen(window_hwnd, &tl);
        ClientToScreen(window_hwnd, &br);
        RECT btn_rc{tl.x, tl.y, br.x, br.y};
        delegate->onPlaylistToolbarClick(sub_idx, btn_rc);
      }
    }
    if (dirty)
    {
      for (auto const& tg : toggled_buttons)
        render_state.button_states[tg] = tt::core::ControlState::Pressed;
      redraw();
    }
    if (tooltip_hwnd && delegate && is_slider)
    {
      std::wstring const tip = delegate->getSkinTooltipText(tag);
      if (tag != last_tooltip_tag || tip != last_tooltip_text)
      {
        last_tooltip_tag = tag;
        last_tooltip_text = tip;
        TOOLINFOW ti{};
        ti.cbSize = sizeof(ti);
        ti.hwnd = window_hwnd;
        ti.uId = reinterpret_cast<UINT_PTR>(window_hwnd);
        ti.lpszText = const_cast<LPWSTR>(tip.c_str());
        SendMessageW(tooltip_hwnd, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&ti));
      }
    }
    return;
  }

  // Hit test controls in reverse draw order
  int hit_idx = -1;
  for (int i = static_cast<int>(controls.size()) - 1; i >= 0; --i)
  {
    auto const& b = controls[static_cast<size_t>(i)];
    if (!b.is_slider)
    {
      if (b.tag == L"pause" && !render_state.is_playing)
        continue;
      if (b.tag == L"play" && render_state.is_playing)
        continue;
      if (b.tag == L"mute" && render_state.is_muted)
        continue;
      if (b.tag == L"unmute" && !render_state.is_muted)
        continue;
      if (b.tag.rfind(L"mode_", 0) == 0 && b.tag != render_state.active_play_mode_tag)
        continue;
    }
    tt::core::RectI const& r = b.is_slider ? b.slider.bounds() : b.button.bounds();
    if (design_pt.x >= static_cast<float>(r.left()) &&
        design_pt.x < static_cast<float>(r.right()) &&
        design_pt.y >= static_cast<float>(r.top()) &&
        design_pt.y < static_cast<float>(r.bottom()))
    {
      hit_idx = i;
      break;
    }
  }

  for (int i = 0; i < static_cast<int>(controls.size()); ++i)
  {
    auto& b = controls[static_cast<size_t>(i)];
    if (i == hit_idx)
    {
      if (b.is_slider)
      {
        auto const action = b.slider.handlePointer(ev);
        render_state.slider_values[b.tag] = b.slider.value();
        if (b.slider.hasCapture())
        {
          active_control_idx = i;
          SetCapture(window_hwnd);
        }
        if (action.has_value() && delegate)
          delegate->onSkinCommand(action->command, b.tag, action->value, action->is_preview, this);
        dirty = true;
      }
      else
      {
        auto const prev = b.button.state();
        auto const action = b.button.handlePointer(ev);
        render_state.button_states[b.tag] = b.button.state();
        if (prev != b.button.state())
          dirty = true;
        if (b.button.hasCapture())
        {
          active_control_idx = i;
          SetCapture(window_hwnd);
        }
        if (action.has_value() && delegate)
          delegate->onSkinCommand(action->command, b.tag, action->value, action->is_preview, this);
        if (type == tt::core::PointerEventType::ButtonUp && b.tag == L"toolbar" && delegate)
        {
          tt::core::RectI const& tr = b.button.bounds();
          if (tr.width > 0 && tr.contains(tt::core::PointI{static_cast<int>(design_pt.x), static_cast<int>(design_pt.y)}))
          {
            int const sub_idx = std::clamp(static_cast<int>((design_pt.x - tr.left()) * 7.0f / static_cast<float>(tr.width)), 0, 6);
            int const sub_w = tr.width / 7;
            POINT tl{static_cast<int>(std::lround((tr.left() + sub_idx * sub_w) * scale)),
                     static_cast<int>(std::lround(tr.top() * scale))};
            POINT br{static_cast<int>(std::lround((tr.left() + (sub_idx + 1) * sub_w) * scale)),
                     static_cast<int>(std::lround(tr.bottom() * scale))};
            ClientToScreen(window_hwnd, &tl);
            ClientToScreen(window_hwnd, &br);
            RECT btn_rc{tl.x, tl.y, br.x, br.y};
            delegate->onPlaylistToolbarClick(sub_idx, btn_rc);
          }
        }
      }
    }
    else if (!b.is_slider && b.button.state() != tt::core::ControlState::Normal)
    {
      b.button.handlePointer({tt::core::PointerEventType::Leave, design_pt});
      render_state.button_states[b.tag] = b.button.state();
      dirty = true;
    }
  }

  if (type == tt::core::PointerEventType::ButtonDown && hit_idx < 0)
  {
    tt::core::PointI const pt_i{static_cast<int>(std::lround(design_pt.x)), static_cast<int>(std::lround(design_pt.y))};

    // Check LED click
    for (auto const& c : skin_win->controls)
    {
      if (c.type == tt::skin::SkinControlType::Led && c.bounds.contains(pt_i))
      {
        if (delegate)
          delegate->onLedClick();
        return;
      }
    }

    if (window_kind == tt::skin::SkinWindowKind::Playlist && delegate)
    {
      int arrow_h = 14;
      tt::core::RectI const sb_rc = playlistScrollbarRect(arrow_h);
      if (!sb_rc.empty() && sb_rc.contains(pt_i))
      {
        tt::core::RectI const list_rc = playlistListBounds();
        if (pt_i.y < sb_rc.top() + arrow_h)
        {
          render_state.playlist_sb_up_frame = 2;
          delegate->onPlaylistWheel(-40, list_rc.height);
          redraw();
          return;
        }
        if (pt_i.y >= sb_rc.bottom() - arrow_h)
        {
          render_state.playlist_sb_down_frame = 2;
          delegate->onPlaylistWheel(40, list_rc.height);
          redraw();
          return;
        }
        float ty = 0.0f;
        float th = 0.0f;
        float travel = 0.0f;
        computeScrollbarThumb(sb_rc, arrow_h, ty, th, travel);
        if (static_cast<float>(pt_i.y) >= ty && static_cast<float>(pt_i.y) < ty + th)
        {
          scrollbar_grab_offset = static_cast<float>(pt_i.y) - ty;
        }
        else
        {
          scrollbar_grab_offset = th * 0.5f;
          float const new_ty = static_cast<float>(pt_i.y) - scrollbar_grab_offset;
          float const ratio = (travel > 0.5f)
              ? std::clamp((new_ty - static_cast<float>(sb_rc.top() + arrow_h)) / travel, 0.0f, 1.0f)
              : 0.0f;
          delegate->onPlaylistScrollToRatio(ratio, list_rc.height);
        }
        dragging_scrollbar = true;
        render_state.playlist_sb_thumb_frame = 2;
        SetCapture(window_hwnd);
        redraw();
        return;
      }

      tt::core::RectI const list_rc = playlistListBounds();
      if (list_rc.contains(pt_i))
      {
        if (GetFocus() != window_hwnd)
          SetFocus(window_hwnd);
        if (delegate->isOnPlaylistSplitter(pt_i, list_rc))
        {
          dragging_splitter = true;
          SetCapture(window_hwnd);
          return;
        }
        if (delegate->isInPlaylistLeftPane(pt_i, list_rc))
        {
          delegate->onPlaylistPaneFocus(true);
          int const list_idx = delegate->hitTestPlaylistList(pt_i, list_rc);
          if (list_idx >= 0)
            delegate->onPlaylistListClick(list_idx);
          redraw();
          return;
        }
        delegate->onPlaylistPaneFocus(false);
        int const row = delegate->hitTestPlaylistRow(pt_i, list_rc);
        bool const ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        bool const shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        if (row >= 0 && !ctrl && !shift)
        {
          if (!delegate->isPlaylistRowSelected(row))
            delegate->onPlaylistRowClick(row, false, false);
          pending_track_drag = true;
          track_drag_start_pt = client_pt;
          SetCapture(window_hwnd);
        }
        else
        {
          delegate->onPlaylistRowClick(row, ctrl, shift);
        }
        redraw();
        return;
      }
    }

    if (window_kind == tt::skin::SkinWindowKind::Lyric && delegate)
    {
      tt::core::RectI const lrc_rc = lyricAreaBoundsPublic();
      if (!lrc_rc.empty() && lrc_rc.contains(pt_i))
      {
        if (delegate->onLyricDragBegin(pt_i.x, pt_i.y))
        {
          dragging_lyric = true;
          SetCapture(window_hwnd);
          SetCursor(LoadCursorW(nullptr, IDC_HAND));
          redraw();
          return;
        }
      }
    }

    dragging_window = true;
    GetCursorPos(&drag_start_cursor);
    GetWindowRect(window_hwnd, &drag_start_rect);
    collectDockedSiblings();
    SetCapture(window_hwnd);
  }
  else if (type == tt::core::PointerEventType::ButtonUp && dragging_window)
  {
    dragging_window = false;
    docked_siblings.clear();
    if (GetCapture() == window_hwnd)
      ReleaseCapture();
    POINT cur_sc{};
    GetCursorPos(&cur_sc);
    if (std::abs(cur_sc.x - drag_start_cursor.x) <= 3 &&
        std::abs(cur_sc.y - drag_start_cursor.y) <= 3 &&
        skin_win && delegate)
    {
      tt::core::PointI const pt_i{
          static_cast<int>(std::lround(design_pt.x)),
          static_cast<int>(std::lround(design_pt.y))};
      for (auto const& c : skin_win->controls)
      {
        if (c.type == tt::skin::SkinControlType::Visual && c.bounds.contains(pt_i))
        {
          delegate->onVisualClick();
          break;
        }
      }
    }
  }

  if (dirty)
  {
    for (auto const& tg : toggled_buttons)
      render_state.button_states[tg] = tt::core::ControlState::Pressed;
    redraw();
  }

  if (window_kind == tt::skin::SkinWindowKind::Playlist &&
      (type == tt::core::PointerEventType::Move ||
       type == tt::core::PointerEventType::Leave ||
       type == tt::core::PointerEventType::CaptureLost))
  {
    int up_f = 0;
    int dn_f = 0;
    int th_f = 0;
    if (type == tt::core::PointerEventType::Move)
    {
      int arrow_h = 14;
      tt::core::RectI const sb_rc = playlistScrollbarRect(arrow_h);
      tt::core::PointI const pt_i{static_cast<int>(std::lround(design_pt.x)), static_cast<int>(std::lround(design_pt.y))};
      if (!sb_rc.empty() && sb_rc.contains(pt_i))
      {
        if (pt_i.y < sb_rc.top() + arrow_h)
          up_f = 1;
        else if (pt_i.y >= sb_rc.bottom() - arrow_h)
          dn_f = 1;
        else
        {
          float ty = 0.0f;
          float th = 0.0f;
          float travel = 0.0f;
          computeScrollbarThumb(sb_rc, arrow_h, ty, th, travel);
          if (static_cast<float>(pt_i.y) >= ty && static_cast<float>(pt_i.y) < ty + th)
            th_f = 1;
        }
      }
    }
    if (up_f != render_state.playlist_sb_up_frame ||
        dn_f != render_state.playlist_sb_down_frame ||
        th_f != render_state.playlist_sb_thumb_frame)
    {
      render_state.playlist_sb_up_frame = up_f;
      render_state.playlist_sb_down_frame = dn_f;
      render_state.playlist_sb_thumb_frame = th_f;
      redraw();
    }
  }

  if (tooltip_hwnd && delegate)
  {
    std::wstring hover_tag = (hit_idx >= 0) ? controls[static_cast<size_t>(hit_idx)].tag : std::wstring();
    int hover_pl_row = -1;
    if (hover_tag.empty() && window_kind == tt::skin::SkinWindowKind::Playlist &&
        type == tt::core::PointerEventType::Move)
    {
      tt::core::PointI const pt_i{static_cast<int>(std::lround(design_pt.x)), static_cast<int>(std::lround(design_pt.y))};
      tt::core::RectI const list_rc = playlistListBounds();
      if (list_rc.contains(pt_i))
      {
        hover_pl_row = delegate->hitTestPlaylistRow(pt_i, list_rc);
        if (hover_pl_row >= 0)
          hover_tag = L"__pl_row_" + std::to_wstring(hover_pl_row);
      }
    }
    std::wstring tip;
    if (hover_pl_row >= 0)
      tip = delegate->getPlaylistRowTooltipText(hover_pl_row);
    else if (!hover_tag.empty())
      tip = delegate->getSkinTooltipText(hover_tag);
    if (hover_tag != last_tooltip_tag || tip != last_tooltip_text)
    {
      last_tooltip_tag = hover_tag;
      last_tooltip_text = tip;
      TOOLINFOW ti{};
      ti.cbSize = sizeof(ti);
      ti.hwnd = window_hwnd;
      ti.uId = reinterpret_cast<UINT_PTR>(window_hwnd);
      ti.lpszText = const_cast<LPWSTR>(tip.c_str());
      SendMessageW(tooltip_hwnd, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&ti));
      if (tip.empty())
        SendMessageW(tooltip_hwnd, TTM_POP, 0, 0);
    }
  }
}

void SkinHost::collectDockedSiblings()
{
  docked_siblings.clear();
  if (!delegate || (window_kind != tt::skin::SkinWindowKind::Player && window_kind != tt::skin::SkinWindowKind::Mini))
    return;
  for (SkinHost* sib : delegate->getSkinSiblings())
  {
    if (!sib || sib == this || !sib->isVisible() || !sib->hwnd())
      continue;
    RECT srect{};
    if (GetWindowRect(sib->hwnd(), &srect) && detail::areRectsDocked(drag_start_rect, srect))
      docked_siblings.push_back({sib, srect});
  }
}

void SkinHost::applySnapAndMove(POINT screen_pt)
{
  int const w = drag_start_rect.right - drag_start_rect.left;
  int const h = drag_start_rect.bottom - drag_start_rect.top;
  int nx = drag_start_rect.left + (screen_pt.x - drag_start_cursor.x);
  int ny = drag_start_rect.top + (screen_pt.y - drag_start_cursor.y);

  HMONITOR mon = MonitorFromPoint(screen_pt, MONITOR_DEFAULTTONEAREST);
  MONITORINFO mi{};
  mi.cbSize = sizeof(mi);
  if (GetMonitorInfoW(mon, &mi))
  {
    RECT const& wa = mi.rcWork;
    if (std::abs(nx - wa.left) <= detail::kSnapThresholdPx)
      nx = wa.left;
    else if (std::abs((nx + w) - wa.right) <= detail::kSnapThresholdPx)
      nx = wa.right - w;

    if (std::abs(ny - wa.top) <= detail::kSnapThresholdPx)
      ny = wa.top;
    else if (std::abs((ny + h) - wa.bottom) <= detail::kSnapThresholdPx)
      ny = wa.bottom - h;
  }

  if (delegate && docked_siblings.empty())
  {
    for (SkinHost* sib : delegate->getSkinSiblings())
    {
      if (!sib || sib == this || !sib->isVisible() || !sib->hwnd())
        continue;
      RECT sr{};
      if (!GetWindowRect(sib->hwnd(), &sr))
        continue;
      if (detail::rangesOverlap(ny, ny + h, sr.top, sr.bottom))
      {
        if (std::abs((nx + w) - sr.left) <= detail::kSnapThresholdPx)
          nx = sr.left - w;
        else if (std::abs(nx - sr.right) <= detail::kSnapThresholdPx)
          nx = sr.right;

        // Also snap top-to-top and bottom-to-bottom when horizontally adjacent
        if (detail::nearEdge(nx + w, sr.left) || detail::nearEdge(nx, sr.right))
        {
          if (std::abs(ny - sr.top) <= detail::kSnapThresholdPx)
            ny = sr.top;
          else if (std::abs((ny + h) - sr.bottom) <= detail::kSnapThresholdPx)
            ny = sr.bottom - h;
        }
      }
      if (detail::rangesOverlap(nx, nx + w, sr.left, sr.right))
      {
        if (std::abs((ny + h) - sr.top) <= detail::kSnapThresholdPx)
          ny = sr.top - h;
        else if (std::abs(ny - sr.bottom) <= detail::kSnapThresholdPx)
          ny = sr.bottom;

        // Also snap left-to-left and right-to-right when vertically adjacent
        if (detail::nearEdge(ny + h, sr.top) || detail::nearEdge(ny, sr.bottom))
        {
          if (std::abs(nx - sr.left) <= detail::kSnapThresholdPx)
            nx = sr.left;
          else if (std::abs((nx + w) - sr.right) <= detail::kSnapThresholdPx)
            nx = sr.right - w;
        }
      }
    }
  }

  int const dx = nx - drag_start_rect.left;
  int const dy = ny - drag_start_rect.top;
  SetWindowPos(window_hwnd, nullptr, nx, ny, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);

  for (auto const& ds : docked_siblings)
  {
    if (ds.host && ds.host->hwnd())
    {
      SetWindowPos(
          ds.host->hwnd(),
          nullptr,
          ds.start_rect.left + dx,
          ds.start_rect.top + dy,
          0, 0,
          SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
  }
}

LRESULT CALLBACK SkinHost::wndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
  SkinHost* self = reinterpret_cast<SkinHost*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  if (msg == WM_NCCREATE)
  {
    auto const* cs = reinterpret_cast<CREATESTRUCTW const*>(lparam);
    self = static_cast<SkinHost*>(cs->lpCreateParams);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    if (self)
      self->window_hwnd = hwnd;
  }
  if (self)
    return self->handleMessage(msg, wparam, lparam);
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

LRESULT SkinHost::handleMessage(UINT msg, WPARAM wparam, LPARAM lparam)
{
  switch (msg)
  {
    case WM_MOUSEMOVE:
    {
      if (!tracking_mouse)
      {
        TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, window_hwnd, 0};
        TrackMouseEvent(&tme);
        tracking_mouse = true;
      }
      if (dragging_scrollbar && delegate)
      {
        POINT cur_client{static_cast<short>(LOWORD(lparam)), static_cast<short>(HIWORD(lparam))};
        int const dpi = tt::win::windowDpi(window_hwnd);
        float const scale = static_cast<float>(dpi) / 96.0f;
        float const design_y = static_cast<float>(cur_client.y) / scale;
        int arrow_h = 14;
        tt::core::RectI const sb_rc = playlistScrollbarRect(arrow_h);
        tt::core::RectI const list_rc = playlistListBounds();
        float ty = 0.0f;
        float th = 0.0f;
        float travel = 0.0f;
        computeScrollbarThumb(sb_rc, arrow_h, ty, th, travel);
        float const new_ty = design_y - scrollbar_grab_offset;
        float const ratio = (travel > 0.5f)
            ? std::clamp((new_ty - static_cast<float>(sb_rc.top() + arrow_h)) / travel, 0.0f, 1.0f)
            : 0.0f;
        delegate->onPlaylistScrollToRatio(ratio, list_rc.height);
        redraw();
        return 0;
      }
      if ((pending_track_drag || dragging_tracks) && delegate)
      {
        POINT cur_client{static_cast<short>(LOWORD(lparam)), static_cast<short>(HIWORD(lparam))};
        if (!dragging_tracks && std::abs(cur_client.y - track_drag_start_pt.y) >= 4)
          dragging_tracks = true;
        if (dragging_tracks)
        {
          int const dpi = tt::win::windowDpi(window_hwnd);
          float const scale = static_cast<float>(dpi) / 96.0f;
          tt::core::PointI const pt_i{
              static_cast<int>(std::lround(static_cast<float>(cur_client.x) / scale)),
              static_cast<int>(std::lround(static_cast<float>(cur_client.y) / scale))};
          tt::core::RectI const list_rc = playlistListBounds();
          delegate->onPlaylistTrackDragMove(pt_i, list_rc);
          redraw();
        }
        return 0;
      }
      if (dragging_splitter && delegate)
      {
        POINT cur_client{static_cast<short>(LOWORD(lparam)), static_cast<short>(HIWORD(lparam))};
        int const dpi = tt::win::windowDpi(window_hwnd);
        float const scale = static_cast<float>(dpi) / 96.0f;
        int const design_x = static_cast<int>(std::lround(static_cast<float>(cur_client.x) / scale));
        tt::core::RectI const list_rc = playlistListBounds();
        delegate->onPlaylistSplitterDrag(design_x - list_rc.left(), list_rc.width);
        redraw();
        return 0;
      }
      if (dragging_window)
      {
        POINT cur{};
        GetCursorPos(&cur);
        applySnapAndMove(cur);
        return 0;
      }
      POINT pt{static_cast<short>(LOWORD(lparam)), static_cast<short>(HIWORD(lparam))};
      handlePointer(tt::core::PointerEventType::Move, pt);
      return 0;
    }

    case WM_LBUTTONDOWN:
    {
      POINT pt{static_cast<short>(LOWORD(lparam)), static_cast<short>(HIWORD(lparam))};
      handlePointer(tt::core::PointerEventType::ButtonDown, pt);
      return 0;
    }

    case WM_LBUTTONUP:
    {
      if (dragging_scrollbar)
      {
        dragging_scrollbar = false;
        render_state.playlist_sb_thumb_frame = 1;
        if (GetCapture() == window_hwnd)
          ReleaseCapture();
        redraw();
        return 0;
      }
      if (render_state.playlist_sb_up_frame == 2 || render_state.playlist_sb_down_frame == 2)
      {
        render_state.playlist_sb_up_frame = 0;
        render_state.playlist_sb_down_frame = 0;
        redraw();
      }
      if (pending_track_drag || dragging_tracks)
      {
        bool const was_dragging = dragging_tracks;
        pending_track_drag = false;
        dragging_tracks = false;
        if (GetCapture() == window_hwnd)
          ReleaseCapture();
        if (was_dragging && delegate)
        {
          POINT cur_client{static_cast<short>(LOWORD(lparam)), static_cast<short>(HIWORD(lparam))};
          int const dpi = tt::win::windowDpi(window_hwnd);
          float const scale = static_cast<float>(dpi) / 96.0f;
          tt::core::PointI const pt_i{
              static_cast<int>(std::lround(static_cast<float>(cur_client.x) / scale)),
              static_cast<int>(std::lround(static_cast<float>(cur_client.y) / scale))};
          tt::core::RectI const list_rc = playlistListBounds();
          delegate->onPlaylistTrackDragDrop(pt_i, list_rc);
          redraw();
        }
        return 0;
      }
      if (dragging_splitter)
      {
        dragging_splitter = false;
        if (GetCapture() == window_hwnd)
          ReleaseCapture();
        return 0;
      }
      POINT pt{static_cast<short>(LOWORD(lparam)), static_cast<short>(HIWORD(lparam))};
      handlePointer(tt::core::PointerEventType::ButtonUp, pt);
      return 0;
    }

    case WM_LBUTTONDBLCLK:
    {
      if (!delegate)
        return 0;
      int const dpi = tt::win::windowDpi(window_hwnd);
      float const scale = static_cast<float>(dpi) / 96.0f;
      tt::core::PointI const design_pt{
          static_cast<int>(std::lround(static_cast<float>(static_cast<short>(LOWORD(lparam))) / scale)),
          static_cast<int>(std::lround(static_cast<float>(static_cast<short>(HIWORD(lparam))) / scale))};
      if (window_kind == tt::skin::SkinWindowKind::Playlist)
      {
        tt::core::RectI const list_rc = playlistListBounds();
        if (list_rc.contains(design_pt))
        {
          int const row = delegate->hitTestPlaylistRow(design_pt, list_rc);
          if (row >= 0)
            delegate->onPlaylistRowDoubleClick(row);
        }
      }
      else if (window_kind == tt::skin::SkinWindowKind::Player || window_kind == tt::skin::SkinWindowKind::Mini)
      {
        bool on_interactive = false;
        for (auto const& c : controls)
        {
          if ((c.is_slider && c.slider.bounds().contains(design_pt)) ||
              (!c.is_slider && c.button.bounds().contains(design_pt)))
          {
            on_interactive = true;
            break;
          }
        }
        if (!on_interactive && skin_win)
        {
          bool on_text_or_led = false;
          for (auto const& c : skin_win->controls)
          {
            tt::core::RectI const r = anchorControlBounds(c);
            if (!r.contains(design_pt))
              continue;
            if (c.tag == L"info")
            {
              delegate->onMainInfoDoubleClick();
              return 0;
            }
            if (c.type == tt::skin::SkinControlType::Led ||
                c.type == tt::skin::SkinControlType::Text ||
                c.type == tt::skin::SkinControlType::Visual)
            {
              on_text_or_led = true;
            }
          }
          if (!on_text_or_led)
            delegate->onMainBlankDoubleClick();
        }
      }
      return 0;
    }

    case WM_MOUSEWHEEL:
    {
      if (window_kind == tt::skin::SkinWindowKind::Playlist && delegate)
      {
        int const zdelta = GET_WHEEL_DELTA_WPARAM(wparam);
        int const lines = -zdelta / WHEEL_DELTA * 3 * 20;
        tt::core::RectI const list_rc = playlistListBounds();
        delegate->onPlaylistWheel(lines, list_rc.height);
        redraw();
      }
      return 0;
    }

    case WM_MENUSELECT:
    {
      auto hideMenuTip = [&]() {
        if (menu_tooltip_hwnd)
        {
          TTTOOLINFOW ti{};
          ti.cbSize = sizeof(ti);
          ti.hwnd = window_hwnd;
          ti.uId = 1;
          SendMessageW(menu_tooltip_hwnd, TTM_TRACKACTIVATE, FALSE, reinterpret_cast<LPARAM>(&ti));
        }
      };
      UINT const flags = HIWORD(wparam);
      if (!delegate || (flags == 0xFFFFU && lparam == 0) ||
          (flags & (MF_POPUP | MF_SEPARATOR | MF_DISABLED | MF_GRAYED)) != 0)
      {
        hideMenuTip();
        return 0;
      }
      std::wstring tip = delegate->getMenuCommandTip(static_cast<UINT>(LOWORD(wparam)));
      if (tip.empty())
      {
        hideMenuTip();
        return 0;
      }
      if (!menu_tooltip_hwnd)
      {
        menu_tooltip_hwnd = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
            TOOLTIPS_CLASSW,
            nullptr,
            WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP,
            CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
            window_hwnd,
            nullptr,
            GetModuleHandleW(nullptr),
            nullptr);
        if (menu_tooltip_hwnd)
        {
          TTTOOLINFOW ti{};
          ti.cbSize = sizeof(ti);
          ti.uFlags = TTF_TRACK | TTF_ABSOLUTE;
          ti.hwnd = window_hwnd;
          ti.uId = 1;
          ti.lpszText = const_cast<LPWSTR>(L"");
          SendMessageW(menu_tooltip_hwnd, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&ti));
          SendMessageW(menu_tooltip_hwnd, TTM_SETMAXTIPWIDTH, 0, 420);
        }
      }
      if (menu_tooltip_hwnd)
      {
        TTTOOLINFOW ti{};
        ti.cbSize = sizeof(ti);
        ti.hwnd = window_hwnd;
        ti.uId = 1;
        ti.lpszText = tip.data();
        SendMessageW(menu_tooltip_hwnd, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&ti));
        POINT cur{};
        GetCursorPos(&cur);
        SendMessageW(menu_tooltip_hwnd, TTM_TRACKPOSITION, 0, MAKELPARAM(cur.x + 16, cur.y + 20));
        SendMessageW(menu_tooltip_hwnd, TTM_TRACKACTIVATE, TRUE, reinterpret_cast<LPARAM>(&ti));
      }
      return 0;
    }

    case WM_EXITMENULOOP:
      if (menu_tooltip_hwnd)
      {
        TTTOOLINFOW ti{};
        ti.cbSize = sizeof(ti);
        ti.hwnd = window_hwnd;
        ti.uId = 1;
        SendMessageW(menu_tooltip_hwnd, TTM_TRACKACTIVATE, FALSE, reinterpret_cast<LPARAM>(&ti));
      }
      return 0;

    case WM_HOTKEY:
      if (delegate)
        delegate->onGlobalHotKey(static_cast<int>(wparam));
      return 0;

    case WM_KEYDOWN:
    {
      if (wparam == VK_ESCAPE && delegate)
        delegate->onSkinEscapeKey();
      if (window_kind == tt::skin::SkinWindowKind::Playlist && delegate)
      {
        UINT const vk = static_cast<UINT>(wparam);
        bool const ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        bool const shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        tt::core::RectI const list_rc = playlistListBounds();
        delegate->onPlaylistKeyDown(vk, ctrl, shift, list_rc.height);
        redraw();
        return 0;
      }
      break;
    }

    case WM_CHAR:
    {
      if (window_kind == tt::skin::SkinWindowKind::Playlist && delegate)
      {
        wchar_t const ch = static_cast<wchar_t>(wparam);
        if (ch >= 32)
        {
          tt::core::RectI const list_rc = playlistListBounds();
          delegate->onPlaylistTypeChar(ch, list_rc.height);
          redraw();
        }
        return 0;
      }
      break;
    }

    case WM_MOUSELEAVE:
      tracking_mouse = false;
      handlePointer(tt::core::PointerEventType::Leave, {-1, -1});
      return 0;

    case WM_CAPTURECHANGED:
      dragging_window = false;
      if (dragging_lyric)
      {
        dragging_lyric = false;
        if (delegate)
          delegate->onLyricDragCancel();
        redraw();
      }
      dragging_splitter = false;
      dragging_scrollbar = false;
      pending_track_drag = false;
      dragging_tracks = false;
      docked_siblings.clear();
      if (active_control_idx >= 0)
      {
        handlePointer(tt::core::PointerEventType::CaptureLost, {-1, -1});
        active_control_idx = -1;
      }
      return 0;

    case WM_RBUTTONUP:
    {
      POINT pt{static_cast<short>(LOWORD(lparam)), static_cast<short>(HIWORD(lparam))};
      ClientToScreen(window_hwnd, &pt);
      if (window_kind == tt::skin::SkinWindowKind::Playlist && delegate)
      {
        if (GetFocus() != window_hwnd)
          SetFocus(window_hwnd);
        tt::core::PointI const design_pt = screenToDesignPoint(pt);
        tt::core::RectI const list_rc = playlistListBounds();
        if (delegate->isInPlaylistLeftPane(design_pt, list_rc))
        {
          delegate->onPlaylistPaneFocus(true);
          int const list_idx = delegate->hitTestPlaylistList(design_pt, list_rc);
          if (list_idx >= 0)
            delegate->onPlaylistListClick(list_idx);
          redraw();
        }
        else
        {
          delegate->onPlaylistPaneFocus(false);
          int const row = delegate->hitTestPlaylistRow(design_pt, list_rc);
          if (row >= 0 && !delegate->isPlaylistRowSelected(row))
            delegate->onPlaylistRowClick(row, false, false);
          redraw();
        }
      }
      if (delegate)
        delegate->onSkinContextMenu(pt, this);
      return 0;
    }

    case WM_COPYDATA:
    {
      auto const* cds = reinterpret_cast<COPYDATASTRUCT const*>(lparam);
      if (cds && cds->dwData == 0x54545031 && cds->lpData && cds->cbData >= sizeof(wchar_t) && delegate)
      {
        std::wstring_view raw(
            static_cast<wchar_t const*>(cds->lpData),
            cds->cbData / sizeof(wchar_t));
        while (!raw.empty() && raw.back() == L'\0')
          raw.remove_suffix(1);
        std::vector<std::filesystem::path> paths;
        size_t pos = 0;
        while (pos < raw.size())
        {
          size_t next = raw.find(L'\n', pos);
          if (next == std::wstring_view::npos)
            next = raw.size();
          if (next > pos)
            paths.emplace_back(raw.substr(pos, next - pos));
          pos = next + 1;
        }
        if (!paths.empty())
          delegate->onSkinDropFiles(paths, this, true);
        return TRUE;
      }
      break;
    }

    case WM_DROPFILES:
    {
      HDROP hdrop = reinterpret_cast<HDROP>(wparam);
      UINT const count = DragQueryFileW(hdrop, 0xFFFFFFFF, nullptr, 0);
      std::vector<std::filesystem::path> paths;
      paths.reserve(count);
      for (UINT i = 0; i < count; ++i)
      {
        UINT const len = DragQueryFileW(hdrop, i, nullptr, 0);
        std::wstring buf(len + 1, L'\0');
        if (DragQueryFileW(hdrop, i, buf.data(), len + 1) > 0)
        {
          buf.resize(len);
          paths.emplace_back(std::move(buf));
        }
      }
      DragFinish(hdrop);
      if (!paths.empty() && delegate)
        delegate->onSkinDropFiles(paths, this, false);
      return 0;
    }

    case WM_SETTINGCHANGE:
    {
      if (window_kind == tt::skin::SkinWindowKind::Player &&
          tt::win::isImmersiveColorSetChange(lparam) && delegate)
      {
        delegate->onSystemThemeChanged();
      }
      return 0;
    }

    case WM_DPICHANGED:
      updateWindowSizeForDpi();
      redraw();
      return 0;

    case WM_DISPLAYCHANGE:
      tt::win::clampWindowToVisibleWorkArea(window_hwnd);
      redraw();
      return 0;

    case WM_POWERBROADCAST:
      if (wparam == PBT_APMSUSPEND && delegate)
        delegate->onPowerSuspend();
      else if ((wparam == PBT_APMRESUMEAUTOMATIC || wparam == PBT_APMRESUMESUSPEND) && delegate)
        delegate->onPowerResume();
      return TRUE;

    case WM_SETFOCUS:
    case WM_KILLFOCUS:
      redraw();
      return 0;

    case WM_ACTIVATE:
    {
      if (LOWORD(wparam) != WA_INACTIVE)
      {
        HWND prev = reinterpret_cast<HWND>(lparam);
        bool const from_external = (!prev || GetWindowThreadProcessId(prev, nullptr) != GetCurrentThreadId());
        if (from_external)
        {
          HWND owner = GetWindow(window_hwnd, GW_OWNER);
          if (owner && IsWindow(owner))
            SetWindowPos(owner, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
          if (delegate && window_kind == tt::skin::SkinWindowKind::Player)
            delegate->onMainWindowActivated();
        }
      }
      return 0;
    }

    case WM_NCHITTEST:
    {
      if (window_kind == tt::skin::SkinWindowKind::Lyric && render_state.mini_lyric_mode)
      {
        RECT wr{};
        GetWindowRect(window_hwnd, &wr);
        int const x = static_cast<short>(LOWORD(lparam));
        int const border = std::max(5, static_cast<int>(std::lround(5.0f * effectiveScale())));
        if (x <= wr.right && x > wr.right - border)
          return HTRIGHT;
        return HTCLIENT;
      }
      if ((window_kind == tt::skin::SkinWindowKind::Playlist || window_kind == tt::skin::SkinWindowKind::Lyric) &&
          skin_win && skin_win->has_resize_rect)
      {
        RECT wr{};
        GetWindowRect(window_hwnd, &wr);
        int const x = static_cast<short>(LOWORD(lparam));
        int const y = static_cast<short>(HIWORD(lparam));
        int const border = std::max(5, MulDiv(6, tt::win::windowDpi(window_hwnd), 96));
        bool const left = (x >= wr.left && x < wr.left + border);
        bool const right = (x <= wr.right && x > wr.right - border);
        bool const top = (y >= wr.top && y < wr.top + border);
        bool const bottom = (y <= wr.bottom && y > wr.bottom - border);
        if (top && left) return HTTOPLEFT;
        if (top && right) return HTTOPRIGHT;
        if (bottom && left) return HTBOTTOMLEFT;
        if (bottom && right) return HTBOTTOMRIGHT;
        if (left) return HTLEFT;
        if (right) return HTRIGHT;
        if (top) return HTTOP;
        if (bottom) return HTBOTTOM;
      }
      return HTCLIENT;
    }

    case WM_GETMINMAXINFO:
    {
      if (window_kind == tt::skin::SkinWindowKind::Lyric && render_state.mini_lyric_mode)
      {
        auto* mmi = reinterpret_cast<MINMAXINFO*>(lparam);
        float const scale = effectiveScale();
        int const min_w = std::max(50, static_cast<int>(std::lround(50.0f * scale)));
        int const dh = mini_lyric_fixed_h > 0 ? mini_lyric_fixed_h : activeDesignSize().height;
        int const fixed_h = std::max(16, static_cast<int>(std::lround(static_cast<float>(dh) * scale)));
        mmi->ptMinTrackSize.x = min_w;
        mmi->ptMinTrackSize.y = fixed_h;
        mmi->ptMaxTrackSize.y = fixed_h;
        return 0;
      }
      if ((window_kind == tt::skin::SkinWindowKind::Playlist || window_kind == tt::skin::SkinWindowKind::Lyric) && skin_win)
      {
        auto* mmi = reinterpret_cast<MINMAXINFO*>(lparam);
        int const dpi = window_hwnd ? tt::win::windowDpi(window_hwnd) : 96;
        float const scale = static_cast<float>(dpi) / 96.0f;
        tt::core::SizeI const min_d = designSize();
        mmi->ptMinTrackSize.x = std::max(120, static_cast<int>(std::lround(static_cast<float>(min_d.width) * scale)));
        mmi->ptMinTrackSize.y = std::max(120, static_cast<int>(std::lround(static_cast<float>(min_d.height) * scale)));
        return 0;
      }
      break;
    }

    case WM_SETCURSOR:
    {
      if (LOWORD(lparam) == HTCLIENT)
      {
        if (window_kind == tt::skin::SkinWindowKind::Lyric && dragging_lyric)
        {
          SetCursor(LoadCursorW(nullptr, IDC_HAND));
          return TRUE;
        }
        POINT pt{};
        GetCursorPos(&pt);
        ScreenToClient(window_hwnd, &pt);
        float const scale = effectiveScale();
        tt::core::PointI const design_pt{
            static_cast<int>(std::lround(static_cast<float>(pt.x) / scale)),
            static_cast<int>(std::lround(static_cast<float>(pt.y) / scale))};
        if (window_kind == tt::skin::SkinWindowKind::Playlist && delegate)
        {
          tt::core::RectI const list_rc = playlistListBounds();
          if (dragging_splitter || delegate->isOnPlaylistSplitter(design_pt, list_rc))
          {
            SetCursor(LoadCursorW(nullptr, IDC_SIZEWE));
            return TRUE;
          }
        }
        if (skin_win && !render_state.hide_skin_chrome &&
            (window_kind == tt::skin::SkinWindowKind::Player ||
             window_kind == tt::skin::SkinWindowKind::Mini ||
             window_kind == tt::skin::SkinWindowKind::Equalizer))
        {
          for (auto const& b : controls)
          {
            if (b.tag == L"title" || b.tag == L"toolbar")
              continue;
            if (b.tag == L"pause" && !render_state.is_playing)
              continue;
            if (b.tag == L"play" && render_state.is_playing)
              continue;
            if (b.tag == L"mute" && render_state.is_muted)
              continue;
            if (b.tag == L"unmute" && !render_state.is_muted)
              continue;
            if (b.tag.rfind(L"mode_", 0) == 0 && b.tag != render_state.active_play_mode_tag)
              continue;
            tt::core::RectI const& r = b.is_slider ? b.slider.bounds() : b.button.bounds();
            if (r.contains(design_pt))
            {
              SetCursor(LoadCursorW(nullptr, IDC_HAND));
              return TRUE;
            }
          }
          for (auto const& c : skin_win->controls)
          {
            if (c.type == tt::skin::SkinControlType::Icon)
            {
              tt::core::RectI const r = anchorControlBounds(c);
              if (r.contains(design_pt))
              {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
              }
            }
          }
        }
      }
      break;
    }

    case WM_SIZING:
    {
      if ((window_kind == tt::skin::SkinWindowKind::Playlist || window_kind == tt::skin::SkinWindowKind::Lyric) && delegate)
      {
        RECT* rc = reinterpret_cast<RECT*>(lparam);
        if (window_kind == tt::skin::SkinWindowKind::Lyric && render_state.mini_lyric_mode)
        {
          float const scale = effectiveScale();
          int const dh = mini_lyric_fixed_h > 0 ? mini_lyric_fixed_h : activeDesignSize().height;
          int const fixed_h = std::max(16, static_cast<int>(std::lround(static_cast<float>(dh) * scale)));
          rc->bottom = rc->top + fixed_h;
          int const min_w = std::max(50, static_cast<int>(std::lround(50.0f * scale)));
          if (rc->right - rc->left < min_w)
            rc->right = rc->left + min_w;
        }
        bool const sizing_left = (wparam == WMSZ_LEFT || wparam == WMSZ_TOPLEFT || wparam == WMSZ_BOTTOMLEFT);
        bool const sizing_right = (wparam == WMSZ_RIGHT || wparam == WMSZ_TOPRIGHT || wparam == WMSZ_BOTTOMRIGHT);
        bool const sizing_top = (wparam == WMSZ_TOP || wparam == WMSZ_TOPLEFT || wparam == WMSZ_TOPRIGHT);
        bool const sizing_bottom = (wparam == WMSZ_BOTTOM || wparam == WMSZ_BOTTOMLEFT || wparam == WMSZ_BOTTOMRIGHT);
        for (SkinHost* sib : delegate->getSkinSiblings())
        {
          if (!sib || sib == this || !sib->isVisible() || !sib->hwnd())
            continue;
          RECT sr{};
          if (!GetWindowRect(sib->hwnd(), &sr))
            continue;
          if (sizing_left)
          {
            if (std::abs(rc->left - sr.left) <= detail::kSnapThresholdPx)
              rc->left = sr.left;
            else if (std::abs(rc->left - sr.right) <= detail::kSnapThresholdPx)
              rc->left = sr.right;
          }
          if (sizing_right)
          {
            if (std::abs(rc->right - sr.right) <= detail::kSnapThresholdPx)
              rc->right = sr.right;
            else if (std::abs(rc->right - sr.left) <= detail::kSnapThresholdPx)
              rc->right = sr.left;
          }
          if (sizing_top)
          {
            if (std::abs(rc->top - sr.top) <= detail::kSnapThresholdPx)
              rc->top = sr.top;
            else if (std::abs(rc->top - sr.bottom) <= detail::kSnapThresholdPx)
              rc->top = sr.bottom;
          }
          if (sizing_bottom)
          {
            if (std::abs(rc->bottom - sr.bottom) <= detail::kSnapThresholdPx)
              rc->bottom = sr.bottom;
            else if (std::abs(rc->bottom - sr.top) <= detail::kSnapThresholdPx)
              rc->bottom = sr.top;
          }
        }
        return TRUE;
      }
      break;
    }

    case WM_MOVE:
      if (delegate)
        delegate->onSkinWindowMovedOrSized(this);
      return 0;

    case WM_SIZE:
    {
      if (!resizing_window &&
          (window_kind == tt::skin::SkinWindowKind::Playlist || window_kind == tt::skin::SkinWindowKind::Lyric) &&
          skin_win && wparam != SIZE_MINIMIZED)
      {
        int const px_w = LOWORD(lparam);
        int const px_h = HIWORD(lparam);
        float const scale = effectiveScale();
        if (px_w > 0 && px_h > 0 && scale > 0.0f)
        {
          render_state.override_design_size = {
              std::max(1, static_cast<int>(std::lround(static_cast<float>(px_w) / scale))),
              std::max(1, static_cast<int>(std::lround(static_cast<float>(px_h) / scale)))};
          rebuildControls();
          redraw();
        }
      }
      if (delegate)
        delegate->onSkinWindowMovedOrSized(this);
      return 0;
    }

    case WM_TIMER:
      if (delegate)
        delegate->onTimer(wparam);
      return 0;

    case WM_CLOSE:
      if (window_kind == tt::skin::SkinWindowKind::Player || window_kind == tt::skin::SkinWindowKind::Mini)
      {
        if (delegate)
          delegate->onMainWindowClose();
      }
      else
      {
        if (delegate)
          delegate->onAuxiliaryWindowClose(window_kind);
      }
      return 0;

    case WM_ERASEBKGND:
      return 1;

    case WM_DESTROY:
      if (window_kind == tt::skin::SkinWindowKind::Player)
        PostQuitMessage(0);
      window_hwnd = nullptr;
      return 0;
  }

  if (msg == kTrayCallbackMsg)
  {
    if (delegate)
      delegate->onTrayIconEvent(lparam);
    return 0;
  }

  return DefWindowProcW(window_hwnd, msg, wparam, lparam);
}

} // namespace tt::app
