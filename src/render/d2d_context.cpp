#include "render/d2d_context.hpp"

#include <algorithm>

namespace tt::render {

bool GraphicsContext::initialize() {
  if (d2d_device && dwrite_factory)
    return true;
  return createDeviceResources();
}

void GraphicsContext::shutdown() {
  dwrite_factory.Reset();
  d2d_device.Reset();
  d2d_factory.Reset();
  dxgi_factory.Reset();
  d3d_context.Reset();
  d3d_device.Reset();
}

void GraphicsContext::trim() {
  if (d3d_context) {
    d3d_context->ClearState();
    d3d_context->Flush();
  }
  if (d3d_device) {
    tt::win::ComPtr<IDXGIDevice3> dxgi_dev3;
    if (SUCCEEDED(d3d_device.As(&dxgi_dev3)) && dxgi_dev3)
      dxgi_dev3->Trim();
  }
}

bool GraphicsContext::createDeviceResources() {
  UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
#ifdef _DEBUG
  flags |= D3D11_CREATE_DEVICE_DEBUG;
#endif

  D3D_FEATURE_LEVEL const levels[] = {
    D3D_FEATURE_LEVEL_11_1,
    D3D_FEATURE_LEVEL_11_0
  };
  D3D_FEATURE_LEVEL achieved = D3D_FEATURE_LEVEL_11_0;

  HRESULT hr = D3D11CreateDevice(
      nullptr,
      D3D_DRIVER_TYPE_HARDWARE,
      nullptr,
      flags,
      levels,
      2,
      D3D11_SDK_VERSION,
      &d3d_device,
      &achieved,
      &d3d_context);

#ifdef _DEBUG
  if (FAILED(hr)) {
    flags &= ~D3D11_CREATE_DEVICE_DEBUG;
    hr = D3D11CreateDevice(
        nullptr,
        D3D_DRIVER_TYPE_HARDWARE,
        nullptr,
        flags,
        levels,
        2,
        D3D11_SDK_VERSION,
        &d3d_device,
        &achieved,
        &d3d_context);
  }
#endif

  if (FAILED(hr)) {
    hr = D3D11CreateDevice(
        nullptr,
        D3D_DRIVER_TYPE_WARP,
        nullptr,
        D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        levels,
        2,
        D3D11_SDK_VERSION,
        &d3d_device,
        &achieved,
        &d3d_context);
  }
  if (FAILED(hr))
    return false;

  tt::win::ComPtr<IDXGIDevice1> dxgi_device;
  hr = d3d_device.As(&dxgi_device);
  if (FAILED(hr))
    return false;

  tt::win::ComPtr<IDXGIAdapter> adapter;
  hr = dxgi_device->GetAdapter(&adapter);
  if (FAILED(hr))
    return false;

  hr = adapter->GetParent(IID_PPV_ARGS(&dxgi_factory));
  if (FAILED(hr))
    return false;

  D2D1_FACTORY_OPTIONS const fopts{};
  hr = D2D1CreateFactory(
      D2D1_FACTORY_TYPE_SINGLE_THREADED,
      __uuidof(ID2D1Factory2),
      &fopts,
      &d2d_factory);
  if (FAILED(hr))
    return false;

  hr = d2d_factory->CreateDevice(dxgi_device.Get(), &d2d_device);
  if (FAILED(hr))
    return false;

  hr = DWriteCreateFactory(
      DWRITE_FACTORY_TYPE_SHARED,
      __uuidof(IDWriteFactory3),
      &dwrite_factory);
  return SUCCEEDED(hr);
}

ID3D11Device* GraphicsContext::d3dDevice() const {
  return d3d_device.Get();
}

ID3D11DeviceContext* GraphicsContext::d3dContext() const {
  return d3d_context.Get();
}

IDXGIFactory4* GraphicsContext::dxgiFactory() const {
  return dxgi_factory.Get();
}

ID2D1Factory2* GraphicsContext::d2dFactory() const {
  return d2d_factory.Get();
}

ID2D1Device1* GraphicsContext::d2dDevice() const {
  return d2d_device.Get();
}

IDWriteFactory3* GraphicsContext::dwriteFactory() const {
  return dwrite_factory.Get();
}

bool SwapChainTarget::create(GraphicsContext& ctx, HWND hwnd_in, int width_in, int height_in) {
  reset();
  if (!hwnd_in || width_in <= 0 || height_in <= 0 || !ctx.d2dDevice() || !ctx.dxgiFactory())
    return false;

  hwnd = hwnd_in;
  target_width = width_in;
  target_height = height_in;

  HRESULT hr = ctx.d2dDevice()->CreateDeviceContext(
      D2D1_DEVICE_CONTEXT_OPTIONS_NONE,
      &d2d_context);
  if (FAILED(hr))
    return false;

  d2d_context->SetDpi(96.0f, 96.0f);

  DXGI_SWAP_CHAIN_DESC1 desc{};
  desc.Width = static_cast<UINT>(width_in);
  desc.Height = static_cast<UINT>(height_in);
  desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
  desc.SampleDesc.Count = 1;
  desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
  desc.BufferCount = 2;
  desc.Scaling = DXGI_SCALING_NONE;
  desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
  desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;

  hr = ctx.dxgiFactory()->CreateSwapChainForHwnd(
      ctx.d3dDevice(),
      hwnd_in,
      &desc,
      nullptr,
      nullptr,
      &swap_chain);
  if (FAILED(hr)) {
    reset();
    return false;
  }

  return createBackBufferBitmap(ctx);
}

bool SwapChainTarget::createBackBufferBitmap(GraphicsContext& ctx) {
  (void)ctx;
  target_bitmap.Reset();
  if (!swap_chain || !d2d_context)
    return false;

  tt::win::ComPtr<IDXGISurface> surface;
  HRESULT hr = swap_chain->GetBuffer(0, IID_PPV_ARGS(&surface));
  if (FAILED(hr))
    return false;

  D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(
      D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
      D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE),
      96.0f,
      96.0f);

