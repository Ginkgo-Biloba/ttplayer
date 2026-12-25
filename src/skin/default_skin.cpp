#include "skin/default_skin.hpp"

namespace tt::skin {

SkinArchive loadEmbeddedDefaultSkin(HINSTANCE instance_in, UINT resource_id) {
  HRSRC const res = FindResourceW(instance_in, MAKEINTRESOURCEW(resource_id), RT_RCDATA);
  if (!res)
    return {};

  DWORD const size = SizeofResource(instance_in, res);
  HGLOBAL const loaded = LoadResource(instance_in, res);
  if (!loaded || size == 0)
    return {};

  void const* ptr = LockResource(loaded);
  if (!ptr)
    return {};

  ArchiveReport report;
  SkinArchive archive = SkinArchive::openFromZipBytes(
      static_cast<std::uint8_t const*>(ptr),
      static_cast<size_t>(size),
      {},
      report);
  return report.ok ? archive : SkinArchive{};
}

} // namespace tt::skin
