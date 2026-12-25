#include "win/dpi.hpp"

#include <algorithm>

namespace tt::win {

void enablePerMonitorV2Dpi() {
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
}

int windowDpi(HWND hwnd) {
  if (!hwnd)
    return 96;
  UINT const dpi = GetDpiForWindow(hwnd);
  return dpi > 0 ? static_cast<int>(dpi) : 96;
}

void clampWindowToVisibleWorkArea(HWND hwnd) {
  if (!hwnd || IsIconic(hwnd))
    return;

  RECT wr{};
  if (!GetWindowRect(hwnd, &wr))
    return;

  HMONITOR const mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
  MONITORINFO mi{};
  mi.cbSize = sizeof(mi);
  if (!GetMonitorInfoW(mon, &mi))
    return;

  RECT const& wa = mi.rcWork;
  int const w = wr.right - wr.left;
  int const h = wr.bottom - wr.top;
  int x = wr.left;
  int y = wr.top;

  if (x + w > wa.right)
    x = wa.right - w;
  if (y + h > wa.bottom)
    y = wa.bottom - h;
  if (x < wa.left)
    x = wa.left;
  if (y < wa.top)
    y = wa.top;

  if (x != wr.left || y != wr.top)
    SetWindowPos(hwnd, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

} // namespace tt::win
