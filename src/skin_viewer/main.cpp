#include "core/logger.hpp"
#include "core/text.hpp"
#include "skin/skin_model.hpp"
#include "skin_viewer/viewer_app.hpp"
#include "win/dpi.hpp"

#include <commctrl.h>
#include <objbase.h>
#include <shellapi.h>
#include <windows.h>

#include <cstdlib>
#include <fstream>
#include <string>

namespace tt::viewer {

struct LaunchOptions {
  std::wstring skin_path;
  std::wstring dump_xml_path;
  std::wstring screenshot_dir;
  float scale = 0.0f;
  int smoke_swap = 0;
  bool headless = false;
  bool valid = true;
};

static LaunchOptions parseCommandLine(int argc, wchar_t** argv) {
  LaunchOptions opts;
  for (int i = 1; i < argc; ++i) {
    std::wstring const arg = argv[i];
    if (arg == L"--headless") {
      opts.headless = true;
    } else if (arg == L"--skin") {
      if (i + 1 >= argc) {
        opts.valid = false;
        return opts;
      }
      opts.skin_path = argv[++i];
    } else if (arg == L"--dump-xml") {
      if (i + 1 >= argc) {
        opts.valid = false;
        return opts;
      }
      opts.dump_xml_path = argv[++i];
    } else if (arg == L"--screenshot") {
      if (i + 1 >= argc) {
        opts.valid = false;
        return opts;
      }
      opts.screenshot_dir = argv[++i];
    } else if (arg == L"--scale") {
      if (i + 1 >= argc) {
        opts.valid = false;
        return opts;
      }
      wchar_t* end = nullptr;
      float const parsed = std::wcstof(argv[++i], &end);
      if (!end || *end != L'\0' || parsed <= 0.0f) {
        opts.valid = false;
        return opts;
      }
      opts.scale = parsed;
    } else if (arg == L"--smoke-swap") {
      if (i + 1 >= argc) {
        opts.valid = false;
        return opts;
      }
      opts.smoke_swap = std::wcstol(argv[++i], nullptr, 10);
      if (opts.smoke_swap <= 0) {
        opts.valid = false;
        return opts;
      }
    } else {
      opts.valid = false;
      return opts;
    }
  }
  return opts;
}

static bool writeUtf8File(std::filesystem::path const& path, std::wstring_view content) {
  std::ofstream file(path, std::ios::binary | std::ios::trunc);
  if (!file)
    return false;
  std::string const utf8 = tt::core::wideToUtf8(content);
  file.write(utf8.data(), static_cast<std::streamsize>(utf8.size()));
  return !file.fail();
}

} // namespace tt::viewer

int WINAPI wWinMain(HINSTANCE instance_in, HINSTANCE prev_in, PWSTR cmd_line_in, int show_cmd_in) {
  (void)prev_in;
  (void)cmd_line_in;
  (void)show_cmd_in;

  int argc = 0;
  wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  tt::viewer::LaunchOptions const opts = argv ? tt::viewer::parseCommandLine(argc, argv) : tt::viewer::LaunchOptions{};
  if (argv)
    LocalFree(argv);

  if (!opts.valid) {
    TT_LOG_ERROR(L"Invalid command line arguments");
    return 2;
  }

  if (opts.headless) {
    if (!opts.skin_path.empty()) {
      tt::skin::SkinModel const model = tt::skin::SkinLoader::loadFromPath(opts.skin_path);
      if (!model.valid || model.hasErrors()) {
        if (!opts.dump_xml_path.empty())
          tt::viewer::writeUtf8File(opts.dump_xml_path, tt::skin::SkinLoader::dumpLayoutXml(model));
        return 3;
      }
      if (!opts.dump_xml_path.empty())
        tt::viewer::writeUtf8File(opts.dump_xml_path, tt::skin::SkinLoader::dumpLayoutXml(model));
    }
    return 0;
  }

  tt::win::enablePerMonitorV2Dpi();
  TT_LOG_INFO(L"SkinViewer starting");

  if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))) {
    ::tt::core::Logger::global().shutdown();
    return 4;
  }

  INITCOMMONCONTROLSEX icc{};
  icc.dwSize = sizeof(icc);
  icc.dwICC = ICC_TAB_CLASSES | ICC_STANDARD_CLASSES;
  InitCommonControlsEx(&icc);

  tt::viewer::ViewerApp app;
  if (!app.initialize(instance_in, opts.skin_path, opts.scale)) {
    app.shutdown();
    CoUninitialize();
    ::tt::core::Logger::global().shutdown();
    return 4;
  }

  int exit_code = 0;
  if (opts.smoke_swap > 0)
    exit_code = app.runSwapStressTest(opts.smoke_swap) ? 0 : 4;
  else if (!opts.screenshot_dir.empty())
    exit_code = app.saveAllScreenshots(opts.screenshot_dir) ? 0 : 4;
  else
    exit_code = app.run();

  app.shutdown();
  CoUninitialize();
  TT_LOG_INFO(L"SkinViewer exiting with code %d", exit_code);
  ::tt::core::Logger::global().shutdown();
  return exit_code;
}
