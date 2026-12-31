#include "app/desktop_lyrics_window.hpp"

#include <commctrl.h>

#include "core/fonts.hpp"
#include "core/logger.hpp"
#include "win/dpi.hpp"
#include "win/theme.hpp"

#include <windowsx.h>

#include <algorithm>
#include <cmath>

namespace tt::app {

namespace detail {

constexpr wchar_t const* kControlClass = L"TTPlayerRebuildDeskLrcCtrl";
constexpr wchar_t const* kPaintClass = L"TTPlayerRebuildDeskLrcPaint";
constexpr wchar_t const* kBarClass = L"TTPlayerRebuildDeskLrcBar";
constexpr UINT_PTR kHoverCheckTimer = 1;
constexpr int kBarHeightLogical = 28;
constexpr int kBarGapLogical = 4;

enum BarBtnId {
  BtnPrev = 0,
  BtnPlayPause = 1,
  BtnNext = 2,
  BtnTwoLines = 3,
  BtnKaraoke = 4,
  BtnZoomIn = 5,
  BtnZoomOut = 6,
  BtnLock = 7,
  BtnTopmost = 8,
  BtnReturn = 9,
  BtnClose = 10,
  BtnCount = 11,
  BtnList = 12,
  BtnSettings = 13
};

enum MenuCmd {
  CmdPrev = 1,
  CmdPlayPause = 2,
  CmdNext = 3,
  CmdOneLine = 4,
  CmdTwoLines = 5,
  CmdKaraoke = 6,
  CmdTopmost = 7,
  CmdAdjustCurAdv = 8,
  CmdAdjustCurDel = 9,
  CmdAdjustAfterAdv = 10,
  CmdAdjustAfterDel = 11,
  CmdAdjustAllAdv = 12,
  CmdAdjustAllDel = 13,
  CmdAdjustAllCustom = 14,
  CmdBgPassthrough = 15,
  CmdLock = 16,
  CmdReturn = 17,
  CmdOptions = 18,
  CmdProfile0 = 20,
  CmdProfile1 = 21,
  CmdProfile2 = 22
};

D2D1_COLOR_F argbToColorF(std::uint32_t argb, float alpha_mul = 1.0f) noexcept
{
  float const a = static_cast<float>((argb >> 24) & 0xFFU) / 255.0f * alpha_mul;
  float const r = static_cast<float>((argb >> 16) & 0xFFU) / 255.0f;
  float const g = static_cast<float>((argb >> 8) & 0xFFU) / 255.0f;
  float const b = static_cast<float>(argb & 0xFFU) / 255.0f;
  return D2D1::ColorF(r, g, b, a);
}

struct DesktopLyricViewport {
  float source_x = 0.0f;
  float dest_x = 0.0f;
  float played_right = 0.0f;
};

DesktopLyricViewport calcViewport(
    float text_w,
    float view_w,
    float played_px,
    int align_mode,
    int rows,
    int row) noexcept
{
  DesktopLyricViewport vp;
  if (text_w <= 0.0f || view_w <= 0.0f)
    return vp;
  played_px = std::clamp(played_px, 0.0f, text_w);
  if (text_w > view_w)
  {
    vp.source_x = std::clamp(played_px - view_w * 0.5f, 0.0f, text_w - view_w);
  }
  else
  {
    int eff = align_mode;
    if (eff == 3 && rows == 2)
      eff = (row == 0) ? 1 : 2;
    if (eff == 0)
      vp.dest_x = (view_w - text_w) * 0.5f;
    else if (eff == 2)
      vp.dest_x = view_w - text_w;
  }
  vp.played_right = vp.dest_x + played_px - vp.source_x;
  return vp;
}

bool registerWindowClasses(HINSTANCE inst, WNDPROC ctrl_proc, WNDPROC paint_proc, WNDPROC bar_proc)
{
  static bool registered = false;
  if (registered)
    return true;

  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.hInstance = inst;
  wc.hCursor = LoadCursorW(nullptr, IDC_SIZEALL);
  wc.lpfnWndProc = ctrl_proc;
  wc.lpszClassName = kControlClass;
  if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
    return false;

  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.lpfnWndProc = paint_proc;
  wc.lpszClassName = kPaintClass;
  if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
    return false;

  wc.hCursor = LoadCursorW(nullptr, IDC_HAND);
  wc.lpfnWndProc = bar_proc;
  wc.lpszClassName = kBarClass;
  if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
    return false;

  registered = true;
  return true;
}

void pushLayeredSurface(HWND hwnd, HDC mem_dc, RECT const& rect)
{
  POINT pt_dst{rect.left, rect.top};
  SIZE sz{rect.right - rect.left, rect.bottom - rect.top};
  POINT pt_src{0, 0};
  BLENDFUNCTION bf{};
  bf.BlendOp = AC_SRC_OVER;
  bf.BlendFlags = 0;
  bf.SourceConstantAlpha = 255;
  bf.AlphaFormat = AC_SRC_ALPHA;
  if (!UpdateLayeredWindow(hwnd, nullptr, &pt_dst, &sz, mem_dc, &pt_src, 0, &bf, ULW_ALPHA))
  {
    TT_LOG_WARN(L"DesktopLyrics UpdateLayeredWindow failed: err=%lu rect=(%ld,%ld,%ld,%ld)",
                GetLastError(), rect.left, rect.top, rect.right, rect.bottom);
  }
}

} // namespace detail

bool DesktopLyricsWindow::DibSurface::ensure(ID2D1Factory* factory, int w, int h)
{
  if (w <= 0 || h <= 0 || !factory)
    return false;
  if (mem_dc && bmp && rt && width == w && height == h)
    return true;

  release();

  HDC screen_dc = GetDC(nullptr);
  mem_dc = CreateCompatibleDC(screen_dc);
  ReleaseDC(nullptr, screen_dc);
  if (!mem_dc)
    return false;

  BITMAPINFO bmi{};
  bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bmi.bmiHeader.biWidth = w;
  bmi.bmiHeader.biHeight = -h; // top-down
  bmi.bmiHeader.biPlanes = 1;
  bmi.bmiHeader.biBitCount = 32;
  bmi.bmiHeader.biCompression = BI_RGB;

  bmp = CreateDIBSection(mem_dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
  if (!bmp)
  {
    release();
    return false;
  }
  old_bmp = SelectObject(mem_dc, bmp);

  D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
      D2D1_RENDER_TARGET_TYPE_DEFAULT,
      D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
      96.0f,
      96.0f);

  HRESULT const hr = factory->CreateDCRenderTarget(&props, rt.GetAddressOf());
  if (FAILED(hr) || !rt)
  {
    release();
    return false;
  }
  rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);

  width = w;
  height = h;
  return true;
}

void DesktopLyricsWindow::DibSurface::release()
{
  rt.Reset();
  if (mem_dc && old_bmp)
    SelectObject(mem_dc, old_bmp);
  old_bmp = nullptr;
  if (bmp)
    DeleteObject(bmp);
  bmp = nullptr;
  if (mem_dc)
    DeleteDC(mem_dc);
  mem_dc = nullptr;
  bits = nullptr;
  width = 0;
  height = 0;
}

DesktopLyricsWindow::~DesktopLyricsWindow()
{
  destroy();
}

