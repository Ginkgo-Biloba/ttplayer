#pragma once

#include "render/d2d_context.hpp"
#include "render/skin_renderer.hpp"
#include "skin/skin_model.hpp"
#include "skin_viewer/skin_window.hpp"

#include <windows.h>

#include <filesystem>
#include <memory>
#include <vector>

namespace tt::viewer {

class ViewerApp {
public:
  bool initialize(HINSTANCE instance_in, std::filesystem::path const& initial_skin, float initial_scale);
  int run();
  bool runSwapStressTest(int iterations);
  bool saveAllScreenshots(std::filesystem::path const& out_dir);
  void shutdown();

  bool loadSkin(std::filesystem::path const& path);

private:
  static LRESULT CALLBACK consoleWndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
  LRESULT handleConsoleMessage(UINT msg, WPARAM wparam, LPARAM lparam);

  void createConsoleWindow();
  void layoutConsoleChildren();
  void switchConsoleTab(int tab_idx);
  void updateConsoleControls();
  void applyScaleToHosts(float scale_in);
  void applyTextModeToHosts(tt::render::SampleTextMode mode_in);
  void applyHitBoxesToHosts(bool show_in);
  void positionDefaultHostWindows(bool keep_player_anchor = false);
  void handleHostCommand(tt::core::CommandId cmd, SkinHostWindow* source);

  HINSTANCE instance = nullptr;
  tt::render::GraphicsContext gfx;
  tt::skin::SkinArchive default_skin_archive;
  tt::skin::SkinModel model;
  tt::render::SkinBitmapSet host_bitmaps;
  std::filesystem::path current_skin_path;

  std::vector<std::unique_ptr<SkinHostWindow>> hosts;
  std::vector<SkinHostWindow*> host_ptrs;

  // Console window & controls
  HWND console_hwnd = nullptr;
  HWND tab_ctrl = nullptr;
  HWND skin_path_edit = nullptr;
  HWND browse_btn = nullptr;
  HWND scale_combo = nullptr;
  HWND text_combo = nullptr;
  HWND chk_hitboxes = nullptr;
  HWND chk_player = nullptr;
  HWND chk_playlist = nullptr;
  HWND chk_lyric = nullptr;
  HWND chk_eq = nullptr;
  HWND chk_mini = nullptr;
  HWND chk_deskbar = nullptr;
  HWND label_skin = nullptr;
  HWND label_scale = nullptr;
  HWND label_text = nullptr;
  HWND label_windows = nullptr;

  // Tab 1: Diagnostics text box
  HWND diag_edit = nullptr;

  HFONT ui_font = nullptr;
  int current_tab = 0;
  float user_scale = 0.0f;
  tt::render::SampleTextMode text_mode = tt::render::SampleTextMode::Normal;
  bool show_hit_boxes = false;
  bool is_playing = false;
};

} // namespace tt::viewer
