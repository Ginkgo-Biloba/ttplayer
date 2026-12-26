#include "app/menu_icons.hpp"
#include "render/svg_renderer.hpp"

#include <cstring>
#include <vector>

namespace tt::app {

MenuIconCache::~MenuIconCache()
{
  clear();
}

void MenuIconCache::clear()
{
  for (auto& kv : cache)
  {
    if (kv.second)
      DeleteObject(kv.second);
  }
  cache.clear();
}

HBITMAP MenuIconCache::getIconBitmap(
    HINSTANCE instance,
    tt::render::GraphicsContext& gfx,
    UINT resource_id,
    int size_px)
{
  if (!instance || size_px <= 0)
    return nullptr;

  unsigned long long const key = (static_cast<unsigned long long>(size_px) << 32) | resource_id;
  auto it = cache.find(key);
  if (it != cache.end())
    return it->second;

  HRSRC hr = FindResourceW(instance, MAKEINTRESOURCEW(resource_id), RT_RCDATA);
  if (!hr)
    return nullptr;
  DWORD const sz = SizeofResource(instance, hr);
  HGLOBAL hg = LoadResource(instance, hr);
  void const* ptr = hg ? LockResource(hg) : nullptr;
  if (!ptr || sz == 0)
    return nullptr;

  std::vector<std::uint8_t> pixels;
  if (!tt::render::SvgRenderer::renderSvgBytesToPbgra(
          gfx,
          static_cast<std::uint8_t const*>(ptr),
          sz,
          size_px,
          size_px,
          pixels))
  {
    return nullptr;
  }

  BITMAPINFO bmi{};
  bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bmi.bmiHeader.biWidth = size_px;
  bmi.bmiHeader.biHeight = -size_px; // Top-down
  bmi.bmiHeader.biPlanes = 1;
  bmi.bmiHeader.biBitCount = 32;
  bmi.bmiHeader.biCompression = BI_RGB;

  void* dib_bits = nullptr;
  HBITMAP bmp = CreateDIBSection(nullptr, &bmi, DIB_RGB_COLORS, &dib_bits, nullptr, 0);
  if (!bmp || !dib_bits)
  {
    if (bmp)
      DeleteObject(bmp);
    return nullptr;
  }

  std::memcpy(dib_bits, pixels.data(), pixels.size());
  cache.emplace(key, bmp);
  return bmp;
}

void MenuIconCache::setMenuItemIcon(
    HMENU menu,
    UINT item_id,
    HINSTANCE instance,
    tt::render::GraphicsContext& gfx,
    UINT resource_id,
    int size_px,
    bool by_position)
{
  if (!menu || resource_id == 0)
    return;
  HBITMAP bmp = getIconBitmap(instance, gfx, resource_id, size_px);
  if (!bmp)
    return;

  MENUITEMINFOW mii{};
  mii.cbSize = sizeof(mii);
  mii.fMask = MIIM_BITMAP;
  mii.hbmpItem = bmp;
  SetMenuItemInfoW(menu, item_id, by_position ? TRUE : FALSE, &mii);
}

} // namespace tt::app
