#pragma once

#include "render/d2d_context.hpp"
#include "win/com_ptr.hpp"

#include <d2d1_3.h>

#include <cstdint>
#include <filesystem>
#include <string_view>
#include <vector>

namespace tt::render {

class SvgRenderer {
public:
  static bool renderSvgBytesToPbgra(
      GraphicsContext& ctx,
      std::uint8_t const* svg_bytes,
      size_t svg_size,
      int width_px,
      int height_px,
      std::vector<std::uint8_t>& out_pixels);

  static bool renderSvgFileToPng(
      GraphicsContext& ctx,
      std::filesystem::path const& svg_path,
      std::filesystem::path const& png_path,
      int width_px,
      int height_px);
};

} // namespace tt::render
