#pragma once

#include "core/macros.hpp"
#include "render/d2d_context.hpp"

#include <windows.h>

#include <unordered_map>

namespace tt::app {

class MenuIconCache {
public:
  TT_NONCOPYABLE(MenuIconCache);

  MenuIconCache() = default;
  ~MenuIconCache();

  void clear();

  // Returns a cached 32bpp PBGRA HBITMAP for the given resource ID and icon pixel size.
  HBITMAP getIconBitmap(
      HINSTANCE instance,
      tt::render::GraphicsContext& gfx,
      UINT resource_id,
      int size_px);

  // Helper to attach an icon bitmap to a Win32 menu item.
  void setMenuItemIcon(
      HMENU menu,
      UINT item_id,
      HINSTANCE instance,
      tt::render::GraphicsContext& gfx,
      UINT resource_id,
      int size_px,
      bool by_position = false);

private:
  std::unordered_map<unsigned long long, HBITMAP> cache;
};

} // namespace tt::app
