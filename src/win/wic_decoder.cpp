#include "win/wic_decoder.hpp"
#include "win/com_ptr.hpp"

#include <windows.h>
#include <wincodec.h>

#include <cstring>

namespace tt::win {

namespace detail {

static ComPtr<IWICImagingFactory> g_wic_factory;

static bool isAlphaPixelFormat(WICPixelFormatGUID const& fmt) {
  return IsEqualGUID(fmt, GUID_WICPixelFormat32bppBGRA) ||
         IsEqualGUID(fmt, GUID_WICPixelFormat32bppPBGRA) ||
         IsEqualGUID(fmt, GUID_WICPixelFormat32bppRGBA) ||
         IsEqualGUID(fmt, GUID_WICPixelFormat32bppPRGBA) ||
         IsEqualGUID(fmt, GUID_WICPixelFormat64bppRGBA) ||
         IsEqualGUID(fmt, GUID_WICPixelFormat64bppPRGBA);
}

} // namespace detail

bool initWic() {
  if (detail::g_wic_factory)
    return true;
  HRESULT const hr = CoCreateInstance(
      CLSID_WICImagingFactory2,
      nullptr,
      CLSCTX_INPROC_SERVER,
      IID_PPV_ARGS(&detail::g_wic_factory));
  return SUCCEEDED(hr);
}

void shutdownWic() {
  detail::g_wic_factory.Reset();
}

bool decodeImageFromMemory(
    std::vector<std::uint8_t> const& bytes,
    std::uint32_t transparent_color,
    bool apply_color_key,
    DecodedBitmap& out_bitmap) {
  out_bitmap = {};
  if (bytes.empty())
    return false;
  if (!detail::g_wic_factory && !initWic())
    return false;

  ComPtr<IWICStream> stream;
  HRESULT hr = detail::g_wic_factory->CreateStream(&stream);
  if (FAILED(hr))
    return false;

  hr = stream->InitializeFromMemory(
      const_cast<BYTE*>(reinterpret_cast<BYTE const*>(bytes.data())),
      static_cast<DWORD>(bytes.size()));
  if (FAILED(hr))
    return false;

  ComPtr<IWICBitmapDecoder> decoder;
  hr = detail::g_wic_factory->CreateDecoderFromStream(
      stream.Get(),
      nullptr,
      WICDecodeMetadataCacheOnDemand,
      &decoder);
  if (FAILED(hr))
    return false;

  GUID container_guid{};
  decoder->GetContainerFormat(&container_guid);
  bool const is_bmp = IsEqualGUID(container_guid, GUID_ContainerFormatBmp) != FALSE;

  ComPtr<IWICBitmapFrameDecode> frame;
  hr = decoder->GetFrame(0, &frame);
  if (FAILED(hr))
    return false;

  UINT w = 0;
  UINT h = 0;
  hr = frame->GetSize(&w, &h);
  if (FAILED(hr) || w == 0 || h == 0 || w > 8192 || h > 8192)
    return false;

  WICPixelFormatGUID src_fmt{};
  frame->GetPixelFormat(&src_fmt);
  bool const native_alpha = detail::isAlphaPixelFormat(src_fmt) && !is_bmp;

  ComPtr<IWICFormatConverter> converter;
  hr = detail::g_wic_factory->CreateFormatConverter(&converter);
  if (FAILED(hr))
    return false;

  hr = converter->Initialize(
      frame.Get(),
      GUID_WICPixelFormat32bppPBGRA,
      WICBitmapDitherTypeNone,
      nullptr,
      0.0,
      WICBitmapPaletteTypeCustom);
  if (FAILED(hr))
    return false;

  int const stride = static_cast<int>(w) * 4;
  std::vector<std::uint8_t> pixels(static_cast<size_t>(stride) * h);
  hr = converter->CopyPixels(nullptr, static_cast<UINT>(stride), static_cast<UINT>(pixels.size()), pixels.data());
  if (FAILED(hr))
    return false;

  if (apply_color_key && !native_alpha) {
    std::uint8_t const key_r = static_cast<std::uint8_t>((transparent_color >> 16) & 0xFFU);
    std::uint8_t const key_g = static_cast<std::uint8_t>((transparent_color >> 8) & 0xFFU);
    std::uint8_t const key_b = static_cast<std::uint8_t>(transparent_color & 0xFFU);

    size_t const pixel_count = static_cast<size_t>(w) * h;
    for (size_t i = 0; i < pixel_count; ++i) {
      std::uint8_t* px = pixels.data() + i * 4;
      if (px[0] == key_b && px[1] == key_g && px[2] == key_r) {
        px[0] = 0;
        px[1] = 0;
        px[2] = 0;
        px[3] = 0;
      }
    }
  }

  out_bitmap.width = static_cast<int>(w);
  out_bitmap.height = static_cast<int>(h);
  out_bitmap.stride = stride;
  out_bitmap.has_alpha = native_alpha || apply_color_key;
  out_bitmap.pixels = std::move(pixels);
  return true;
}

bool savePbgraToPng(
    std::filesystem::path const& path,
    int width,
    int height,
    int stride,
    std::uint8_t const* pixels) {
  if (width <= 0 || height <= 0 || !pixels)
    return false;
  if (!detail::g_wic_factory && !initWic())
    return false;

  ComPtr<IWICStream> stream;
  HRESULT hr = detail::g_wic_factory->CreateStream(&stream);
  if (FAILED(hr))
    return false;

  hr = stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE);
  if (FAILED(hr))
    return false;

  ComPtr<IWICBitmapEncoder> encoder;
  hr = detail::g_wic_factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder);
  if (FAILED(hr))
    return false;

  hr = encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache);
  if (FAILED(hr))
    return false;

  ComPtr<IWICBitmapFrameEncode> frame;
  hr = encoder->CreateNewFrame(&frame, nullptr);
  if (FAILED(hr))
    return false;

  hr = frame->Initialize(nullptr);
  if (FAILED(hr))
    return false;

  hr = frame->SetSize(static_cast<UINT>(width), static_cast<UINT>(height));
  if (FAILED(hr))
    return false;

  WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppPBGRA;
  hr = frame->SetPixelFormat(&fmt);
  if (FAILED(hr))
    return false;

  hr = frame->WritePixels(
      static_cast<UINT>(height),
      static_cast<UINT>(stride),
      static_cast<UINT>(stride * height),
      const_cast<BYTE*>(reinterpret_cast<BYTE const*>(pixels)));
  if (FAILED(hr))
    return false;

  hr = frame->Commit();
  if (FAILED(hr))
    return false;

  hr = encoder->Commit();
  return SUCCEEDED(hr);
}

} // namespace tt::win
