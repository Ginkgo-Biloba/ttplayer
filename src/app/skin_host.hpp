#pragma once

#include "core/geometry.hpp"
#include "core/input.hpp"
#include "render/d2d_context.hpp"
#include "render/skin_renderer.hpp"
#include "skin/skin_model.hpp"

#include <windows.h>

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace tt::app {

class SkinHost;

class ISkinHostDelegate {
public:
  virtual ~ISkinHostDelegate() = default;

  virtual void onSkinCommand(
      tt::core::CommandId cmd,
      std::wstring const& tag,
      float value,
      bool is_preview,
      SkinHost* sender) = 0;
  virtual void onSkinContextMenu(POINT screen_pt, SkinHost* sender) = 0;
  virtual void onSkinDropFiles(std::vector<std::filesystem::path> const& paths, SkinHost* sender, bool is_external_open = false) = 0;
  virtual void onLedClick() = 0;
  virtual void onMainInfoDoubleClick() {}
  virtual void onMainBlankDoubleClick() {}
  virtual void onPowerSuspend() = 0;
  virtual void onPowerResume() = 0;
  virtual void onMainWindowActivated() = 0;
  virtual void onVisualClick() {}
  virtual void onMainWindowClose() = 0;
  virtual void onAuxiliaryWindowClose(tt::skin::SkinWindowKind kind) = 0;
  virtual void onTimer(UINT_PTR timer_id) = 0;
  virtual void onTrayIconEvent(LPARAM lparam) { (void)lparam; }
  virtual std::wstring getSkinTooltipText(std::wstring_view tag) = 0;
  virtual std::wstring getPlaylistRowTooltipText(int index)
  {
    (void)index;
    return {};
  }
  virtual std::vector<SkinHost*> const& getSkinSiblings() = 0;
  virtual void onSkinEscapeKey() {}
  virtual void onGlobalHotKey(int hotkey_id) { (void)hotkey_id; }
  virtual void onSkinWindowMovedOrSized(SkinHost* sender) { (void)sender; }
  virtual void onSystemThemeChanged() {}
  virtual std::wstring getMenuCommandTip(UINT cmd_id)
  {
    (void)cmd_id;
    return {};
  }

  virtual void onPlaylistToolbarClick(int button_index, RECT button_screen_rect)
  {
    (void)button_index;
    (void)button_screen_rect;
  }

  virtual bool isInPlaylistLeftPane(tt::core::PointI pt, tt::core::RectI const& list_bounds)
  {
    (void)pt;
    (void)list_bounds;
    return false;
  }
  virtual void onPlaylistPaneFocus(bool left_pane) { (void)left_pane; }
  virtual int hitTestPlaylistList(tt::core::PointI pt, tt::core::RectI const& list_bounds)
  {
    (void)pt;
    (void)list_bounds;
    return -1;
  }
  virtual void onPlaylistListClick(int list_index) { (void)list_index; }
  virtual int hitTestPlaylistRow(tt::core::PointI pt, tt::core::RectI const& list_bounds)
  {
    (void)pt;
    (void)list_bounds;
    return -1;
  }
  virtual void onPlaylistRowClick(int index, bool ctrl, bool shift)
  {
    (void)index;
    (void)ctrl;
    (void)shift;
  }
  virtual void onPlaylistRowDoubleClick(int index) { (void)index; }
  virtual void onPlaylistWheel(int delta_y, int view_height)
  {
    (void)delta_y;
    (void)view_height;
  }
  virtual void onPlaylistScrollToRatio(float ratio_0_to_1, int view_height)
  {
    (void)ratio_0_to_1;
    (void)view_height;
  }
  virtual bool isPlaylistRowSelected(int index)
  {
    (void)index;
    return false;
  }
  virtual bool isOnPlaylistSplitter(tt::core::PointI pt, tt::core::RectI const& list_bounds)
  {
    (void)pt;
    (void)list_bounds;
    return false;
  }
  virtual void onPlaylistSplitterDrag(int new_left_width, int total_list_width)
  {
    (void)new_left_width;
    (void)total_list_width;
  }
  virtual void onPlaylistTrackDragMove(tt::core::PointI pt, tt::core::RectI const& list_bounds)
  {
    (void)pt;
    (void)list_bounds;
  }
  virtual void onPlaylistTrackDragDrop(tt::core::PointI pt, tt::core::RectI const& list_bounds)
  {
    (void)pt;
    (void)list_bounds;
  }
  virtual void onPlaylistTypeChar(wchar_t ch, int view_height)
  {
    (void)ch;
    (void)view_height;
  }
  virtual void onPlaylistKeyDown(UINT vk, bool ctrl, bool shift, int view_height)
  {
    (void)vk;
    (void)ctrl;
    (void)shift;
    (void)view_height;
  }
  virtual bool onLyricDragBegin(int logical_x, int logical_y)
  {
    (void)logical_x;
    (void)logical_y;
    return false;
  }
  virtual void onLyricDragMove(int logical_x, int logical_y)
  {
    (void)logical_x;
    (void)logical_y;
  }
  virtual void onLyricDragEnd() {}
  virtual void onLyricDragCancel() {}
};

class SkinHost {
public:
  SkinHost() = default;
  ~SkinHost();

  bool create(
      HINSTANCE instance_in,
      tt::render::GraphicsContext& gfx_in,
      tt::skin::SkinWindowKind kind_in,
      ISkinHostDelegate* delegate_in,
      HWND owner_hwnd = nullptr);

  void destroy();
  void setModel(
      tt::skin::SkinModel const* model_in,
      tt::render::SkinBitmapSet* bitmaps_in);

  void setVisible(bool visible_in);
  bool isVisible() const;
  void setTopmost(bool topmost);
  void setAlpha(std::uint8_t alpha_in);
  void setCustomScalePercent(int percent);
  float effectiveScale() const;
  void setButtonToggled(std::wstring const& tag, bool toggled);
  void setPosition(int x, int y);
  POINT position() const;
  void setDesignSizeOverride(int w, int h);
  void setMiniLyricMode(bool enable, int fixed_design_height = 0);
  tt::core::SizeI activeDesignSize() const;
  void setSliderValue(std::wstring const& tag, float val);
  tt::render::WindowRenderState& renderState() { return render_state; }
  tt::render::WindowRenderState const& renderState() const { return render_state; }
  bool isSliderDragging(std::wstring const& tag) const;
  bool isScreenPointInLeftPlaylistPane(POINT screen_pt) const;
  tt::core::PointI screenToDesignPoint(POINT screen_pt) const;
  tt::core::RectI playlistListBoundsPublic() const { return playlistListBounds(); }
  tt::core::RectI lyricAreaBoundsPublic() const;
  RECT lyricAreaScreenRect() const;
  bool hitTestVisualAtScreenPoint(POINT screen_pt) const;
  RECT controlScreenRect(std::wstring_view tag) const;
  void beginPlaylistInlineEdit(
      int list_index,
      int row_height,
      int left_pane_width,
      std::wstring const& initial_text,
      std::function<void(std::wstring const& text, bool accepted)> on_finish);

  void redraw();
  HWND hwnd() const { return window_hwnd; }
  tt::skin::SkinWindowKind kind() const { return window_kind; }
  tt::core::SizeI designSize() const;

  static void registerClass(HINSTANCE instance_in);
  static constexpr UINT kTrayCallbackMsg = WM_APP + 101;

private:
  struct ControlBinding {
    std::wstring tag;
    bool is_slider = false;
    tt::core::ButtonController button;
    tt::core::SliderController slider;
  };

  struct DockedSibling {
    SkinHost* host = nullptr;
    RECT start_rect{};
  };

  static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
  LRESULT handleMessage(UINT msg, WPARAM wparam, LPARAM lparam);

  void rebuildControls();
  void updateWindowSizeForDpi();
  tt::core::RectI anchorControlBounds(tt::skin::SkinControl const& ctrl) const;
  void handlePointer(tt::core::PointerEventType type, POINT client_pt);
  void applySnapAndMove(POINT screen_pt);
  void collectDockedSiblings();
  tt::core::RectI playlistListBounds() const;
  tt::core::RectI playlistScrollbarRect(int& out_arrow_h) const;
  void computeScrollbarThumb(
      tt::core::RectI const& sb_rc,
      int arrow_h,
      float& out_ty,
      float& out_th,
      float& out_travel) const;

  HWND window_hwnd = nullptr;
  HWND tooltip_hwnd = nullptr;
  HWND menu_tooltip_hwnd = nullptr;
  std::wstring last_tooltip_tag;
  std::wstring last_tooltip_text;
  tt::render::GraphicsContext* gfx = nullptr;
  tt::skin::SkinWindowKind window_kind = tt::skin::SkinWindowKind::Player;
  tt::skin::SkinModel const* model = nullptr;
  tt::skin::SkinWindow const* skin_win = nullptr;
  tt::render::SkinBitmapSet* bitmaps = nullptr;
  ISkinHostDelegate* delegate = nullptr;

  tt::render::LayeredDibTarget target;
  tt::render::WindowRenderState render_state;
  tt::visual::ScopeRenderer scope_renderer;
  tt::visual::StarfieldRenderer starfield_renderer;
  std::vector<ControlBinding> controls;

  bool visible = false;
  bool resizing_window = false;
  std::uint8_t window_alpha = 255;
  int custom_scale_percent = 0;
  std::vector<std::wstring> toggled_buttons;
  bool tracking_mouse = false;
  bool dragging_window = false;
  bool dragging_lyric = false;
  int mini_lyric_fixed_h = 0;
  bool dragging_splitter = false;
  bool dragging_scrollbar = false;
  bool pending_track_drag = false;
  bool dragging_tracks = false;
  POINT track_drag_start_pt{};
  float scrollbar_grab_offset = 0.0f;
  POINT drag_start_cursor{};
  RECT drag_start_rect{};
  std::vector<DockedSibling> docked_siblings;
  int active_control_idx = -1;
  HWND inline_edit_hwnd = nullptr;
  HFONT inline_edit_font = nullptr;
};

} // namespace tt::app
