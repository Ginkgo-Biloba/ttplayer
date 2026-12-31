#pragma once

#include "app/lyric_menu.hpp"
#include "lyrics/lrc_parser.hpp"
#include "render/d2d_context.hpp"
#include "render/skin_renderer.hpp"
#include "skin/skin_model.hpp"
#include "win/com_ptr.hpp"

#include <d2d1.h>
#include <dwrite.h>
#include <windows.h>

#include <cstdint>
#include <functional>
#include <string>

namespace tt::app {

struct DesktopLyricsStyle {
  std::wstring font_family;
  int font_size = 28;
  int font_weight = 700;
  bool font_italic = false;
  std::uint32_t color_text = 0xFF99CCFFU;
  std::uint32_t color_hilight = 0xFFFFFF66U;
  std::uint32_t color_outline = 0xFF000000U;
  std::uint32_t color_bg = 0xFF000000U;
  int align = 3; // 0 = center, 1 = left, 2 = right, 3 = split two-line
  int text_alpha = 255; // 0..255 (255 = opaque)
  int bg_alpha = 50;    // 0..255 (0 = transparent)
  bool outline = true;
  bool shadow = true;
  bool smooth = true;
  bool show_bg = false;
  bool auto_width = false;
  bool two_lines = true;
  bool karaoke_sweep = true;
  bool locked = false;
  bool topmost = true;
  bool bg_passthrough = false;
  std::int64_t lyric_advance_us = 0;
  bool dark_menu = false;
};

struct DesktopLyricsCallbacks {
  std::function<void()> on_prev;
  std::function<void()> on_play_pause;
  std::function<void()> on_next;
  std::function<void()> on_toggle_two_lines;
  std::function<void(bool two_lines)> on_set_lines;
  std::function<void()> on_toggle_karaoke;
  std::function<void()> on_toggle_lock;
  std::function<void()> on_toggle_topmost;
  std::function<void()> on_toggle_bg_passthrough;
  std::function<void(int delta_pt)> on_zoom_font;
  std::function<void(int index)> on_select_profile;
  std::function<void(std::int64_t delta_us)> on_adjust_offset;
  std::function<void(LyricAdjustScope scope, std::int64_t delta_us)> on_adjust_lyrics;
  std::function<void()> on_adjust_all_custom;
  std::function<void()> on_reset_offset;
  std::function<void()> on_close_mode;
  std::function<void()> on_open_options;
  std::function<void()> on_toggle_playlist;
  std::function<std::wstring(int btn_index, wchar_t const* base_tip)> format_bar_tooltip;
};

class DesktopLyricsWindow {
public:
  DesktopLyricsWindow() = default;
  ~DesktopLyricsWindow();

  DesktopLyricsWindow(DesktopLyricsWindow const&) = delete;
  DesktopLyricsWindow& operator=(DesktopLyricsWindow const&) = delete;

  bool create(HINSTANCE instance, HWND owner, tt::render::GraphicsContext* gfx);
  void destroy();

  void setCallbacks(DesktopLyricsCallbacks cb);
  void setSkin(tt::skin::SkinModel const* model, tt::render::SkinBitmapSet* bitmaps);
  void setLyrics(tt::lyrics::Lyrics const* lyrics);
  void setFallbackText(std::wstring text);
  void applyStyle(DesktopLyricsStyle const& style);

  void setVisible(bool visible);
  bool isVisible() const noexcept { return visible; }

  void setBounds(int x, int y, int width, int height);
  RECT bounds() const noexcept { return win_rect; }
  void resetDefaultBounds();

  void updatePlayback(std::int64_t position_us, bool is_playing, bool is_paused);
  void redraw();

  HWND controlHwnd() const noexcept { return control_hwnd; }
  HWND paintHwnd() const noexcept { return paint_hwnd; }
  HWND barHwnd() const noexcept { return bar_hwnd; }

private:
  struct DibSurface {
    HDC mem_dc = nullptr;
    HBITMAP bmp = nullptr;
    HGDIOBJ old_bmp = nullptr;
    void* bits = nullptr;
    int width = 0;
    int height = 0;
    tt::win::ComPtr<ID2D1DCRenderTarget> rt;

