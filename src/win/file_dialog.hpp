#pragma once

#include <windows.h>

#include <filesystem>
#include <optional>
#include <vector>

namespace tt::win {

struct FolderDialogResult {
  std::filesystem::path path;
  bool include_subfolders = true;
};

std::optional<std::filesystem::path> openSkinFileDialog(HWND owner);
std::vector<std::filesystem::path> openAudioFilesDialog(HWND owner, bool allow_multi);
std::vector<std::filesystem::path> openPlaylistFilesDialog(HWND owner, bool allow_multi);
std::optional<std::filesystem::path> openFolderDialog(HWND owner, wchar_t const* title);
std::optional<FolderDialogResult> openFolderDialogWithSubfolders(
    HWND owner,
    wchar_t const* title,
    bool default_include_subfolders = true);
std::optional<std::filesystem::path> savePlaylistFileDialog(HWND owner, std::wstring const& default_name);

} // namespace tt::win
