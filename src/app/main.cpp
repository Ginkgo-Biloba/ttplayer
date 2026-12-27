#include "app/player_app.hpp"
#include "core/logger.hpp"
#include "win/dpi.hpp"
#include "win/wic_decoder.hpp"

#include <windows.h>
#include <shellapi.h>

#include <filesystem>
#include <vector>

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int)
{
  int argc = 0;
  std::vector<std::filesystem::path> startup_files;
  if (LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc))
  {
    for (int i = 1; i < argc; ++i)
    {
      if (argv[i] && argv[i][0] != L'\0')
        startup_files.emplace_back(argv[i]);
    }
    LocalFree(argv);
  }

  HANDLE single_mutex = CreateMutexW(nullptr, TRUE, L"Local\\TTPlayerRebuild_SingleInstance");
  if (single_mutex && GetLastError() == ERROR_ALREADY_EXISTS)
  {
    HWND existing = FindWindowW(L"TTPlayerRebuildSkinWindow", L"千千静听");
    if (!existing)
      existing = FindWindowW(L"TTPlayerRebuildSkinWindow", nullptr);
    if (existing)
    {
      if (!startup_files.empty())
      {
        std::wstring joined;
        for (size_t i = 0; i < startup_files.size(); ++i)
        {
          if (i > 0)
            joined.push_back(L'\n');
          joined += startup_files[i].wstring();
        }
        COPYDATASTRUCT cds{};
        cds.dwData = 0x54545031;
        cds.cbData = static_cast<DWORD>((joined.size() + 1) * sizeof(wchar_t));
        cds.lpData = const_cast<wchar_t*>(joined.c_str());
        SendMessageW(existing, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&cds));
      }
      if (IsIconic(existing))
        ShowWindow(existing, SW_RESTORE);
      ShowWindow(existing, SW_SHOW);
      BringWindowToTop(existing);
      SetForegroundWindow(existing);
    }
    CloseHandle(single_mutex);
    return 0;
  }

  tt::core::Logger::global().reloadEnv();
  tt::win::enablePerMonitorV2Dpi();
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  tt::win::initWic();

  int exit_code = 0;
  {
    tt::app::PlayerApp app;
    exit_code = app.run(instance, startup_files);
  }

  tt::win::shutdownWic();
  CoUninitialize();
  if (single_mutex)
    CloseHandle(single_mutex);
  return exit_code;
}
