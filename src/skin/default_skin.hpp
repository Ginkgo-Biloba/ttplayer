#pragma once

#include "skin/skin_archive.hpp"

#include <windows.h>

namespace tt::skin {

SkinArchive loadEmbeddedDefaultSkin(HINSTANCE instance_in, UINT resource_id);

} // namespace tt::skin