  hr = d2d_context->CreateBitmapFromDxgiSurface(surface.Get(), &props, &target_bitmap);
  if (FAILED(hr))
    return false;

  d2d_context->SetTarget(target_bitmap.Get());
  return true;
}

bool SwapChainTarget::resize(GraphicsContext& ctx, int width_in, int height_in) {
  if (width_in <= 0 || height_in <= 0)
    return true;
  if (!swap_chain)
    return create(ctx, hwnd, width_in, height_in);
  if (width_in == target_width && height_in == target_height)
    return true;

  d2d_context->SetTarget(nullptr);
  target_bitmap.Reset();

  HRESULT const hr = swap_chain->ResizeBuffers(
      0,
      static_cast<UINT>(width_in),
      static_cast<UINT>(height_in),
      DXGI_FORMAT_UNKNOWN,
      0);
  if (FAILED(hr)) {
    reset();
    return false;
  }

  target_width = width_in;
  target_height = height_in;
  return createBackBufferBitmap(ctx);
}

void SwapChainTarget::reset() {
  if (d2d_context)
    d2d_context->SetTarget(nullptr);
  target_bitmap.Reset();
  swap_chain.Reset();
  d2d_context.Reset();
  target_width = 0;
  target_height = 0;
}

ID2D1DeviceContext* SwapChainTarget::beginDraw() {
  if (!d2d_context || !target_bitmap)
    return nullptr;
  d2d_context->BeginDraw();
  return d2d_context.Get();
}

bool SwapChainTarget::endDraw() {
  if (!d2d_context || !swap_chain)
    return false;
  HRESULT const hr = d2d_context->EndDraw();
  if (hr == D2DERR_RECREATE_TARGET) {
    reset();
    return false;
  }
  if (FAILED(hr))
    return false;

  HRESULT const phr = swap_chain->Present(1, 0);
  if (phr == DXGI_ERROR_DEVICE_REMOVED || phr == DXGI_ERROR_DEVICE_RESET) {
    reset();
    return false;
  }
  return SUCCEEDED(phr);
}

int SwapChainTarget::width() const {
  return target_width;
}

int SwapChainTarget::height() const {
  return target_height;
}