bool DesktopLyricsWindow::create(HINSTANCE inst, HWND owner, tt::render::GraphicsContext* gfx_in)
{
  destroy();
  instance = inst;
  owner_hwnd = owner;
  gfx = gfx_in;
  if (!instance || !gfx || !gfx->d2dFactory() || !gfx->dwriteFactory())
  {
    TT_LOG_WARN(L"DesktopLyrics create skipped: inst=%p gfx=%p d2d=%p dw=%p",
                instance, gfx, gfx ? gfx->d2dFactory() : nullptr, gfx ? gfx->dwriteFactory() : nullptr);
    return false;
  }

  if (!detail::registerWindowClasses(instance, controlWndProc, paintWndProc, barWndProc))
  {
    TT_LOG_WARN(L"DesktopLyrics registerWindowClasses failed: err=%lu", GetLastError());
    return false;
  }

  DWORD const ex_ctrl = WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST |
                        (style.locked ? WS_EX_TRANSPARENT : 0);
  control_hwnd = CreateWindowExW(
      ex_ctrl,
      detail::kControlClass,
      L"TTPlayerDeskLrcCtrl",
      WS_POPUP,
      win_rect.left,
      win_rect.top,
      win_rect.right - win_rect.left,
      win_rect.bottom - win_rect.top,
      owner_hwnd,
      nullptr,
      instance,
      this);

  DWORD const ex_paint = WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_TOPMOST;
  paint_hwnd = CreateWindowExW(
      ex_paint,
      detail::kPaintClass,
      L"TTPlayerDeskLrcPaint",
      WS_POPUP,
      win_rect.left,
      win_rect.top,
      win_rect.right - win_rect.left,
      win_rect.bottom - win_rect.top,
      owner_hwnd,
      nullptr,
      instance,
      this);

  DWORD const ex_bar = WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST;
  bar_hwnd = CreateWindowExW(
      ex_bar,
      detail::kBarClass,
      L"TTPlayerDeskLrcBar",
      WS_POPUP,
      win_rect.left,
      win_rect.top - 32,
      240,
      28,
      owner_hwnd,
      nullptr,
      instance,
      this);

  if (!control_hwnd || !paint_hwnd || !bar_hwnd)
  {
    TT_LOG_WARN(L"DesktopLyrics CreateWindowExW failed: ctrl=%p paint=%p err=%lu",
                control_hwnd, paint_hwnd, GetLastError());
    destroy();
    return false;
  }

  last_dpi = tt::win::windowDpi(control_hwnd);
  if (!bounds_initialized)
  {
    resetDefaultBounds();
    updateLayerPosAndStyle();
  }
  else
  {
    int const min_w = MulDiv(420, last_dpi, 96);
    int const min_h = MulDiv(148, last_dpi, 96);
    int const cur_w = win_rect.right - win_rect.left;
    int const cur_h = win_rect.bottom - win_rect.top;
    if (cur_w < min_w || cur_h < min_h)
    {
      int const nw = std::max(cur_w, MulDiv(820, last_dpi, 96));
      int const nh = std::max(cur_h, MulDiv(168, last_dpi, 96));
      int const cx = (win_rect.left + win_rect.right) / 2;
      int const bot = win_rect.bottom;
      win_rect = {cx - nw / 2, bot - nh, cx + nw / 2, bot};
      updateLayerPosAndStyle();
    }
  }
  rebuildTextFormat();
  buildToolbarLayout();

  bar_tooltip_hwnd = CreateWindowExW(
      WS_EX_TOPMOST,
      TOOLTIPS_CLASSW,
      nullptr,
      WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP,
      CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
      bar_hwnd,
      nullptr,
      instance,
      nullptr);
  if (bar_tooltip_hwnd)
  {
    TTTOOLINFOW ti{};
    ti.cbSize = sizeof(ti);
    ti.uFlags = TTF_SUBCLASS | TTF_IDISHWND;
    ti.hwnd = bar_hwnd;
    ti.uId = reinterpret_cast<UINT_PTR>(bar_hwnd);
    ti.lpszText = const_cast<LPWSTR>(L"");
    SendMessageW(bar_tooltip_hwnd, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&ti));
  }

  dirty_paint = true;
  TT_LOG_INFO(L"DesktopLyrics created: ctrl=%p paint=%p rect=(%ld,%ld,%ld,%ld) dpi=%d",
              control_hwnd, paint_hwnd, win_rect.left, win_rect.top, win_rect.right, win_rect.bottom, last_dpi);
  return true;
}

void DesktopLyricsWindow::destroy()
{
  if (control_hwnd && hover_timer_id)
  {
    KillTimer(control_hwnd, hover_timer_id);
    hover_timer_id = 0;
  }
  paint_surface.release();
  control_surface.release();
  bar_surface.release();
  line_cache[0].layout.Reset();
  line_cache[1].layout.Reset();
  text_format.Reset();
  bar_font.Reset();

  if (bar_tooltip_hwnd)
  {
    DestroyWindow(bar_tooltip_hwnd);
    bar_tooltip_hwnd = nullptr;
  }
  if (bar_hwnd)
  {
    DestroyWindow(bar_hwnd);
    bar_hwnd = nullptr;
  }
  if (paint_hwnd)
  {
    DestroyWindow(paint_hwnd);
    paint_hwnd = nullptr;
  }
  if (control_hwnd)
  {
    DestroyWindow(control_hwnd);
    control_hwnd = nullptr;
  }
  visible = false;
  hovering = false;
  dragging = false;
}

void DesktopLyricsWindow::setCallbacks(DesktopLyricsCallbacks cb)
{
  callbacks = std::move(cb);
}

void DesktopLyricsWindow::setSkin(tt::skin::SkinModel const* model, tt::render::SkinBitmapSet* bitmaps)
{
  skin_model = model;
  skin_bitmaps = bitmaps;
  using_skin_bar = false;
  skin_bar_bg_image.clear();
  icon_image_name.clear();
  icon_rect = {};
  skin_buttons.clear();
  if (skin_model && skin_bitmaps)
  {
    if (auto const* bar = skin_model->findWindow(tt::skin::SkinWindowKind::DesktopLyricBar))
    {
      using_skin_bar = true;
      skin_bar_bg_image = bar->image;
      for (auto const& c : bar->controls)
      {
        if (c.tag == L"icon")
        {
          icon_image_name = c.image;
          icon_rect = {c.bounds.x, c.bounds.y, c.bounds.x + c.bounds.width, c.bounds.y + c.bounds.height};
          continue;
        }
        int id = -1;
        wchar_t const* tip = L"";
        if (c.tag == L"prev") { id = detail::BtnPrev; tip = L"上一首"; }
        else if (c.tag == L"play") { id = detail::BtnPlayPause; tip = L"播放/暂停"; }
        else if (c.tag == L"pause") { id = detail::BtnPlayPause; tip = L"播放/暂停"; }
        else if (c.tag == L"next") { id = detail::BtnNext; tip = L"下一首"; }
        else if (c.tag == L"list") { id = detail::BtnList; tip = L"播放列表"; }
        else if (c.tag == L"settings") { id = detail::BtnSettings; tip = L"选项设置"; }
        else if (c.tag == L"kalaok" || c.tag == L"karaoke") { id = detail::BtnKaraoke; tip = L"卡拉OK"; }
        else if (c.tag == L"lines") { id = detail::BtnTwoLines; tip = L"单行/双行"; }
        else if (c.tag == L"lock") { id = detail::BtnLock; tip = L"锁定桌面歌词"; }
        else if (c.tag == L"ontop") { id = detail::BtnTopmost; tip = L"总在最前"; }
        else if (c.tag == L"return") { id = detail::BtnReturn; tip = L"返回窗口模式"; }
        else if (c.tag == L"close") { id = detail::BtnClose; tip = L"关闭桌面歌词"; }
        else if (c.tag == L"zoom_in") { id = detail::BtnZoomIn; tip = L"放大字体"; }
        else if (c.tag == L"zoom_out") { id = detail::BtnZoomOut; tip = L"缩小字体"; }
        else continue;
        ToolbarButton btn;
        btn.id = id;
        btn.tag = c.tag;
        btn.image_name = c.image;
        btn.rect = {c.bounds.x, c.bounds.y, c.bounds.x + c.bounds.width, c.bounds.y + c.bounds.height};
        btn.tooltip = tip;
        skin_buttons.push_back(std::move(btn));
      }
    }
  }
  buildToolbarLayout();
  syncAutoHeight();
  dirty_paint = true;
  if (visible)
  {
    renderLyricsLayer();
    renderControlLayer();
  }
}

void DesktopLyricsWindow::setLyrics(tt::lyrics::Lyrics const* lyrics_in)
{
  lyrics = lyrics_in;
  dirty_paint = true;
  if (visible)
    renderLyricsLayer();
}

void DesktopLyricsWindow::setFallbackText(std::wstring text)
{
  if (fallback_text != text)
  {
    fallback_text = std::move(text);
    dirty_paint = true;
    if (visible && (!lyrics || lyrics->empty()))
      renderLyricsLayer();
  }
}

void DesktopLyricsWindow::applyStyle(DesktopLyricsStyle const& style_in)
{
  bool const font_changed =
      (style.font_family != style_in.font_family) ||
      (style.font_size != style_in.font_size) ||
      (style.font_weight != style_in.font_weight) ||
      (style.font_italic != style_in.font_italic);
  bool const lines_changed = (style.two_lines != style_in.two_lines);
  bool const bg_changed =
      (style.show_bg != style_in.show_bg) ||
      (style.color_bg != style_in.color_bg) ||
      (style.bg_alpha != style_in.bg_alpha) ||
      (style.bg_passthrough != style_in.bg_passthrough);
  bool const lock_changed = (style.locked != style_in.locked);
  style = style_in;

  if (font_changed)
  {
    rebuildTextFormat();
    line_cache[0].layout.Reset();
    line_cache[1].layout.Reset();
  }
  if (font_changed || lines_changed)
    syncAutoHeight();
  if (paint_surface.rt)
    paint_surface.rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);

  if (lock_changed && control_hwnd)
  {
    if (style.locked)
    {
      hovering = false;
      dragging = false;
      hover_btn = -1;
      pressed_btn = -1;
      if (bar_hwnd)
        ShowWindow(bar_hwnd, SW_HIDE);
    }
    updateLayerPosAndStyle();
    renderControlLayer();
  }
  else if (bg_changed && visible)
  {
    renderControlLayer();
  }

  dirty_paint = true;
  if (visible)
  {
    renderLyricsLayer();
    renderControlLayer();
  }
}

