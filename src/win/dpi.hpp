#pragma once

#include <windows.h>

namespace tt::win {

void enablePerMonitorV2Dpi();
int windowDpi(HWND hwnd);
void clampWindowToVisibleWorkArea(HWND hwnd);

} // namespace tt::win