LayeredDibTarget::~LayeredDibTarget() {
  reset();
}

bool LayeredDibTarget::ensureSize(GraphicsContext& ctx, int width_in, int height_in) {
  if (width_in <= 0 || height_in <= 0 || !ctx.d2dFactory())
    return false;
  if (width_in == target_width && height_in == target_height && dc_target && mem_dc && dib_bitmap)
    return true;

  // Release old DIB and memory DC, but keep dc_target alive so bitmaps bound to it stay valid.
  if (mem_dc) {
    if (old_bitmap) {
      SelectObject(mem_dc, old_bitmap);
      old_bitmap = nullptr;
    }
    DeleteDC(mem_dc);
    mem_dc = nullptr;
  }
  if (dib_bitmap) {
    DeleteObject(dib_bitmap);
    dib_bitmap = nullptr;
  }
  dib_bits = nullptr;

  HDC const screen_dc = GetDC(nullptr);
  mem_dc = CreateCompatibleDC(screen_dc);
  ReleaseDC(nullptr, screen_dc);
  if (!mem_dc) {
    reset();
    return false;
  }

  BITMAPINFO bmi{};
  bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bmi.bmiHeader.biWidth = width_in;
  bmi.bmiHeader.biHeight = -height_in;
  bmi.bmiHeader.biPlanes = 1;
  bmi.bmiHeader.biBitCount = 32;
  bmi.bmiHeader.biCompression = BI_RGB;

  dib_bitmap = CreateDIBSection(mem_dc, &bmi, DIB_RGB_COLORS, &dib_bits, nullptr, 0);
  if (!dib_bitmap) {
    reset();
    return false;
  }
  old_bitmap = SelectObject(mem_dc, dib_bitmap);

  if (!dc_target) {
    D2D1_RENDER_TARGET_PROPERTIES const props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f,
        96.0f);

    HRESULT const hr = ctx.d2dFactory()->CreateDCRenderTarget(&props, &dc_target);
    if (FAILED(hr)) {
      reset();
      return false;
    }
  }

  RECT const bind_rect{0, 0, width_in, height_in};
  HRESULT const hr = dc_target->BindDC(mem_dc, &bind_rect);
  if (FAILED(hr)) {
    reset();
    return false;
  }

  target_width = width_in;
  target_height = height_in;
  return true;
}

void LayeredDibTarget::reset() {
  dc_target.Reset();
  if (mem_dc) {
    if (old_bitmap) {
      SelectObject(mem_dc, old_bitmap);
      old_bitmap = nullptr;
    }
    DeleteDC(mem_dc);
    mem_dc = nullptr;
  }
  if (dib_bitmap) {
    DeleteObject(dib_bitmap);
    dib_bitmap = nullptr;
  }
  dib_bits = nullptr;
  target_width = 0;
  target_height = 0;
}

ID2D1DCRenderTarget* LayeredDibTarget::beginDraw() {
  if (!dc_target)
    return nullptr;
  dc_target->BeginDraw();
  return dc_target.Get();
}

bool LayeredDibTarget::endDrawAndPresent(HWND hwnd_in, POINT const* dst_pos, BYTE alpha) {
  if (!dc_target || !mem_dc || !hwnd_in)
    return false;
  HRESULT const hr = dc_target->EndDraw();
  if (FAILED(hr))
    return false;

  POINT pt_src{0, 0};
  SIZE sz{target_width, target_height};
  BLENDFUNCTION bf{};
  bf.BlendOp = AC_SRC_OVER;
  bf.BlendFlags = 0;
  bf.SourceConstantAlpha = alpha;
  bf.AlphaFormat = AC_SRC_ALPHA;

  return UpdateLayeredWindow(hwnd_in, nullptr, const_cast<POINT*>(dst_pos), &sz, mem_dc, &pt_src, 0, &bf, ULW_ALPHA) != FALSE;
}

int LayeredDibTarget::width() const {
  return target_width;
}

int LayeredDibTarget::height() const {
  return target_height;
}

std::uint8_t const* LayeredDibTarget::bits() const {
  return static_cast<std::uint8_t const*>(dib_bits);
}

} // namespace tt::render