void DesktopLyricsWindow::setVisible(bool vis)
{
  if (visible == vis)
    return;
  visible = vis;
  if (!control_hwnd || !paint_hwnd)
    return;

  if (visible)
  {
    updateLayerPosAndStyle();
    dirty_paint = true;
    renderLyricsLayer();
    renderControlLayer();
    ShowWindow(paint_hwnd, SW_SHOWNOACTIVATE);
    ShowWindow(control_hwnd, SW_SHOWNOACTIVATE);
  }
  else
  {
    hovering = false;
    dragging = false;
    if (hover_timer_id)
    {
      KillTimer(control_hwnd, hover_timer_id);
      hover_timer_id = 0;
    }
    ShowWindow(control_hwnd, SW_HIDE);
    ShowWindow(paint_hwnd, SW_HIDE);
    if (bar_hwnd)
      ShowWindow(bar_hwnd, SW_HIDE);
  }
}

void DesktopLyricsWindow::setBounds(int x, int y, int width, int height)
{
  int const w = std::max(260, width);
  int const h = std::max(80, height);
  win_rect = {x, y, x + w, y + h};
  bounds_initialized = true;
  buildToolbarLayout();
  if (control_hwnd && paint_hwnd)
  {
    updateLayerPosAndStyle();
    dirty_paint = true;
    if (visible)
    {
      renderLyricsLayer();
      renderControlLayer();
    }
  }
}

void DesktopLyricsWindow::resetDefaultBounds()
{
  HMONITOR mon = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
  MONITORINFO mi{};
  mi.cbSize = sizeof(mi);
  RECT work{0, 0, 1920, 1080};
  if (GetMonitorInfoW(mon, &mi))
    work = mi.rcWork;

  int const dpi = (control_hwnd ? tt::win::windowDpi(control_hwnd) : last_dpi);
  int const w = std::min(static_cast<int>(work.right - work.left - 80), MulDiv(820, dpi, 96));
  int const h = MulDiv(168, dpi, 96);
  int const x = work.left + (work.right - work.left - w) / 2;
  int const y = work.bottom - h - MulDiv(56, dpi, 96);
  win_rect = {x, y, x + w, y + h};
  bounds_initialized = true;
}

void DesktopLyricsWindow::updatePlayback(std::int64_t position_us, bool playing, bool paused)
{
  last_pos_us = position_us;
  bool const state_changed = (is_playing != playing || is_paused != paused);
  is_playing = playing;
  is_paused = paused;
  if (!visible)
    return;
  if (state_changed && hovering)
    renderControlLayer();
  renderLyricsLayer();
}

void DesktopLyricsWindow::redraw()
{
  dirty_paint = true;
  if (visible)
  {
    renderLyricsLayer();
    renderControlLayer();
  }
}

void DesktopLyricsWindow::updateLayerPosAndStyle()
{
  if (!control_hwnd || !paint_hwnd)
    return;
  LONG_PTR ex = GetWindowLongPtrW(control_hwnd, GWL_EXSTYLE);
  if (style.locked)
    ex |= WS_EX_TRANSPARENT;
  else
    ex &= ~WS_EX_TRANSPARENT;
  SetWindowLongPtrW(control_hwnd, GWL_EXSTYLE, ex);

  int const w = win_rect.right - win_rect.left;
  int const h = win_rect.bottom - win_rect.top;
  HWND const z_after = style.topmost ? HWND_TOPMOST : HWND_NOTOPMOST;
  // Strictly order from top to bottom: bar_hwnd > paint_hwnd (lyrics text) > control_hwnd (background + hit-test).
  HWND paint_after = z_after;
  if (bar_hwnd)
  {
    int const bw = std::max(1, static_cast<int>(skin_bar_rect.right - skin_bar_rect.left));
    int const bh = std::max(1, static_cast<int>(skin_bar_rect.bottom - skin_bar_rect.top));
    int const bx = win_rect.left + (w - bw) / 2;
    int const by = win_rect.top - bh;
    bar_win_rect = {bx, by, bx + bw, by + bh};
    SetWindowPos(bar_hwnd, z_after, bx, by, bw, bh, SWP_NOACTIVATE);
    paint_after = bar_hwnd;
  }
  SetWindowPos(paint_hwnd, paint_after, win_rect.left, win_rect.top, w, h, SWP_NOACTIVATE);
  SetWindowPos(control_hwnd, paint_hwnd, win_rect.left, win_rect.top, w, h, SWP_NOACTIVATE);
}

void DesktopLyricsWindow::rebuildTextFormat()
{
  text_format.Reset();
  bar_font.Reset();
  if (!gfx || !gfx->dwriteFactory())
    return;

  float const dpi_scale = static_cast<float>(last_dpi) / 96.0f;
  float const px_size = std::max(12.0f, static_cast<float>(style.font_size) * dpi_scale);

  auto const families = tt::core::parseFontFamilyList(style.font_family);
  std::wstring primary_family = families.empty() ? L"Microsoft YaHei UI" : families.front();
  DWRITE_FONT_WEIGHT const weight = static_cast<DWRITE_FONT_WEIGHT>(std::clamp(style.font_weight, 100, 900));
  DWRITE_FONT_STYLE const fstyle = style.font_italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL;

  gfx->dwriteFactory()->CreateTextFormat(
      primary_family.c_str(),
      nullptr,
      weight,
      fstyle,
      DWRITE_FONT_STRETCH_NORMAL,
      px_size,
      L"zh-CN",
      text_format.GetAddressOf());
  if (text_format)
  {
    text_format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    text_format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);

    tt::win::ComPtr<IDWriteTextLayout> probe;
    if (SUCCEEDED(gfx->dwriteFactory()->CreateTextLayout(L"Ag国", 3, text_format.Get(), 1000.0f, 500.0f, probe.GetAddressOf())) && probe)
    {
      DWRITE_TEXT_METRICS tm{};
      if (SUCCEEDED(probe->GetMetrics(&tm)) && tm.height > 4.0f)
        measured_line_h = std::ceil(tm.height);
    }

    // Attach comma-separated font-family fallback chain + default CJK chain + system fallback.
    tt::win::ComPtr<IDWriteFontFallbackBuilder> fb_builder;
    if (SUCCEEDED(gfx->dwriteFactory()->CreateFontFallbackBuilder(&fb_builder)) && fb_builder)
    {
      static DWRITE_UNICODE_RANGE const kAllRange{0x0000, 0x10FFFF};
      if (families.size() > 1)
      {
        std::vector<wchar_t const*> custom_ptrs;
        custom_ptrs.reserve(families.size());
        for (auto const& f : families)
          custom_ptrs.push_back(f.c_str());
        fb_builder->AddMapping(&kAllRange, 1, custom_ptrs.data(), static_cast<UINT32>(custom_ptrs.size()));
      }
      fb_builder->AddMapping(
          &kAllRange, 1,
          const_cast<wchar_t const**>(tt::core::kDefaultFontChain),
          static_cast<UINT32>(tt::core::kDefaultFontChainCount));
      tt::win::ComPtr<IDWriteFontFallback> sys_fb;
      if (SUCCEEDED(gfx->dwriteFactory()->GetSystemFontFallback(&sys_fb)) && sys_fb)
        fb_builder->AddMappings(sys_fb.Get());
      tt::win::ComPtr<IDWriteFontFallback> fb;
      tt::win::ComPtr<IDWriteTextFormat1> fmt1;
      if (SUCCEEDED(fb_builder->CreateFontFallback(&fb)) && fb &&
          SUCCEEDED(text_format->QueryInterface(IID_PPV_ARGS(&fmt1))) && fmt1)
      {
        fmt1->SetFontFallback(fb.Get());
      }
    }
  }

  gfx->dwriteFactory()->CreateTextFormat(
      L"Microsoft YaHei UI",
      nullptr,
      DWRITE_FONT_WEIGHT_NORMAL,
      DWRITE_FONT_STYLE_NORMAL,
      DWRITE_FONT_STRETCH_NORMAL,
      12.0f * dpi_scale,
      L"zh-CN",
      bar_font.GetAddressOf());
}

void DesktopLyricsWindow::syncAutoHeight()
{
  if (!control_hwnd || !paint_hwnd)
    return;
  float const dpi_scale = static_cast<float>(last_dpi) / 96.0f;
  int const pad_y = static_cast<int>(std::roundf(6.0f * dpi_scale));
  int const rows = style.two_lines ? 2 : 1;
  int const line_h = std::max(16, static_cast<int>(std::ceil(measured_line_h)));
  int const desired_h = std::max(static_cast<int>(std::roundf(44.0f * dpi_scale)), line_h * rows + pad_y * 2);
  if (std::abs((win_rect.bottom - win_rect.top) - desired_h) > 2)
  {
    int const cy = (win_rect.top + win_rect.bottom) / 2;
    win_rect.top = cy - desired_h / 2;
    win_rect.bottom = win_rect.top + desired_h;
    updateLayerPosAndStyle();
    dirty_paint = true;
  }
}