    bool ensure(ID2D1Factory* factory, int w, int h);
    void release();
  };

  static LRESULT CALLBACK controlWndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
  static LRESULT CALLBACK paintWndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
  static LRESULT CALLBACK barWndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);

  LRESULT handleControlMsg(UINT msg, WPARAM wparam, LPARAM lparam);
  LRESULT handleBarMsg(UINT msg, WPARAM wparam, LPARAM lparam);
  void updateLayerPosAndStyle();
  void renderLyricsLayer();
  void renderControlLayer();
  void renderBarLayer();
  void rebuildTextFormat();
  void showContextMenu(POINT screen_pt);
  void buildToolbarLayout();
  void syncAutoHeight();
  int hitTestToolbar(POINT client_pt) const noexcept;
  int hitTestResizeEdge(POINT client_pt) const noexcept;
  void ensureLineLayout(int slot, std::wstring const& text);

  HINSTANCE instance = nullptr;
  HWND owner_hwnd = nullptr;
  HWND control_hwnd = nullptr;
  HWND paint_hwnd = nullptr;
  HWND bar_hwnd = nullptr;
  HWND bar_tooltip_hwnd = nullptr;
  D2D1_RECT_F last_text_rects[2]{};
  bool has_text_rect[2]{false, false};
  tt::render::GraphicsContext* gfx = nullptr;
  tt::skin::SkinModel const* skin_model = nullptr;
  tt::render::SkinBitmapSet* skin_bitmaps = nullptr;

  DesktopLyricsStyle style;
  DesktopLyricsCallbacks callbacks;
  tt::lyrics::Lyrics const* lyrics = nullptr;
  std::wstring fallback_text = L"千千静听";

  bool visible = false;
  bool is_playing = false;
  bool is_paused = false;
  std::int64_t last_pos_us = 0;

  struct ToolbarButton {
    int id = 0;
    RECT rect{};
    std::wstring image_name;
    std::wstring tag;
    wchar_t const* tooltip = L"";
  };

  bool hovering = false;
  bool dragging = false;
  int resize_mode = 0; // 0 = none, 1 = left edge, 2 = right edge
  RECT drag_anchor_rect{};
  POINT drag_anchor_cursor{};
  POINT drag_anchor_origin{};
  int hover_btn = -1;
  int pressed_btn = -1;
  UINT_PTR hover_timer_id = 0;
  float measured_line_h = 36.0f;
  bool using_skin_bar = false;
  std::wstring skin_bar_bg_image;
  RECT skin_bar_rect{};
  RECT bar_win_rect{};
  RECT icon_rect{};
  std::wstring icon_image_name;
  std::vector<ToolbarButton> skin_buttons;
  ToolbarButton toolbar_buttons[11]{};

  RECT win_rect{0, 0, 820, 140};
  bool bounds_initialized = false;

  DibSurface paint_surface;
  DibSurface control_surface;
  DibSurface bar_surface;

  tt::win::ComPtr<IDWriteTextFormat> text_format;
  tt::win::ComPtr<IDWriteTextFormat> bar_font;
  int last_dpi = 96;

  struct CachedLine {
    std::wstring text;
    tt::win::ComPtr<IDWriteTextLayout> layout;
    float width = 0.0f;
    float height = 0.0f;
    int font_size = 0;
    std::wstring font_family;
  };
  CachedLine line_cache[2];

  // Last rendered signature to skip redundant layered-window repaints
  std::wstring last_drawn_line0;
  std::wstring last_drawn_line1;
  int last_active_slot = -1;
  int last_played_px0 = -1;
  int last_played_px1 = -1;
  bool dirty_paint = true;
};

} // namespace tt::app
