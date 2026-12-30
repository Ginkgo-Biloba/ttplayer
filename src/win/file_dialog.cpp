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

std::vector<std::filesystem::path> openAudioFilesDialog(HWND owner, bool allow_multi) {
  std::vector<std::filesystem::path> results;
  ComPtr<IFileOpenDialog> dialog;
  HRESULT hr = CoCreateInstance(
      CLSID_FileOpenDialog,
      nullptr,
      CLSCTX_INPROC_SERVER,
      IID_PPV_ARGS(&dialog));
  if (FAILED(hr))
    return results;

  COMDLG_FILTERSPEC const filters[] = {
    {L"支持的所有音频格式", L"*.mp3;*.m4a;*.aac;*.ogg;*.opus;*.flac;*.ape;*.alac;*.wav;*.wv;*.mpc;*.tta;*.cue;*.m3u;*.m3u8"},
    {L"所有文件 (*.*)", L"*.*"}
  };
  dialog->SetFileTypes(2, filters);
  dialog->SetTitle(L"打开音频文件");

  if (allow_multi) {
    DWORD opts = 0;
    if (SUCCEEDED(dialog->GetOptions(&opts)))
      dialog->SetOptions(opts | FOS_ALLOWMULTISELECT);
  }

  hr = dialog->Show(owner);
  if (FAILED(hr))
    return results;

  ComPtr<IShellItemArray> items;
  hr = dialog->GetResults(&items);
  if (FAILED(hr) || !items)
    return results;

  DWORD count = 0;
  items->GetCount(&count);
  for (DWORD i = 0; i < count; ++i) {
    ComPtr<IShellItem> item;
    if (SUCCEEDED(items->GetItemAt(i, &item)) && item) {
      PWSTR file_path = nullptr;
      if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &file_path)) && file_path) {
        results.emplace_back(file_path);
        CoTaskMemFree(file_path);
      }
    }
  }
  return results;
}

std::optional<std::filesystem::path> openFolderDialog(HWND owner, wchar_t const* title) {
  ComPtr<IFileOpenDialog> dialog;
  HRESULT hr = CoCreateInstance(
      CLSID_FileOpenDialog,
      nullptr,
      CLSCTX_INPROC_SERVER,
      IID_PPV_ARGS(&dialog));
  if (FAILED(hr))
    return std::nullopt;

  DWORD opts = 0;
  if (SUCCEEDED(dialog->GetOptions(&opts)))
    dialog->SetOptions(opts | FOS_PICKFOLDERS | FOS_PATHMUSTEXIST);
  if (title)
    dialog->SetTitle(title);

  hr = dialog->Show(owner);
  if (FAILED(hr))
    return std::nullopt;

  ComPtr<IShellItem> item;
  hr = dialog->GetResult(&item);
  if (FAILED(hr) || !item)
    return std::nullopt;

  PWSTR folder_path = nullptr;
  hr = item->GetDisplayName(SIGDN_FILESYSPATH, &folder_path);
  if (FAILED(hr) || !folder_path)
    return std::nullopt;

  std::filesystem::path result(folder_path);
  CoTaskMemFree(folder_path);
  return result;
}