int DesktopLyricsWindow::hitTestResizeEdge(POINT client_pt) const noexcept
{
  if (style.locked)
    return 0;
  int const w = win_rect.right - win_rect.left;
  int const margin = std::max(6, MulDiv(6, last_dpi, 96));
  if (client_pt.x >= 0 && client_pt.x <= margin)
    return 1; // left edge
  if (client_pt.x >= w - margin && client_pt.x <= w)
    return 2; // right edge
  return 0;
}

void DesktopLyricsWindow::buildToolbarLayout()
{
  float const dpi_scale = static_cast<float>(last_dpi) / 96.0f;
  int const w = win_rect.right - win_rect.left;
  if (using_skin_bar && skin_bitmaps && !skin_bar_bg_image.empty())
  {
    tt::core::SizeI const bg_sz = skin_bitmaps->getImageSize(skin_bar_bg_image);
    int const bw = static_cast<int>(std::roundf(static_cast<float>(bg_sz.width > 0 ? bg_sz.width : 231) * dpi_scale));
    int const bh = static_cast<int>(std::roundf(static_cast<float>(bg_sz.height > 0 ? bg_sz.height : 25) * dpi_scale));
    skin_bar_rect = {0, 0, bw, bh};
    return;
  }

  int const btn_w = static_cast<int>(std::roundf(25.0f * dpi_scale));
  int const btn_h = static_cast<int>(std::roundf(21.0f * dpi_scale));
  int const gap = static_cast<int>(std::roundf(3.0f * dpi_scale));
  int const count = detail::BtnCount;
  int const total_w = count * btn_w + (count - 1) * gap + 8;
  skin_bar_rect = {0, 0, total_w, btn_h + 6};
  int const start_x = 4;
  int const top_y = 3;

  static wchar_t const* const kTips[detail::BtnCount] = {
      L"上一首",
      L"播放/暂停",
      L"下一首",
      L"单行/双行",
      L"卡拉OK",
      L"放大字体",
      L"缩小字体",
      L"锁定桌面歌词",
      L"总在最前",
      L"返回窗口模式",
      L"关闭桌面歌词"};

  for (int i = 0; i < count; ++i)
  {
    toolbar_buttons[i].id = i;
    toolbar_buttons[i].tooltip = kTips[i];
    toolbar_buttons[i].rect = {
        start_x + i * (btn_w + gap),
        top_y,
        start_x + i * (btn_w + gap) + btn_w,
        top_y + btn_h};
  }
}

int DesktopLyricsWindow::hitTestToolbar(POINT client_pt) const noexcept
{
  if (!hovering || style.locked)
    return -1;
  if (using_skin_bar && skin_bitmaps && !skin_buttons.empty())
  {
    float const dpi_scale = static_cast<float>(last_dpi) / 96.0f;
    for (size_t i = 0; i < skin_buttons.size(); ++i)
    {
      auto const& b = skin_buttons[i];
      bool const is_play_btn = (b.tag == L"play");
      bool const is_pause_btn = (b.tag == L"pause");
      if (is_play_btn && is_playing) continue;
      if (is_pause_btn && !is_playing) continue;
      RECT r{
          skin_bar_rect.left + static_cast<int>(std::roundf(static_cast<float>(b.rect.left) * dpi_scale)),
          skin_bar_rect.top + static_cast<int>(std::roundf(static_cast<float>(b.rect.top) * dpi_scale)),
          skin_bar_rect.left + static_cast<int>(std::roundf(static_cast<float>(b.rect.right) * dpi_scale)),
          skin_bar_rect.top + static_cast<int>(std::roundf(static_cast<float>(b.rect.bottom) * dpi_scale))};
      if (PtInRect(&r, client_pt))
        return b.id;
    }
    return -1;
  }
  for (int i = 0; i < detail::BtnCount; ++i)
  {
    if (PtInRect(&toolbar_buttons[i].rect, client_pt))
      return i;
  }
  return -1;
}

void DesktopLyricsWindow::ensureLineLayout(int slot, std::wstring const& text)
{
  if (slot < 0 || slot > 1 || !gfx || !gfx->dwriteFactory() || !text_format)
    return;
  CachedLine& c = line_cache[slot];
  if (c.layout && c.text == text && c.font_size == style.font_size && c.font_family == style.font_family)
    return;

  c.text = text;
  c.font_size = style.font_size;
  c.font_family = style.font_family;
  c.layout.Reset();
  c.width = 0.0f;
  c.height = 0.0f;

  if (text.empty())
    return;

  gfx->dwriteFactory()->CreateTextLayout(
      text.c_str(),
      static_cast<UINT32>(text.size()),
      text_format.Get(),
      16384.0f,
      200.0f,
      c.layout.GetAddressOf());
  if (!c.layout)
    return;

  DWRITE_TEXT_METRICS tm{};
  if (SUCCEEDED(c.layout->GetMetrics(&tm)))
  {
    c.width = std::ceil(tm.widthIncludingTrailingWhitespace);
    c.height = std::ceil(tm.height);
  }
}

