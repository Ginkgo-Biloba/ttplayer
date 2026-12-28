#pragma once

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

class IFullscreenDelegate {
public:
  virtual ~IFullscreenDelegate() = default;
  virtual void onFullscreenExitRequest() = 0;
  virtual void onFullscreenContextMenu(POINT screen_pt) = 0;
  virtual void onFullscreenPaintRequest() = 0;
  virtual void onFullscreenCycleVisual() = 0;
  virtual void onFullscreenTimerTick() = 0;
};

class FullscreenWindow {
public:
  ~FullscreenWindow();

  bool create(HINSTANCE instance, tt::render::GraphicsContext* gfx_in, IFullscreenDelegate* delegate_in);
  void destroy();

  bool show(HMONITOR monitor, bool windowed, bool dark_title_bar);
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
      int dream_logical_pixels);

private:
  static LRESULT CALLBACK wndProcSetup(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
  static LRESULT CALLBACK wndProcThunk(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
  LRESULT wndProc(UINT msg, WPARAM wparam, LPARAM lparam);

  void ensureCoverD2DBitmap(ID2D1DeviceContext* dc);

  HINSTANCE app_instance = nullptr;
  tt::render::GraphicsContext* gfx = nullptr;
  IFullscreenDelegate* delegate = nullptr;
  HWND window_hwnd = nullptr;
  int width_px = 0;
  int height_px = 0;
  bool is_windowed = false;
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
  tt::visual::ScopeRenderer scope_renderer;
  tt::visual::StarfieldRenderer starfield_renderer;
};

} // namespace tt::app
