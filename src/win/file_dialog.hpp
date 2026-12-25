#pragma once

#include <windows.h>

#include <filesystem>
#include <optional>

namespace tt::win {

std::optional<std::filesystem::path> openSkinFileDialog(HWND owner);

} // namespace tt::win