void DesktopLyricsWindow::renderLyricsLayer()
{
  if (!paint_hwnd || !gfx || !gfx->d2dFactory())
    return;

  int w = win_rect.right - win_rect.left;
  int const h = win_rect.bottom - win_rect.top;
  if (w <= 0 || h <= 0)
    return;

  std::wstring row_text[2];
  int active_slot = -1;
  double active_progress = 0.0;
  int const rows = style.two_lines ? 2 : 1;

  if (!lyrics || lyrics->empty())
  {
    // Match Sonic/classic behavior: show the same track title text with unplayed color and no karaoke sweep.
    row_text[0] = fallback_text;
    active_slot = -1;
    active_progress = 0.0;
  }
  else
  {
    std::optional<size_t> const cur_idx = lyrics->lineAt(last_pos_us, style.lyric_advance_us);
    if (!cur_idx.has_value())
    {
      // Before first lyric timestamp: show first lyric line(s) in unplayed color without karaoke sweep.
      row_text[0] = lyrics->lines[0].text;
      if (rows == 2 && lyrics->lines.size() > 1)
        row_text[1] = lyrics->lines[1].text;
      active_slot = -1;
      active_progress = 0.0;
    }
    else
    {
      size_t const idx = *cur_idx;
      active_progress = style.karaoke_sweep ? lyrics->lineProgress(idx, last_pos_us, style.lyric_advance_us) : 1.0;
      if (rows == 1)
      {
        row_text[0] = lyrics->lines[idx].text;
        active_slot = 0;
      }
      else
      {
        // Classic TTPlayer alternating slot layout: even line on top, odd line on bottom.
        active_slot = static_cast<int>(idx % 2);
        row_text[active_slot] = lyrics->lines[idx].text;
        if (idx + 1 < lyrics->lines.size())
          row_text[1 - active_slot] = lyrics->lines[idx + 1].text;
      }
    }
  }

  ensureLineLayout(0, row_text[0]);
  ensureLineLayout(1, row_text[1]);

  int const played_px0 = (active_slot == 0) ? static_cast<int>(std::roundf(line_cache[0].width * static_cast<float>(active_progress))) : -1;
  int const played_px1 = (active_slot == 1) ? static_cast<int>(std::roundf(line_cache[1].width * static_cast<float>(active_progress))) : -1;

  if (!dirty_paint &&
      last_drawn_line0 == row_text[0] &&
      last_drawn_line1 == row_text[1] &&
      last_active_slot == active_slot &&
      last_played_px0 == played_px0 &&
      last_played_px1 == played_px1)
    return;

  if (!paint_surface.ensure(gfx->d2dFactory(), w, h))
    return;

  ID2D1DCRenderTarget* rt = paint_surface.rt.Get();
  RECT bind_rc{0, 0, w, h};
  if (FAILED(rt->BindDC(paint_surface.mem_dc, &bind_rc)))
    return;

  float const dpi_scale = static_cast<float>(last_dpi) / 96.0f;
  float const pad_x = 16.0f * dpi_scale;
  float const top_bar_reserve = 0.0f;

  if (style.auto_width && !dragging)
  {
    float const max_lw = std::max(line_cache[0].width, rows == 2 ? line_cache[1].width : 0.0f);
    if (max_lw > 1.0f)
    {
      int const min_w = static_cast<int>(std::roundf(280.0f * dpi_scale));
      int const max_w = static_cast<int>(std::roundf(1600.0f * dpi_scale));
      int const desired_w = std::clamp(static_cast<int>(std::ceil(max_lw + pad_x * 2.0f + 16.0f * dpi_scale)), min_w, max_w);
      if (std::abs(desired_w - w) > 8)
      {
        int const cx = (win_rect.left + win_rect.right) / 2;
        win_rect.left = cx - desired_w / 2;
        win_rect.right = win_rect.left + desired_w;
        w = desired_w;
        buildToolbarLayout();
        updateLayerPosAndStyle();
        if (!paint_surface.ensure(gfx->d2dFactory(), w, h))
          return;
        rt = paint_surface.rt.Get();
        bind_rc = {0, 0, w, h};
        if (FAILED(rt->BindDC(paint_surface.mem_dc, &bind_rc)))
          return;
      }
    }
  }

  float const usable_w = std::max(10.0f, static_cast<float>(w) - pad_x * 2.0f);
  float const usable_h = std::max(20.0f, static_cast<float>(h) - top_bar_reserve);

  rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
  rt->BeginDraw();
  // Background is rendered exclusively by control_surface so hovering never double-composites it.
  rt->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));

  float const ta = static_cast<float>(std::clamp(style.text_alpha, 0, 255)) / 255.0f;
  tt::win::ComPtr<ID2D1SolidColorBrush> base_brush;
  tt::win::ComPtr<ID2D1SolidColorBrush> hi_brush;
  tt::win::ComPtr<ID2D1SolidColorBrush> outline_brush;
  tt::win::ComPtr<ID2D1SolidColorBrush> shadow_brush;
  rt->CreateSolidColorBrush(detail::argbToColorF(style.color_text, ta), base_brush.GetAddressOf());
  rt->CreateSolidColorBrush(detail::argbToColorF(style.color_hilight, ta), hi_brush.GetAddressOf());
  rt->CreateSolidColorBrush(detail::argbToColorF(style.color_outline, ta * 0.9f), outline_brush.GetAddressOf());
  rt->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, ta * 0.72f), shadow_brush.GetAddressOf());

  has_text_rect[0] = false;
  has_text_rect[1] = false;

  auto drawLineSlot = [&](int slot, float slot_top, float slot_h) {
    CachedLine const& c = line_cache[slot];
    if (!c.layout || c.text.empty())
      return;

    bool const is_active = (slot == active_slot);
    float const prog = is_active ? static_cast<float>(std::clamp(active_progress, 0.0, 1.0)) : 0.0f;
    float const played_px = c.width * prog;
    int const align_mode = (rows == 1 && style.align == 3) ? 0 : std::clamp(style.align, 0, 3);
    detail::DesktopLyricViewport const vp =
        detail::calcViewport(c.width, usable_w, played_px, align_mode, rows, slot);

    float const draw_x = pad_x + vp.dest_x - vp.source_x;
    float const draw_y = slot_top + (slot_h - c.height) * 0.5f;
    D2D1_RECT_F const row_clip = D2D1::RectF(pad_x, slot_top, pad_x + usable_w, slot_top + slot_h);

    float const vis_l = std::max(pad_x, pad_x + vp.dest_x) - 4.0f;
    float const vis_r = std::min(pad_x + usable_w, pad_x + vp.dest_x + std::min(c.width, usable_w)) + 4.0f;
    last_text_rects[slot] = D2D1::RectF(
        std::max(0.0f, vis_l),
        std::max(0.0f, draw_y - 4.0f),
        std::min(static_cast<float>(w), vis_r),
        std::min(static_cast<float>(h), draw_y + c.height + 4.0f));
    has_text_rect[slot] = (last_text_rects[slot].right > last_text_rects[slot].left);

    rt->PushAxisAlignedClip(row_clip, D2D1_ANTIALIAS_MODE_ALIASED);

    if (style.shadow && shadow_brush)
    {
      float const off = 2.f;
      rt->DrawTextLayout(
          D2D1::Point2F(draw_x + off, draw_y + off),
          c.layout.Get(),
          shadow_brush.Get());
    }

    if (style.outline && outline_brush)
    {
      float const off = 2.f;
      static float const kOffsets[8][2] = {
          {-1, 0}, {1, 0}, {0, -1}, {0, 1}, {-1, -1}, {1, -1}, {-1, 1}, {1, 1}};
      for (auto const& o : kOffsets)
      {
        rt->DrawTextLayout(
            D2D1::Point2F(draw_x + o[0] * off, draw_y + o[1] * off),
            c.layout.Get(),
            outline_brush.Get());
      }
    }

    if (base_brush)
      rt->DrawTextLayout(D2D1::Point2F(draw_x, draw_y), c.layout.Get(), base_brush.Get());

    if (is_active && hi_brush && prog > 0.001f)
    {
      float const clip_right = pad_x + std::clamp(vp.played_right, 0.0f, usable_w);
      D2D1_RECT_F const hi_clip = D2D1::RectF(pad_x, slot_top, clip_right, slot_top + slot_h);
      rt->PushAxisAlignedClip(hi_clip, D2D1_ANTIALIAS_MODE_ALIASED);
      rt->DrawTextLayout(D2D1::Point2F(draw_x, draw_y), c.layout.Get(), hi_brush.Get());
      rt->PopAxisAlignedClip();
    }

    rt->PopAxisAlignedClip();
  };

  if (rows == 1)
  {
    drawLineSlot(0, top_bar_reserve, usable_h);
  }
  else
  {
    float const half_h = usable_h * 0.5f;
    drawLineSlot(0, top_bar_reserve, half_h);
    drawLineSlot(1, top_bar_reserve + half_h, half_h);
  }

  HRESULT const hr = rt->EndDraw();
  if (SUCCEEDED(hr))
    detail::pushLayeredSurface(paint_hwnd, paint_surface.mem_dc, win_rect);

  bool const line_changed = (last_drawn_line0 != row_text[0] || last_drawn_line1 != row_text[1]);
  last_drawn_line0 = row_text[0];
  last_drawn_line1 = row_text[1];
  last_active_slot = active_slot;
  last_played_px0 = played_px0;
  if (line_changed && style.bg_passthrough && !style.locked && !hovering)
    renderControlLayer();
  last_played_px1 = played_px1;
  dirty_paint = false;
}

void DesktopLyricsWindow::renderControlLayer()
{
  if (!control_hwnd || !gfx || !gfx->d2dFactory())
    return;

  int const w = win_rect.right - win_rect.left;
  int const h = win_rect.bottom - win_rect.top;
  if (w <= 0 || h <= 0)
    return;

  if (!control_surface.ensure(gfx->d2dFactory(), w, h))
    return;

  ID2D1DCRenderTarget* rt = control_surface.rt.Get();
  RECT bind_rc{0, 0, w, h};
  if (FAILED(rt->BindDC(control_surface.mem_dc, &bind_rc)))
    return;

  rt->BeginDraw();

  if (style.locked)
  {
    if (style.show_bg && style.bg_alpha > 0)
    {
      float const ba = static_cast<float>(std::clamp(style.bg_alpha, 0, 255)) / 255.0f;
      rt->Clear(detail::argbToColorF(style.color_bg, ba));
    }
    else
    {
      rt->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
    }
    if (bar_hwnd && IsWindowVisible(bar_hwnd))
      ShowWindow(bar_hwnd, SW_HIDE);
  }
  else if (!hovering)
  {
    if (style.bg_passthrough)
    {
      // Background is completely transparent (alpha=0) so clicks pass through to underlying windows;
      // only the glyph bounding boxes keep alpha=1/255 so hovering directly over lyric text activates the toolbar.
      rt->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
      tt::win::ComPtr<ID2D1SolidColorBrush> hit_br;
      rt->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, 1.0f / 255.0f), hit_br.GetAddressOf());
      if (hit_br)
      {
        for (int s = 0; s < 2; ++s)
        {
          if (has_text_rect[s])
            rt->FillRectangle(last_text_rects[s], hit_br.Get());
        }
      }
    }
    else if (style.show_bg && style.bg_alpha > 0)
    {
      float const ba = static_cast<float>(std::clamp(style.bg_alpha, 1, 255)) / 255.0f;
      rt->Clear(detail::argbToColorF(style.color_bg, ba));
    }
    else
    {
      // Almost-invisible hit-test surface (alpha=1/255) so mouse hover/drag works over empty space.
      rt->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 1.0f / 255.0f));
    }
    if (bar_hwnd && IsWindowVisible(bar_hwnd))
      ShowWindow(bar_hwnd, SW_HIDE);
  }
  else
  {
    // Match classic/Sonic behavior: hovering uses the configured background color & alpha without double-darkening.
    float const ba = static_cast<float>(std::clamp(style.bg_alpha, 1, 255)) / 255.0f;
    rt->Clear(detail::argbToColorF(style.color_bg, ba));

    if (bar_hwnd)
    {
      updateLayerPosAndStyle();
      renderBarLayer();
      ShowWindow(bar_hwnd, SW_SHOWNOACTIVATE);
    }
  }

  HRESULT const hr = rt->EndDraw();
  if (SUCCEEDED(hr))
    detail::pushLayeredSurface(control_hwnd, control_surface.mem_dc, win_rect);
}

