#pragma once

#include <windows.h>

namespace tt::win {

// Reusable dark-mode brush set for native Win32 popup dialogs.
struct DarkDialogTheme {
  bool enabled = false;
  HBRUSH bg_brush = nullptr;
  HBRUSH edit_brush = nullptr;

  DarkDialogTheme() = default;
  ~DarkDialogTheme();

  DarkDialogTheme(DarkDialogTheme const&) = delete;
  DarkDialogTheme& operator=(DarkDialogTheme const&) = delete;

  void init(bool dark_mode);
  void cleanup();
};

// Draws a flat dark-mode push button inside WM_DRAWITEM.
void drawDarkOwnerButton(DRAWITEMSTRUCT const& dis, UINT default_btn_id = IDOK);

// Handles WM_ERASEBKGND, WM_CTLCOLORDLG, WM_CTLCOLORSTATIC, WM_CTLCOLOREDIT, and
// WM_DRAWITEM (for ODT_BUTTON) when theme.enabled is true.
// Returns true if the message was handled and out_result should be returned.
bool handleDarkDialogMessage(
    DarkDialogTheme const& theme,
    HWND hwnd,
    UINT msg,
    WPARAM wparam,
    LPARAM lparam,
    LRESULT& out_result,
    UINT default_btn_id = IDOK);

// Subclasses checkboxes, radio buttons, and group boxes inside `dlg` for crisp dark-mode text & boxes.
void applyDarkDialogControls(HWND dlg, DarkDialogTheme const& theme, int dpi = 96);

} // namespace tt::win