std::optional<FolderDialogResult> openFolderDialogWithSubfolders(
    HWND owner,
    wchar_t const* title,
    bool default_include_subfolders) {
  ComPtr<IFileOpenDialog> dialog;
  HRESULT hr = CoCreateInstance(
      CLSID_FileOpenDialog,
      nullptr,
      CLSCTX_INPROC_SERVER,
      IID_PPV_ARGS(&dialog));
  if (FAILED(hr))
    return std::nullopt;

  DWORD opts = 0;
  if (SUCCEEDED(dialog->GetOptions(&opts)))
    dialog->SetOptions(opts | FOS_PICKFOLDERS | FOS_PATHMUSTEXIST);
  if (title)
    dialog->SetTitle(title);

  constexpr DWORD kChkSubfoldersId = 1001;
  ComPtr<IFileDialogCustomize> customize;
  if (SUCCEEDED(dialog->QueryInterface(IID_PPV_ARGS(&customize))) && customize) {
    customize->AddCheckButton(
        kChkSubfoldersId,
        L"包含子目录",
        default_include_subfolders ? TRUE : FALSE);
  }

  hr = dialog->Show(owner);
  if (FAILED(hr))
    return std::nullopt;

  FolderDialogResult out;
  out.include_subfolders = default_include_subfolders;
  if (customize) {
    BOOL checked = default_include_subfolders ? TRUE : FALSE;
    if (SUCCEEDED(customize->GetCheckButtonState(kChkSubfoldersId, &checked)))
      out.include_subfolders = (checked != FALSE);
  }

  ComPtr<IShellItem> item;
  hr = dialog->GetResult(&item);
  if (FAILED(hr) || !item)
    return std::nullopt;

  PWSTR folder_path = nullptr;
  hr = item->GetDisplayName(SIGDN_FILESYSPATH, &folder_path);
  if (FAILED(hr) || !folder_path)
    return std::nullopt;

  out.path = folder_path;
  CoTaskMemFree(folder_path);
  return out;
}

std::vector<std::filesystem::path> openPlaylistFilesDialog(HWND owner, bool allow_multi) {
  std::vector<std::filesystem::path> result;
  ComPtr<IFileOpenDialog> dialog;
  HRESULT hr = CoCreateInstance(
      CLSID_FileOpenDialog,
      nullptr,
      CLSCTX_INPROC_SERVER,
      IID_PPV_ARGS(&dialog));
  if (FAILED(hr))
    return result;

  DWORD opts = 0;
  if (SUCCEEDED(dialog->GetOptions(&opts))) {
    opts |= FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST;
    if (allow_multi)
      opts |= FOS_ALLOWMULTISELECT;
    dialog->SetOptions(opts);
  }

  COMDLG_FILTERSPEC const filters[] = {
    {L"播放列表文件 (*.m3u;*.m3u8)", L"*.m3u;*.m3u8"},
    {L"所有文件 (*.*)", L"*.*"}
  };
  dialog->SetFileTypes(2, filters);
  dialog->SetTitle(L"添加播放列表");

  hr = dialog->Show(owner);
  if (FAILED(hr))
    return result;

  ComPtr<IShellItemArray> items;
  hr = dialog->GetResults(&items);
  if (FAILED(hr) || !items)
    return result;

  DWORD count = 0;
  items->GetCount(&count);
  for (DWORD i = 0; i < count; ++i) {
    ComPtr<IShellItem> item;
    if (SUCCEEDED(items->GetItemAt(i, &item)) && item) {
      PWSTR psz = nullptr;
      if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &psz)) && psz) {
        result.emplace_back(psz);
        CoTaskMemFree(psz);
      }
    }
  }
  return result;
}

std::optional<std::filesystem::path> savePlaylistFileDialog(HWND owner, std::wstring const& default_name) {
  ComPtr<IFileSaveDialog> dialog;
  HRESULT hr = CoCreateInstance(
      CLSID_FileSaveDialog,
      nullptr,
      CLSCTX_INPROC_SERVER,
      IID_PPV_ARGS(&dialog));
  if (FAILED(hr))
    return std::nullopt;

  COMDLG_FILTERSPEC const filters[] = {
    {L"M3U8 播放列表 (*.m3u8)", L"*.m3u8"},
    {L"所有文件 (*.*)", L"*.*"}
  };
  dialog->SetFileTypes(2, filters);
  dialog->SetDefaultExtension(L"m3u8");
  dialog->SetTitle(L"保存播放列表");
  if (!default_name.empty())
    dialog->SetFileName(default_name.c_str());

  hr = dialog->Show(owner);
  if (FAILED(hr))
    return std::nullopt;

  ComPtr<IShellItem> item;
  hr = dialog->GetResult(&item);
  if (FAILED(hr) || !item)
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