void DesktopLyricsWindow::renderBarLayer()
{
  if (!bar_hwnd || !gfx || !gfx->d2dFactory())
    return;

  int const bw = std::max(1, static_cast<int>(bar_win_rect.right - bar_win_rect.left));
  int const bh = std::max(1, static_cast<int>(bar_win_rect.bottom - bar_win_rect.top));
  if (!bar_surface.ensure(gfx->d2dFactory(), bw, bh))
    return;

  ID2D1DCRenderTarget* rt = bar_surface.rt.Get();
  RECT bind_rc{0, 0, bw, bh};
  if (FAILED(rt->BindDC(bar_surface.mem_dc, &bind_rc)))
    return;

  float const dpi_scale = static_cast<float>(last_dpi) / 96.0f;
  rt->BeginDraw();
  rt->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));

  if (using_skin_bar && skin_bitmaps && !skin_bar_bg_image.empty())
  {
    if (ID2D1Bitmap* bg_bmp = skin_bitmaps->getBitmap(rt, skin_bar_bg_image))
      rt->DrawBitmap(bg_bmp, D2D1::RectF(0.0f, 0.0f, static_cast<float>(bw), static_cast<float>(bh)));

    if (icon_rect.right > icon_rect.left && icon_rect.bottom > icon_rect.top)
    {
      ID2D1Bitmap* icon_bmp = skin_bitmaps->getBitmap(rt, L"__APP_ICON__");
      if (icon_bmp)
      {
        D2D1_RECT_F const dst = D2D1::RectF(
            static_cast<float>(icon_rect.left) * dpi_scale,
            static_cast<float>(icon_rect.top) * dpi_scale,
            static_cast<float>(icon_rect.right) * dpi_scale,
            static_cast<float>(icon_rect.bottom) * dpi_scale);
        rt->DrawBitmap(icon_bmp, dst);
      }
    }

    for (auto const& b : skin_buttons)
    {
      if (b.tag == L"play" && is_playing) continue;
      if (b.tag == L"pause" && !is_playing) continue;
      ID2D1Bitmap* bmp = skin_bitmaps->getBitmap(rt, b.image_name);
      if (!bmp) continue;
      D2D1_SIZE_F const bsz = bmp->GetSize();
      float const cw = static_cast<float>(std::max<LONG>(1, b.rect.right - b.rect.left));
      float const ch = static_cast<float>(std::max<LONG>(1, b.rect.bottom - b.rect.top));
      int const frames = std::max(1, static_cast<int>(std::roundf(bsz.width / cw)));
      int frame = 0;
      if (b.id == pressed_btn && frames >= 3) frame = 2;
      else if (b.id == hover_btn && frames >= 2) frame = 1;
      else if (frames >= 4 && ((b.id == detail::BtnKaraoke && style.karaoke_sweep) ||
                               (b.id == detail::BtnTwoLines && style.two_lines) ||
                               (b.id == detail::BtnTopmost && style.topmost)))
        frame = 2;
      float const fw = bsz.width / static_cast<float>(frames);
      D2D1_RECT_F const src = D2D1::RectF(fw * frame, 0.0f, fw * (frame + 1), bsz.height);
      D2D1_RECT_F const dst = D2D1::RectF(
          static_cast<float>(b.rect.left) * dpi_scale,
          static_cast<float>(b.rect.top) * dpi_scale,
          static_cast<float>(b.rect.right) * dpi_scale,
          static_cast<float>(b.rect.bottom) * dpi_scale);
      rt->DrawBitmap(bmp, dst, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, src);
    }
  }
  else
  {
    tt::win::ComPtr<ID2D1SolidColorBrush> btn_bg;
    tt::win::ComPtr<ID2D1SolidColorBrush> btn_hot;
    tt::win::ComPtr<ID2D1SolidColorBrush> btn_press;
    tt::win::ComPtr<ID2D1SolidColorBrush> icon_brush;
    rt->CreateSolidColorBrush(D2D1::ColorF(0.08f, 0.08f, 0.10f, 0.85f), btn_bg.GetAddressOf());
    rt->CreateSolidColorBrush(D2D1::ColorF(0.22f, 0.45f, 0.78f, 0.88f), btn_hot.GetAddressOf());
    rt->CreateSolidColorBrush(D2D1::ColorF(0.16f, 0.34f, 0.62f, 0.94f), btn_press.GetAddressOf());
    rt->CreateSolidColorBrush(D2D1::ColorF(0.95f, 0.95f, 0.95f, 0.96f), icon_brush.GetAddressOf());
    if (btn_bg)
      rt->FillRectangle(D2D1::RectF(0.0f, 0.0f, static_cast<float>(bw), static_cast<float>(bh)), btn_bg.Get());

    for (int i = 0; i < detail::BtnCount; ++i)
    {
      RECT const& rc = toolbar_buttons[i].rect;
      D2D1_RECT_F const rf = D2D1::RectF(
          static_cast<float>(rc.left),
          static_cast<float>(rc.top),
          static_cast<float>(rc.right),
          static_cast<float>(rc.bottom));
      bool const active_toggle =
          (i == detail::BtnKaraoke && style.karaoke_sweep) ||
          (i == detail::BtnTwoLines && style.two_lines) ||
          (i == detail::BtnTopmost && style.topmost);
      if (i == pressed_btn && btn_press)
        rt->FillRectangle(rf, btn_press.Get());
      else if ((i == hover_btn || active_toggle) && btn_hot)
        rt->FillRectangle(rf, btn_hot.Get());
      if (!icon_brush) continue;
      float const cx = (rf.left + rf.right) * 0.5f;
      float const cy = (rf.top + rf.bottom) * 0.5f;
      float const r = std::min(rf.right - rf.left, rf.bottom - rf.top) * 0.28f;
      switch (i)
      {
        case detail::BtnPrev:
          rt->DrawLine(D2D1::Point2F(cx - r, cy - r), D2D1::Point2F(cx - r, cy + r), icon_brush.Get(), 1.6f);
          rt->DrawLine(D2D1::Point2F(cx + r, cy - r), D2D1::Point2F(cx - r * 0.5f, cy), icon_brush.Get(), 1.6f);
          rt->DrawLine(D2D1::Point2F(cx - r * 0.5f, cy), D2D1::Point2F(cx + r, cy + r), icon_brush.Get(), 1.6f);
          break;
        case detail::BtnPlayPause:
          if (is_playing)
          {
            rt->FillRectangle(D2D1::RectF(cx - r * 0.75f, cy - r, cx - r * 0.2f, cy + r), icon_brush.Get());
            rt->FillRectangle(D2D1::RectF(cx + r * 0.2f, cy - r, cx + r * 0.75f, cy + r), icon_brush.Get());
          }
          else
          {
            rt->DrawLine(D2D1::Point2F(cx - r * 0.6f, cy - r), D2D1::Point2F(cx + r * 0.9f, cy), icon_brush.Get(), 1.6f);
            rt->DrawLine(D2D1::Point2F(cx + r * 0.9f, cy), D2D1::Point2F(cx - r * 0.6f, cy + r), icon_brush.Get(), 1.6f);
            rt->DrawLine(D2D1::Point2F(cx - r * 0.6f, cy + r), D2D1::Point2F(cx - r * 0.6f, cy - r), icon_brush.Get(), 1.6f);
          }
          break;
        case detail::BtnNext:
          rt->DrawLine(D2D1::Point2F(cx + r, cy - r), D2D1::Point2F(cx + r, cy + r), icon_brush.Get(), 1.6f);
          rt->DrawLine(D2D1::Point2F(cx - r, cy - r), D2D1::Point2F(cx + r * 0.5f, cy), icon_brush.Get(), 1.6f);
          rt->DrawLine(D2D1::Point2F(cx + r * 0.5f, cy), D2D1::Point2F(cx - r, cy + r), icon_brush.Get(), 1.6f);
          break;
        case detail::BtnTwoLines:
          rt->DrawLine(D2D1::Point2F(cx - r, cy - (style.two_lines ? r * 0.55f : 0.0f)), D2D1::Point2F(cx + r, cy - (style.two_lines ? r * 0.55f : 0.0f)), icon_brush.Get(), 1.8f);
          if (style.two_lines)
            rt->DrawLine(D2D1::Point2F(cx - r, cy + r * 0.55f), D2D1::Point2F(cx + r, cy + r * 0.55f), icon_brush.Get(), 1.8f);
          break;
        case detail::BtnKaraoke:
          rt->DrawLine(D2D1::Point2F(cx - r * 0.7f, cy - r * 0.8f), D2D1::Point2F(cx - r * 0.7f, cy + r * 0.8f), icon_brush.Get(), 1.6f);
          rt->DrawLine(D2D1::Point2F(cx - r * 0.5f, cy), D2D1::Point2F(cx + r * 0.7f, cy - r * 0.8f), icon_brush.Get(), 1.5f);
          rt->DrawLine(D2D1::Point2F(cx - r * 0.5f, cy), D2D1::Point2F(cx + r * 0.7f, cy + r * 0.8f), icon_brush.Get(), 1.5f);
          break;
        case detail::BtnZoomIn:
          rt->DrawLine(D2D1::Point2F(cx - r * 0.75f, cy), D2D1::Point2F(cx + r * 0.75f, cy), icon_brush.Get(), 1.6f);
          rt->DrawLine(D2D1::Point2F(cx, cy - r * 0.75f), D2D1::Point2F(cx, cy + r * 0.75f), icon_brush.Get(), 1.6f);
          break;
        case detail::BtnZoomOut:
          rt->DrawLine(D2D1::Point2F(cx - r * 0.75f, cy), D2D1::Point2F(cx + r * 0.75f, cy), icon_brush.Get(), 1.6f);
          break;
        case detail::BtnLock:
          rt->DrawRectangle(D2D1::RectF(cx - r * 0.8f, cy - r * 0.1f, cx + r * 0.8f, cy + r * 0.9f), icon_brush.Get(), 1.4f);
          rt->DrawLine(D2D1::Point2F(cx - r * 0.45f, cy - r * 0.1f), D2D1::Point2F(cx - r * 0.45f, cy - r * 0.85f), icon_brush.Get(), 1.4f);
          rt->DrawLine(D2D1::Point2F(cx + r * 0.45f, cy - r * 0.1f), D2D1::Point2F(cx + r * 0.45f, cy - r * 0.85f), icon_brush.Get(), 1.4f);
          rt->DrawLine(D2D1::Point2F(cx - r * 0.45f, cy - r * 0.85f), D2D1::Point2F(cx + r * 0.45f, cy - r * 0.85f), icon_brush.Get(), 1.4f);
          break;
        case detail::BtnTopmost:
          rt->DrawLine(D2D1::Point2F(cx - r * 0.65f, cy - r * 0.65f), D2D1::Point2F(cx + r * 0.65f, cy - r * 0.65f), icon_brush.Get(), 1.6f);
          rt->DrawLine(D2D1::Point2F(cx, cy - r * 0.65f), D2D1::Point2F(cx, cy + r * 0.85f), icon_brush.Get(), 1.6f);
          break;
        case detail::BtnReturn:
          rt->DrawRectangle(D2D1::RectF(cx - r * 0.8f, cy - r * 0.7f, cx + r * 0.8f, cy + r * 0.7f), icon_brush.Get(), 1.4f);
          rt->DrawLine(D2D1::Point2F(cx - r * 0.8f, cy - r * 0.25f), D2D1::Point2F(cx + r * 0.8f, cy - r * 0.25f), icon_brush.Get(), 1.2f);
          break;
        case detail::BtnClose:
          rt->DrawLine(D2D1::Point2F(cx - r * 0.75f, cy - r * 0.75f), D2D1::Point2F(cx + r * 0.75f, cy + r * 0.75f), icon_brush.Get(), 1.6f);
          rt->DrawLine(D2D1::Point2F(cx + r * 0.75f, cy - r * 0.75f), D2D1::Point2F(cx - r * 0.75f, cy + r * 0.75f), icon_brush.Get(), 1.6f);
          break;
        default:
          break;
      }
    }
  }

  HRESULT const hr_b = rt->EndDraw();
  if (SUCCEEDED(hr_b))
    detail::pushLayeredSurface(bar_hwnd, bar_surface.mem_dc, bar_win_rect);
}

