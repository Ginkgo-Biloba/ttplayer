#pragma once

#include "visual/dream_hd.hpp"
#include "visual/visual_types.hpp"
#include "win/com_ptr.hpp"

#include <d2d1_1.h>
#include <d3d11.h>

#include <memory>
#include <vector>

namespace tt::visual {

class StarfieldRenderer {
public:
  bool initialize(ID3D11Device* d3d_dev, ID3D11DeviceContext* d3d_ctx);
  void shutdown();
  void releaseTargets();
  bool hasTargets() const { return out_tex != nullptr && tex_w > 0 && tex_h > 0; }
  int renderWidth() const { return tex_w; }
  int renderHeight() const { return tex_h; }

  void setMaxLogicalPixels(int max_pixels);
  int maxLogicalPixels() const { return max_logical_pixels; }
  dream::LogicalSize logicalSize() const { return {logical_w, logical_h}; }

  // waveform_interleaved: 512 stereo pairs (1024 floats, L/R interleaved).
  void updateAndRender(
      int width_px,
      int height_px,
      float dt_sec,
      bool is_playing,
      bool is_paused,
      std::vector<float> const& spectrum_bins,
      std::vector<float> const& waveform_interleaved);

  // Zero-copy presentation onto an ID2D1DeviceContext (used by FullscreenWindow).
  void drawToDeviceContext(ID2D1DeviceContext* dc, D2D1_RECT_F const& dst_rect);

  // Staging readback presentation onto any ID2D1RenderTarget (used by layered SkinHost).
  void drawToRenderTarget(ID2D1RenderTarget* rt, D2D1_RECT_F const& dst_rect);

private:
  bool ensureShaders();
  bool ensureSineTable();
  bool ensureTargets(int width_px, int height_px);
  bool ensureStrokeBuffer(size_t stroke_count);
  void releaseOutputBitmaps();

  struct alignas(16) StrokeDimsCB {
    float logic_w = 1.0f;
    float logic_h = 1.0f;
    float render_w = 1.0f;
    float render_h = 1.0f;
  };
  static_assert(sizeof(StrokeDimsCB) == 16);

  ID3D11Device* device = nullptr;
  ID3D11DeviceContext* context = nullptr;

  int max_logical_pixels = dream::kDefaultMaxLogicalPixels;
  int logical_w = 0;
  int logical_h = 0;
  int tex_w = 0;
  int tex_h = 0;

  std::unique_ptr<dream::DreamHDControl> core;
  std::vector<float> pcm_scratch;

  // Shaders & fixed pipeline states
  tt::win::ComPtr<ID3D11VertexShader> stroke_vs;
  tt::win::ComPtr<ID3D11PixelShader> stroke_ps;
  tt::win::ComPtr<ID3D11VertexShader> fullscreen_vs;
  tt::win::ComPtr<ID3D11PixelShader> build_map_ps;
  tt::win::ComPtr<ID3D11PixelShader> warp_hd_ps;

  tt::win::ComPtr<ID3D11Buffer> params_cb;
  tt::win::ComPtr<ID3D11Buffer> stroke_dims_cb;
  tt::win::ComPtr<ID3D11BlendState> additive_blend;
  tt::win::ComPtr<ID3D11BlendState> opaque_blend;
  tt::win::ComPtr<ID3D11RasterizerState> raster_state;
  tt::win::ComPtr<ID3D11SamplerState> linear_clamp_sampler;
  tt::win::ComPtr<ID3D11SamplerState> linear_border_sampler;

  // Static sine lookup table (65536 ints)
  tt::win::ComPtr<ID3D11Buffer> sine_buf;
  tt::win::ComPtr<ID3D11ShaderResourceView> sine_srv;

  // Dynamic stroke structured buffer
  size_t stroke_capacity = 0;
  tt::win::ComPtr<ID3D11Buffer> stroke_buf;
  tt::win::ComPtr<ID3D11ShaderResourceView> stroke_srv;

  // Logical-resolution displacement map ping-pong (RGBA16F)
  tt::win::ComPtr<ID3D11Texture2D> maps_tex[2];
  tt::win::ComPtr<ID3D11RenderTargetView> maps_rtv[2];
  tt::win::ComPtr<ID3D11ShaderResourceView> maps_srv[2];
  int maps_cur = 0;

  // Render-resolution light layer (RGBA8)
  tt::win::ComPtr<ID3D11Texture2D> lights_tex;
  tt::win::ComPtr<ID3D11RenderTargetView> lights_rtv;
  tt::win::ComPtr<ID3D11ShaderResourceView> lights_srv;

  // Render-resolution feedback history ping-pong (RGBA16F)
  tt::win::ComPtr<ID3D11Texture2D> hist_tex[2];
  tt::win::ComPtr<ID3D11RenderTargetView> hist_rtv[2];
  tt::win::ComPtr<ID3D11ShaderResourceView> hist_srv[2];
  int hist_cur = 0;

  // Render-resolution BGRA8 presentation output + staging readback
  tt::win::ComPtr<ID3D11Texture2D> out_tex;
  tt::win::ComPtr<ID3D11RenderTargetView> out_rtv;
  tt::win::ComPtr<ID3D11Texture2D> staging_tex;

  ID2D1DeviceContext* cached_dc = nullptr;
  tt::win::ComPtr<ID2D1Bitmap1> d2d_out_bmp;

  ID2D1RenderTarget* cached_rt = nullptr;
  tt::win::ComPtr<ID2D1Bitmap> d2d_cpu_bmp;
  int cpu_bmp_w = 0;
  int cpu_bmp_h = 0;

  bool has_frame = false;
};

} // namespace tt::visual
