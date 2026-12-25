#pragma once

#include "core/geometry.hpp"
#include "core/input.hpp"
#include "render/d2d_context.hpp"
#include "render/skin_renderer.hpp"
#include "skin/skin_model.hpp"

#include <windows.h>

#include <functional>
#include <filesystem>
#include <string>
#include <vector>

namespace tt::viewer {

class SkinHostWindow;

struct HostCallbacks {
  std::function<void(tt::core::CommandId, SkinHostWindow*)> on_command;
  std::function<void()> on_open_console;
  std::function<void()> on_open_skin;
  std::function<void()> on_exit;
  std::function<std::vector<SkinHostWindow*> const&()> get_siblings;
};

class SkinHostWindow {
public:
  SkinHostWindow() = default;
  ~SkinHostWindow();

  bool create(
      HINSTANCE instance_in,
      tt::render::GraphicsContext& gfx_in,
      tt::skin::SkinWindowKind kind_in,
      HostCallbacks callbacks_in);

  void destroy();
  void setModel(
      tt::skin::SkinModel const* model_in,
      tt::render::SkinBitmapSet* bitmaps_in);

  void setVisible(bool visible_in);
  bool isVisible() const;
  void setUserScale(float scale_in);
  void setTextMode(tt::render::SampleTextMode mode_in);
  void setShowHitBoxes(bool show_in);
  void setPlaying(bool playing_in);
  void redraw();
  bool saveScreenshot(std::filesystem::path const& path) const;

  HWND hwnd() const;
  tt::skin::SkinWindowKind kind() const;
  tt::core::SizeI designSize() const;

  static void registerClass(HINSTANCE instance_in);

private:
  struct ControlBinding {
    std::wstring tag;
    bool is_slider = false;
    tt::core::ButtonController button;
    tt::core::SliderController slider;
  };

  static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
  LRESULT handleMessage(UINT msg, WPARAM wparam, LPARAM lparam);

  void rebuildControls();
  void updateWindowSizeForDpi();
  void handlePointer(tt::core::PointerEventType type, POINT client_pt);
  void applySnapAndMove(POINT screen_pt);
  void collectDockedSiblings();
  void showContextMenu(POINT screen_pt);

  HWND window_hwnd = nullptr;
  tt::render::GraphicsContext* gfx = nullptr;
  tt::skin::SkinWindowKind window_kind = tt::skin::SkinWindowKind::Player;
  tt::skin::SkinModel const* model = nullptr;
  tt::skin::SkinWindow const* skin_win = nullptr;
  tt::render::SkinBitmapSet* bitmaps = nullptr;
  HostCallbacks callbacks;

  tt::render::LayeredDibTarget target;
  tt::render::WindowRenderState render_state;
  std::vector<ControlBinding> controls;

  float user_scale = 0.0f; // 0 = auto (system DPI)
  bool visible = false;
  bool tracking_mouse = false;
  bool dragging_window = false;
  POINT drag_start_cursor{};
  RECT drag_start_rect{};

  struct DockedPeer {
    HWND hwnd = nullptr;
    RECT start_rect{};
  };
  std::vector<DockedPeer> docked_peers;
  int active_control_idx = -1;
};

} // namespace tt::viewer
