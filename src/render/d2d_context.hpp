#pragma once

#include "win/com_ptr.hpp"

#include <d2d1_3.h>
#include <d3d11_1.h>
#include <dwrite_3.h>
#include <dxgi1_4.h>
#include <windows.h>

#include <cstdint>

namespace tt::render {

class GraphicsContext {
public:
  bool initialize();
  void shutdown();
  void trim();

  ID3D11Device* d3dDevice() const;
  ID3D11DeviceContext* d3dContext() const;
  IDXGIFactory4* dxgiFactory() const;
  ID2D1Factory2* d2dFactory() const;
  ID2D1Device1* d2dDevice() const;
  IDWriteFactory3* dwriteFactory() const;

private:
  bool createDeviceResources();

  tt::win::ComPtr<ID3D11Device> d3d_device;
  tt::win::ComPtr<ID3D11DeviceContext> d3d_context;
  tt::win::ComPtr<IDXGIFactory4> dxgi_factory;
  tt::win::ComPtr<ID2D1Factory2> d2d_factory;
  tt::win::ComPtr<ID2D1Device1> d2d_device;
  tt::win::ComPtr<IDWriteFactory3> dwrite_factory;
};

class SwapChainTarget {
public:
  bool create(GraphicsContext& ctx, HWND hwnd, int width, int height);
  bool resize(GraphicsContext& ctx, int width, int height);
  void reset();

  ID2D1DeviceContext* beginDraw();
  bool endDraw();

  int width() const;
  int height() const;

private:
  bool createBackBufferBitmap(GraphicsContext& ctx);

  HWND hwnd = nullptr;
  int target_width = 0;
  int target_height = 0;
  tt::win::ComPtr<IDXGISwapChain1> swap_chain;
  tt::win::ComPtr<ID2D1DeviceContext> d2d_context;
  tt::win::ComPtr<ID2D1Bitmap1> target_bitmap;
};

class LayeredDibTarget {
public:
  ~LayeredDibTarget();

  bool ensureSize(GraphicsContext& ctx, int width, int height);
  void reset();

  ID2D1DCRenderTarget* beginDraw();
  bool endDrawAndPresent(HWND hwnd, POINT const* dst_pos, BYTE alpha = 255);

  int width() const;
  int height() const;
  std::uint8_t const* bits() const;

private:
  int target_width = 0;
  int target_height = 0;
  HDC mem_dc = nullptr;
  HBITMAP dib_bitmap = nullptr;
  HGDIOBJ old_bitmap = nullptr;
  void* dib_bits = nullptr;
  tt::win::ComPtr<ID2D1DCRenderTarget> dc_target;
};

} // namespace tt::render
