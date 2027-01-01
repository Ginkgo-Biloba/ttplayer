#include "win/theme.hpp"

#include <commctrl.h>
#include <dwmapi.h>
#include <uxtheme.h>

#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "uxtheme.lib")

namespace tt::win {

namespace detail {

enum PreferredAppMode {
  Default = 0,
  AllowDark = 1,
  ForceDark = 2,
  ForceLight = 3,
  Max = 4,
};

using RefreshImmersiveColorPolicyStateFn = void(WINAPI*)();
using SetPreferredAppModeFn = PreferredAppMode(WINAPI*)(PreferredAppMode);
using AllowDarkModeForWindowFn = bool(WINAPI*)(HWND, bool);
using FlushMenuThemesFn = void(WINAPI*)();

HMODULE uxthemeModule()
{
  static HMODULE mod = LoadLibraryW(L"uxtheme.dll");
  return mod;
}

} // namespace detail

bool isSystemDarkMode()
{
  DWORD val = 1;
  DWORD size = sizeof(val);
  LSTATUS const st = RegGetValueW(
      HKEY_CURRENT_USER,
      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
      L"AppsUseLightTheme",
      RRF_RT_REG_DWORD,
      nullptr,
      &val,
      &size);
  if (st != ERROR_SUCCESS)
    return false;
  return val == 0;
}

bool resolveDarkMode(int theme_mode)
{
  if (theme_mode == static_cast<int>(AppThemeMode::Dark))
    return true;
  if (theme_mode == static_cast<int>(AppThemeMode::Light))
    return false;
  return isSystemDarkMode();
}

bool isImmersiveColorSetChange(LPARAM lparam)
{
  if (!lparam)
    return false;
  auto const* str = reinterpret_cast<wchar_t const*>(lparam);
  return _wcsicmp(str, L"ImmersiveColorSet") == 0;
}

void applyAppTheme(int theme_mode)
{
  HMODULE ux = detail::uxthemeModule();
  if (!ux)
    return;

  auto* refresh_policy = reinterpret_cast<detail::RefreshImmersiveColorPolicyStateFn>(
      GetProcAddress(ux, MAKEINTRESOURCEA(104)));
  auto* set_preferred = reinterpret_cast<detail::SetPreferredAppModeFn>(
      GetProcAddress(ux, MAKEINTRESOURCEA(135)));
  auto* flush_menus = reinterpret_cast<detail::FlushMenuThemesFn>(
      GetProcAddress(ux, MAKEINTRESOURCEA(136)));

  if (refresh_policy)
    refresh_policy();

  if (set_preferred)
  {
    detail::PreferredAppMode mode = detail::AllowDark;
    if (theme_mode == static_cast<int>(AppThemeMode::Dark))
      mode = detail::ForceDark;
    else if (theme_mode == static_cast<int>(AppThemeMode::Light))
      mode = detail::ForceLight;
    set_preferred(mode);
  }
  if (flush_menus)
    flush_menus();
}

void applyWindowDarkTitleBar(HWND hwnd, bool dark)
{
  if (!hwnd || !IsWindow(hwnd))
    return;

  BOOL const use_dark = dark ? TRUE : FALSE;
  // DWMWA_USE_IMMERSIVE_DARK_MODE = 20 (Win10 2004+ / Win11), 19 (Win10 1809-1909)
  HRESULT hr = DwmSetWindowAttribute(hwnd, 20, &use_dark, sizeof(use_dark));
  if (FAILED(hr))
    DwmSetWindowAttribute(hwnd, 19, &use_dark, sizeof(use_dark));

  HMODULE ux = detail::uxthemeModule();
  if (ux)
  {
    auto* allow_win = reinterpret_cast<detail::AllowDarkModeForWindowFn>(
        GetProcAddress(ux, MAKEINTRESOURCEA(133)));
    if (allow_win)
      allow_win(hwnd, dark);
  }

  SetWindowPos(
      hwnd, nullptr, 0, 0, 0, 0,
      SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

void applyControlDarkTheme(HWND hwnd, bool dark)
{
  if (!hwnd || !IsWindow(hwnd))
    return;

  wchar_t cls[64]{};
  GetClassNameW(hwnd, cls, 64);
  if (_wcsicmp(cls, L"ComboBox") == 0)
  {
    SetWindowTheme(hwnd, dark ? L"DarkMode_CFD" : nullptr, nullptr);
    return;
  }
  if (_wcsicmp(cls, L"SysListView32") == 0)
  {
    SetWindowTheme(hwnd, dark ? L"DarkMode_Explorer" : nullptr, nullptr);
    ListView_SetExtendedListViewStyleEx(hwnd, LVS_EX_GRIDLINES, dark ? 0 : LVS_EX_GRIDLINES);
    ListView_SetBkColor(hwnd, dark ? RGB(38, 38, 38) : GetSysColor(COLOR_WINDOW));
    ListView_SetTextBkColor(hwnd, dark ? RGB(38, 38, 38) : GetSysColor(COLOR_WINDOW));
    ListView_SetTextColor(hwnd, dark ? RGB(232, 232, 232) : GetSysColor(COLOR_WINDOWTEXT));
    return;
  }
  SetWindowTheme(hwnd, dark ? L"DarkMode_Explorer" : nullptr, nullptr);
}

} // namespace tt::win