LRESULT CALLBACK DesktopLyricsWindow::barWndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
  DesktopLyricsWindow* self = nullptr;
  if (msg == WM_NCCREATE)
  {
    auto* cs = reinterpret_cast<CREATESTRUCTW*>(lparam);
    self = static_cast<DesktopLyricsWindow*>(cs->lpCreateParams);
    self->bar_hwnd = hwnd;
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
  }
  else
  {
    self = reinterpret_cast<DesktopLyricsWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  }
  if (self)
    return self->handleBarMsg(msg, wparam, lparam);
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

LRESULT DesktopLyricsWindow::handleBarMsg(UINT msg, WPARAM wparam, LPARAM lparam)
{
  switch (msg)
  {
    case WM_MOUSEACTIVATE:
      return MA_NOACTIVATE;
    case WM_MOUSEMOVE:
    {
      POINT pt{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
      int const btn = hitTestToolbar(pt);
      if (btn != hover_btn)
      {
        hover_btn = btn;
        renderBarLayer();
        if (bar_tooltip_hwnd)
        {
          wchar_t const* base = nullptr;
          if (btn >= 0)
          {
            if (using_skin_bar && !skin_buttons.empty())
            {
              for (auto const& sb : skin_buttons)
              {
                if (sb.id == btn && sb.tooltip)
                {
                  base = sb.tooltip;
                  break;
                }
              }
            }
            if (!base && btn < static_cast<int>(std::size(toolbar_buttons)))
              base = toolbar_buttons[static_cast<size_t>(btn)].tooltip;
          }
          std::wstring tip = base
              ? (callbacks.format_bar_tooltip ? callbacks.format_bar_tooltip(btn, base) : std::wstring(base))
              : std::wstring{};
          TTTOOLINFOW ti{};
          ti.cbSize = sizeof(ti);
          ti.hwnd = bar_hwnd;
          ti.uId = reinterpret_cast<UINT_PTR>(bar_hwnd);
          ti.lpszText = tip.data();
          SendMessageW(bar_tooltip_hwnd, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&ti));
        }
      }
      SetCursor(LoadCursorW(nullptr, hover_btn >= 0 ? IDC_HAND : IDC_ARROW));
      return 0;
    }
    case WM_LBUTTONDOWN:
    {
      int const btn = hitTestToolbar(POINT{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)});
      if (btn >= 0)
      {
        pressed_btn = btn;
        SetCapture(bar_hwnd);
        renderBarLayer();
      }
      return 0;
    }
    case WM_LBUTTONUP:
      if (pressed_btn >= 0)
      {
        int const released_on = hitTestToolbar(POINT{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)});
        int const fired = (released_on == pressed_btn) ? pressed_btn : -1;
        pressed_btn = -1;
        ReleaseCapture();
        renderBarLayer();
        switch (fired)
        {
          case detail::BtnPrev: if (callbacks.on_prev) callbacks.on_prev(); break;
          case detail::BtnPlayPause: if (callbacks.on_play_pause) callbacks.on_play_pause(); break;
          case detail::BtnNext: if (callbacks.on_next) callbacks.on_next(); break;
          case detail::BtnTwoLines: if (callbacks.on_toggle_two_lines) callbacks.on_toggle_two_lines(); break;
          case detail::BtnKaraoke: if (callbacks.on_toggle_karaoke) callbacks.on_toggle_karaoke(); break;
          case detail::BtnZoomIn: if (callbacks.on_zoom_font) callbacks.on_zoom_font(2); break;
          case detail::BtnZoomOut: if (callbacks.on_zoom_font) callbacks.on_zoom_font(-2); break;
          case detail::BtnLock: if (callbacks.on_toggle_lock) callbacks.on_toggle_lock(); break;
          case detail::BtnTopmost: if (callbacks.on_toggle_topmost) callbacks.on_toggle_topmost(); break;
          case detail::BtnList: if (callbacks.on_toggle_playlist) callbacks.on_toggle_playlist(); break;
          case detail::BtnSettings: if (callbacks.on_open_options) callbacks.on_open_options(); break;
          case detail::BtnReturn:
          case detail::BtnClose: if (callbacks.on_close_mode) callbacks.on_close_mode(); break;
          default: break;
        }
      }
      return 0;
    case WM_RBUTTONUP:
    {
      POINT cur{};
      GetCursorPos(&cur);
      showContextMenu(cur);
      return 0;
    }
    case WM_CLOSE:
      return 0;
    default:
      break;
  }
  return DefWindowProcW(bar_hwnd, msg, wparam, lparam);
}

