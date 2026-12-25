#include "win/file_dialog.hpp"
#include "win/com_ptr.hpp"

#include <shobjidl.h>

namespace tt::win {

std::optional<std::filesystem::path> openSkinFileDialog(HWND owner) {
  ComPtr<IFileOpenDialog> dialog;
  HRESULT hr = CoCreateInstance(
      CLSID_FileOpenDialog,
      nullptr,
      CLSCTX_INPROC_SERVER,
      IID_PPV_ARGS(&dialog));
  if (FAILED(hr))
    return std::nullopt;

  COMDLG_FILTERSPEC const filters[] = {
    {L"TTPlayer Skin (*.skn)", L"*.skn"},
    {L"All Files (*.*)", L"*.*"}
  };
  dialog->SetFileTypes(2, filters);
  dialog->SetTitle(L"Select Skin Package (.skn)");

  hr = dialog->Show(owner);
  if (FAILED(hr))
    return std::nullopt;

  ComPtr<IShellItem> item;
  hr = dialog->GetResult(&item);
  if (FAILED(hr))
    return std::nullopt;

  PWSTR file_path = nullptr;
  hr = item->GetDisplayName(SIGDN_FILESYSPATH, &file_path);
  if (FAILED(hr) || !file_path)
    return std::nullopt;

  std::filesystem::path result(file_path);
  CoTaskMemFree(file_path);
  return result;
}

} // namespace tt::win
