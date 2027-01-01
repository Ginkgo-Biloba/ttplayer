#pragma once

#include <windows.h>

namespace tt::win {

enum class AppThemeMode {
  Auto = 0,
  Light = 1,
  Dark = 2,
};

bool isSystemDarkMode();
bool resolveDarkMode(int theme_mode);
bool isImmersiveColorSetChange(LPARAM lparam);

// Applies preferred app mode for native Win32 context menus (HMENU) on Win10 1809+.
// Safely no-ops on older builds (1703-1803).
void applyAppTheme(int theme_mode);

// Enables or disables immersive dark title bar on Win10 1809+ / Win11.
void applyWindowDarkTitleBar(HWND hwnd, bool dark);

// Applies DarkMode_Explorer theme to a Win32 control when dark is true.
void applyControlDarkTheme(HWND hwnd, bool dark);

} // namespace tt::win