void DesktopLyricsWindow::showContextMenu(POINT screen_pt)
{
  HMENU menu = CreatePopupMenu();

  HMENU profile_sub = CreatePopupMenu();
  AppendMenuW(profile_sub, MF_STRING, detail::CmdProfile0, L"千千物语");
  AppendMenuW(profile_sub, MF_STRING, detail::CmdProfile1, L"盛夏果实");
  AppendMenuW(profile_sub, MF_STRING, detail::CmdProfile2, L"桃之夭夭");
  AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(profile_sub), L"预设方案");

  HMENU mode_sub = CreatePopupMenu();
  AppendMenuW(mode_sub, MF_STRING | (!style.two_lines ? MF_CHECKED : 0), detail::CmdOneLine, L"单行显示");
  AppendMenuW(mode_sub, MF_STRING | (style.two_lines ? MF_CHECKED : 0), detail::CmdTwoLines, L"双行显示");
  AppendMenuW(mode_sub, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(mode_sub, MF_STRING | (style.karaoke_sweep ? MF_CHECKED : 0), detail::CmdKaraoke, L"卡拉OK方式");
  AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(mode_sub), L"显示方式");

  AppendMenuW(menu, MF_STRING | (style.topmost ? MF_CHECKED : 0), detail::CmdTopmost, L"总在最前");
  AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

  bool const has_lyrics = lyrics && !lyrics->empty();
  bool const has_cur = has_lyrics && lyrics->lineAt(last_pos_us, style.lyric_advance_us).has_value();
  HMENU adjust_sub = CreatePopupMenu();
  populateLyricAdjustMenu(adjust_sub, has_lyrics, has_cur, detail::CmdAdjustCurAdv);
  AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(adjust_sub), L"调整歌词");

  AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, L"在线搜索(&D)... (TODO)");
  AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(menu, MF_STRING | (style.bg_passthrough ? MF_CHECKED : 0), detail::CmdBgPassthrough, L"歌词背景穿透");
  AppendMenuW(menu, MF_STRING | (style.locked ? MF_CHECKED : 0), detail::CmdLock, L"锁定桌面歌词");
  AppendMenuW(menu, MF_STRING, detail::CmdReturn, L"返回窗口模式");
  AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(menu, MF_STRING, detail::CmdOptions, L"选项(&P)...");

  SetForegroundWindow(control_hwnd);
  UINT const cmd = TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_RETURNCMD, screen_pt.x, screen_pt.y, 0, control_hwnd, nullptr);
  DestroyMenu(menu);

  if (dispatchLyricAdjustCommand(
          cmd,
          detail::CmdAdjustCurAdv,
          callbacks.on_adjust_lyrics,
          callbacks.on_adjust_all_custom))
  {
    return;
  }

  switch (cmd)
  {
    case detail::CmdProfile0:
      if (callbacks.on_select_profile) callbacks.on_select_profile(0);
      break;
    case detail::CmdProfile1:
      if (callbacks.on_select_profile) callbacks.on_select_profile(1);
      break;
    case detail::CmdProfile2:
      if (callbacks.on_select_profile) callbacks.on_select_profile(2);
      break;
    case detail::CmdOneLine:
      if (callbacks.on_set_lines) callbacks.on_set_lines(false);
      else if (style.two_lines && callbacks.on_toggle_two_lines) callbacks.on_toggle_two_lines();
      break;
    case detail::CmdTwoLines:
      if (callbacks.on_set_lines) callbacks.on_set_lines(true);
      else if (!style.two_lines && callbacks.on_toggle_two_lines) callbacks.on_toggle_two_lines();
      break;
    case detail::CmdKaraoke:
      if (callbacks.on_toggle_karaoke) callbacks.on_toggle_karaoke();
      break;
    case detail::CmdTopmost:
      if (callbacks.on_toggle_topmost) callbacks.on_toggle_topmost();
      break;
    case detail::CmdBgPassthrough:
      if (callbacks.on_toggle_bg_passthrough) callbacks.on_toggle_bg_passthrough();
      break;
    case detail::CmdLock:
      if (callbacks.on_toggle_lock) callbacks.on_toggle_lock();
      break;
    case detail::CmdReturn:
      if (callbacks.on_close_mode) callbacks.on_close_mode();
      break;
    case detail::CmdOptions:
      if (callbacks.on_open_options) callbacks.on_open_options();
      break;
    default:
      break;
  }
}

LRESULT CALLBACK DesktopLyricsWindow::paintWndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
  if (msg == WM_MOUSEACTIVATE)
    return MA_NOACTIVATE;
  if (msg == WM_NCHITTEST)
    return HTTRANSPARENT;
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

LRESULT CALLBACK DesktopLyricsWindow::controlWndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
  DesktopLyricsWindow* self = nullptr;
  if (msg == WM_NCCREATE)
  {
    auto* cs = reinterpret_cast<CREATESTRUCTW*>(lparam);
    self = static_cast<DesktopLyricsWindow*>(cs->lpCreateParams);
    self->control_hwnd = hwnd;
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
  }
  else
  {
    self = reinterpret_cast<DesktopLyricsWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  }

  if (self)
    return self->handleControlMsg(msg, wparam, lparam);
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

LRESULT DesktopLyricsWindow::handleControlMsg(UINT msg, WPARAM wparam, LPARAM lparam)
{
  switch (msg)
  {
    case WM_MOUSEACTIVATE:
      return MA_NOACTIVATE;

    case WM_MOUSEMOVE:
    {
      if (style.locked)
        return 0;

      POINT pt{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
      if (resize_mode != 0)
      {
        POINT cur{};
        GetCursorPos(&cur);
        int const dx = cur.x - drag_anchor_cursor.x;
        int const min_w = std::max(260, MulDiv(260, last_dpi, 96));
        RECT nr = drag_anchor_rect;
        if (resize_mode == 1)
          nr.left = std::min(nr.right - min_w, drag_anchor_rect.left + dx);
        else
          nr.right = std::max(nr.left + min_w, drag_anchor_rect.right + dx);
        if (nr.left != win_rect.left || nr.right != win_rect.right)
        {
          win_rect = nr;
          buildToolbarLayout();
          updateLayerPosAndStyle();
          dirty_paint = true;
          renderLyricsLayer();
          renderControlLayer();
        }
        return 0;
      }
      if (dragging)
      {
        POINT cur{};
        GetCursorPos(&cur);
        int const nx = drag_anchor_origin.x + (cur.x - drag_anchor_cursor.x);
        int const ny = drag_anchor_origin.y + (cur.y - drag_anchor_cursor.y);
        int const w = win_rect.right - win_rect.left;
        int const h = win_rect.bottom - win_rect.top;
        win_rect = {nx, ny, nx + w, ny + h};
        updateLayerPosAndStyle();
        return 0;
      }

      if (!hovering)
      {
        hovering = true;
        if (!hover_timer_id)
          hover_timer_id = SetTimer(control_hwnd, detail::kHoverCheckTimer, 180, nullptr);
        renderControlLayer();
      }

      int const edge = hitTestResizeEdge(pt);
      SetCursor(LoadCursorW(nullptr, edge != 0 ? IDC_SIZEWE : IDC_SIZEALL));
      return 0;
    }

    case WM_TIMER:
      if (wparam == detail::kHoverCheckTimer)
      {
        if (!dragging && hovering)
        {
          POINT cur{};
          GetCursorPos(&cur);
          bool const on_bar = bar_hwnd && IsWindowVisible(bar_hwnd) && PtInRect(&bar_win_rect, cur);
          if (!PtInRect(&win_rect, cur) && !on_bar)
          {
            hovering = false;
            hover_btn = -1;
            pressed_btn = -1;
            KillTimer(control_hwnd, hover_timer_id);
            hover_timer_id = 0;
            if (bar_hwnd)
              ShowWindow(bar_hwnd, SW_HIDE);
            renderControlLayer();
          }
        }
        return 0;
      }
      break;

    case WM_LBUTTONDOWN:
    {
      if (style.locked)
        return 0;
      POINT pt{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
      int const edge = hitTestResizeEdge(pt);
      if (edge != 0)
      {
        resize_mode = edge;
        drag_anchor_rect = win_rect;
        GetCursorPos(&drag_anchor_cursor);
        SetCapture(control_hwnd);
        return 0;
      }
      dragging = true;
      GetCursorPos(&drag_anchor_cursor);
      drag_anchor_origin = {win_rect.left, win_rect.top};
      SetCapture(control_hwnd);
      return 0;
    }

    case WM_LBUTTONUP:
    {
      if (resize_mode != 0)
      {
        resize_mode = 0;
        ReleaseCapture();
        return 0;
      }
      if (dragging)
      {
        dragging = false;
        ReleaseCapture();
        return 0;
      }
      break;
    }

    case WM_RBUTTONUP:
    {
      if (style.locked)
        return 0;
      POINT cur{};
      GetCursorPos(&cur);
      showContextMenu(cur);
      return 0;
    }

    case WM_SETCURSOR:
      if (!style.locked && LOWORD(lparam) == HTCLIENT)
      {
        POINT cur{};
        GetCursorPos(&cur);
        ScreenToClient(control_hwnd, &cur);
        int const edge = hitTestResizeEdge(cur);
        SetCursor(LoadCursorW(nullptr, edge != 0 ? IDC_SIZEWE : IDC_SIZEALL));
        return TRUE;
      }
      break;

    case WM_DPICHANGED:
    {
      last_dpi = HIWORD(wparam);
      rebuildTextFormat();
      buildToolbarLayout();
      line_cache[0].layout.Reset();
      line_cache[1].layout.Reset();
      dirty_paint = true;
      if (visible)
      {
        renderLyricsLayer();
        renderControlLayer();
      }
      return 0;
    }

    case WM_CLOSE:
      // Ignore system WM_CLOSE (e.g. CloseMainWindow/build script) so desklrc_mode stays persisted.
      return 0;

    default:
      break;
  }

  return DefWindowProcW(control_hwnd, msg, wparam, lparam);
}

} // namespace tt::app
