#pragma once

#include "lyrics/lrc_parser.hpp"
#include "render/d2d_context.hpp"
#include "skin/skin_model.hpp"
#include "visual/fullscreen_layout.hpp"
#include "visual/scope.hpp"
#include "visual/starfield.hpp"
#include "win/com_ptr.hpp"
#include "win/wic_decoder.hpp"

#include <windows.h>

#include <vector>

namespace tt::app {

struct FullscreenLyricOptions {
  tt::lyrics::Lyrics const* lyrics = nullptr;
  std::wstring fallback_text;
  std::int64_t pos_us = 0;
  std::int64_t advance_us = 0;
  std::wstring font_family;
  int font_size = 28;
  int align = 1;       // 0=左, 1=中, 2=右
  int fade_mode = 1;   // 0=无, 1=1/16, 2=1/8, 3=1/4
  int line_space = 5;
  bool fade_current = true;
  bool karaoke = true;
  bool transparent = false;
  bool auto_font = false;
  std::uint32_t color_text = 0xFFFF0080;
  std::uint32_t color_hilight = 0xFFFFFF00;
  std::uint32_t color_bg = 0xFF000000;
};

class IFullscreenDelegate {
public:
  virtual ~IFullscreenDelegate() = default;
  virtual void onFullscreenExitRequest() = 0;
  virtual void onFullscreenContextMenu(POINT screen_pt) = 0;
  virtual void onFullscreenPaintRequest() = 0;
  virtual void onFullscreenCycleVisual() = 0;
  virtual void onFullscreenTimerTick() = 0;
  virtual void onFullscreenLyricSeek(std::int64_t target_pos_us) = 0;
};

class FullscreenWindow {
public:
  ~FullscreenWindow();

  bool create(HINSTANCE instance, tt::render::GraphicsContext* gfx_in, IFullscreenDelegate* delegate_in);
  void destroy();

  bool show(HMONITOR monitor, bool windowed, bool dark_title_bar, bool desktop_transparent_in = false);
  void setDesktopTransparent(bool enabled);
  void hide();
  bool isVisible() const;
  HWND hwnd() const { return window_hwnd; }

  void setCoverBitmap(tt::win::DecodedBitmap const* decoded);
  void clearCoverBitmap();
  void setFrameIntervalMs(UINT ms) { frame_interval_ms = (ms > 0) ? ms : 33; }

  void render(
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
      FullscreenLyricOptions const& lyric_opts);

private:
  static LRESULT CALLBACK wndProcSetup(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
  static LRESULT CALLBACK wndProcThunk(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
  LRESULT wndProc(UINT msg, WPARAM wparam, LPARAM lparam);

  void ensureCoverD2DBitmap(ID2D1DeviceContext* dc);
  void ensureLyricTextFormat(std::wstring const& family_csv, float px_size);
  bool ensureLayeredSurface(int w, int h);
  void releaseLayeredSurface();
  bool recreateHwnd(DWORD style, DWORD ex_style, int x, int y, int w, int h);
  void drawLyricsLayer(
      ID2D1RenderTarget* dc,
      tt::visual::FullscreenLayout const& layout,
      FullscreenLyricOptions const& opts,
      int render_scale_percent);

  HINSTANCE app_instance = nullptr;
  tt::render::GraphicsContext* gfx = nullptr;
  IFullscreenDelegate* delegate = nullptr;
  HWND window_hwnd = nullptr;
  int width_px = 0;
  int height_px = 0;
  bool is_windowed = false;
  bool desktop_transparent = false;
  HDC layered_dc = nullptr;
  HBITMAP layered_bmp = nullptr;
  HGDIOBJ layered_old_bmp = nullptr;
  int layered_w = 0;
  int layered_h = 0;
  tt::win::ComPtr<ID2D1DCRenderTarget> layered_rt;
  bool lbutton_down = false;
  bool rbutton_down = false;
  bool dragging_window = false;
  bool dragging_lyric = false;
  POINT drag_start_cursor{};
  RECT drag_start_rect{};
  int lyric_drag_start_y = 0;
  int lyric_drag_offset_px = 0;
  double lyric_drag_base_row = 0.0;
  std::int64_t lyric_drag_target_us = 0;
  float last_lyric_row_h = 0.0f;
  size_t last_lyric_count = 0;
  RECT last_lyric_rect{};
  bool has_last_lyric_rect = false;
  bool has_windowed_rect = false;
  RECT saved_windowed_rect{};
  UINT frame_interval_ms = 33;

  tt::render::SwapChainTarget swap_chain;
  tt::win::DecodedBitmap cover_decoded;
  bool has_cover_decoded = false;
  bool cover_dirty = false;
  tt::win::ComPtr<ID2D1Bitmap> cover_d2d;
  tt::win::ComPtr<ID2D1BitmapRenderTarget> offscreen_rt;
  int offscreen_w = 0;
  int offscreen_h = 0;
  tt::win::ComPtr<ID2D1BitmapRenderTarget> lyric_offscreen_rt;
  int lyric_offscreen_w = 0;
  int lyric_offscreen_h = 0;
  tt::visual::ScopeRenderer scope_renderer;
  tt::visual::StarfieldRenderer starfield_renderer;
  tt::win::ComPtr<IDWriteTextFormat> lyric_fmt;
  std::wstring cached_lyric_font;
  float cached_lyric_px = 0.0f;
};

} // namespace tt::app
