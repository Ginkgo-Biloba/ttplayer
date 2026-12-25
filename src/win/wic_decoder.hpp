#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

namespace tt::win {

struct DecodedBitmap {
  int width = 0;
  int height = 0;
  int stride = 0;
  bool has_alpha = false;
  std::vector<std::uint8_t> pixels; // 32bpp PBGRA
};

bool initWic();
void shutdownWic();

// Decodes BMP/PNG/JPEG/GIF/ICO/TIFF from memory to 32bpp PBGRA.
// If apply_color_key is true and source has no native alpha (e.g. BMP),
// pixels matching transparent_color (0xAARRGGBB, RGB compared) become 0x00000000.
bool decodeImageFromMemory(
    std::vector<std::uint8_t> const& bytes,
    std::uint32_t transparent_color,
    bool apply_color_key,
    DecodedBitmap& out_bitmap);

bool savePbgraToPng(
    std::filesystem::path const& path,
    int width,
    int height,
    int stride,
    std::uint8_t const* pixels);

} // namespace tt::win
