#include "render/svg_renderer.hpp"
#include "win/wic_decoder.hpp"

#include <shlwapi.h>
#include <wincodec.h>

#include <fstream>

namespace tt::render {

bool SvgRenderer::renderSvgBytesToPbgra(
    GraphicsContext& ctx,
    std::uint8_t const* svg_bytes,
    size_t svg_size,
    int width_px,
    int height_px,
    std::vector<std::uint8_t>& out_pixels) {
  out_pixels.clear();
  if (!svg_bytes || svg_size == 0 || width_px <= 0 || height_px <= 0 || !ctx.d2dDevice())
    return false;

  tt::win::ComPtr<ID2D1DeviceContext> dc;
  HRESULT hr = ctx.d2dDevice()->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &dc);
  if (FAILED(hr))
    return false;

  tt::win::ComPtr<ID2D1DeviceContext5> dc5;
  hr = dc.As(&dc5);
  if (FAILED(hr))
    return false;

  dc5->SetDpi(96.0f, 96.0f);

  // Create target GPU bitmap
  D2D1_BITMAP_PROPERTIES1 target_props = D2D1::BitmapProperties1(
      D2D1_BITMAP_OPTIONS_TARGET,
      D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
      96.0f,
      96.0f);

  tt::win::ComPtr<ID2D1Bitmap1> target_bmp;
  hr = dc5->CreateBitmap(
      D2D1::SizeU(static_cast<UINT32>(width_px), static_cast<UINT32>(height_px)),
      nullptr,
      0,
      &target_props,
      &target_bmp);
  if (FAILED(hr))
    return false;

  // Create CPU-readable staging bitmap
  D2D1_BITMAP_PROPERTIES1 read_props = D2D1::BitmapProperties1(
      D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
      D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
      96.0f,
      96.0f);

  tt::win::ComPtr<ID2D1Bitmap1> read_bmp;
  hr = dc5->CreateBitmap(
      D2D1::SizeU(static_cast<UINT32>(width_px), static_cast<UINT32>(height_px)),
      nullptr,
      0,
      &read_props,
      &read_bmp);
  if (FAILED(hr))
    return false;

  tt::win::ComPtr<IStream> stream;
  stream.Attach(SHCreateMemStream(svg_bytes, static_cast<UINT>(svg_size)));
  if (!stream)
    return false;

  tt::win::ComPtr<ID2D1SvgDocument> svg_doc;
  hr = dc5->CreateSvgDocument(
      stream.Get(),
      D2D1::SizeF(static_cast<float>(width_px), static_cast<float>(height_px)),
      &svg_doc);
  if (FAILED(hr) || !svg_doc)
    return false;

  dc5->SetTarget(target_bmp.Get());
  dc5->BeginDraw();
  dc5->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
  dc5->DrawSvgDocument(svg_doc.Get());
  hr = dc5->EndDraw();
  dc5->SetTarget(nullptr);
  if (FAILED(hr))
    return false;

  hr = read_bmp->CopyFromBitmap(nullptr, target_bmp.Get(), nullptr);
  if (FAILED(hr))
    return false;

  D2D1_MAPPED_RECT mapped{};
  hr = read_bmp->Map(D2D1_MAP_OPTIONS_READ, &mapped);
  if (FAILED(hr))
    return false;

  int const dst_stride = width_px * 4;
  out_pixels.resize(static_cast<size_t>(dst_stride) * height_px);
  for (int y = 0; y < height_px; ++y) {
    std::uint8_t const* src_row = mapped.bits + static_cast<size_t>(y) * mapped.pitch;
    std::uint8_t* dst_row = out_pixels.data() + static_cast<size_t>(y) * dst_stride;
    std::memcpy(dst_row, src_row, static_cast<size_t>(dst_stride));
  }

  read_bmp->Unmap();
  return true;
}

bool SvgRenderer::renderSvgFileToPng(
    GraphicsContext& ctx,
    std::filesystem::path const& svg_path,
    std::filesystem::path const& png_path,
    int width_px,
    int height_px) {
  std::ifstream file(svg_path, std::ios::binary);
  if (!file)
    return false;
  std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  if (bytes.empty())
    return false;

  std::vector<std::uint8_t> pixels;
  if (!renderSvgBytesToPbgra(ctx, bytes.data(), bytes.size(), width_px, height_px, pixels))
    return false;

  return tt::win::savePbgraToPng(png_path, width_px, height_px, width_px * 4, pixels.data());
}

} // namespace tt::render
