#include "render/d2d_context.hpp"
#include "render/svg_renderer.hpp"
#include "win/wic_decoder.hpp"

#include <objbase.h>
#include <windows.h>

#include <cstdlib>
#include <filesystem>

int wmain(int argc, wchar_t** argv) {
  if (argc < 4)
    return 2;

  std::filesystem::path const svg_path = argv[1];
  std::filesystem::path const png_path = argv[2];
  int const size_px = std::wcstol(argv[3], nullptr, 10);
  if (size_px <= 0 || size_px > 2048)
    return 2;

  if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE)))
    return 3;

  if (!tt::win::initWic()) {
    CoUninitialize();
    return 3;
  }

  tt::render::GraphicsContext gfx;
  if (!gfx.initialize()) {
    tt::win::shutdownWic();
    CoUninitialize();
    return 4;
  }

  bool const ok = tt::render::SvgRenderer::renderSvgFileToPng(gfx, svg_path, png_path, size_px, size_px);

  gfx.shutdown();
  tt::win::shutdownWic();
  CoUninitialize();
  return ok ? 0 : 1;
}
