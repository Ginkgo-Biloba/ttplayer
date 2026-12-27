#pragma once

#include "win/com_ptr.hpp"

#include <d2d1_1.h>
#include <d3d11.h>

#include <vector>

namespace tt::visual {

class StarfieldRenderer {
public:
  bool initialize(ID3D11Device* d3d_dev, ID3D11DeviceContext* d3d_ctx);
  void shutdown();

  void updateAndRender(
      int width_px,
      int height_px,
      float dt_sec,
      bool is_playing,
      bool is_paused,
      std::vector<float> const& spectrum_bins,
      std::vector<float> const& waveform_samples);

  // Zero-copy presentation onto an ID2D1DeviceContext (used by FullscreenWindow).
  void drawToDeviceContext(ID2D1DeviceContext* dc, D2D1_RECT_F const& dst_rect);

  // Staging readback presentation onto any ID2D1RenderTarget (used by layered SkinHost).
  void drawToRenderTarget(ID2D1RenderTarget* rt, D2D1_RECT_F const& dst_rect);

private:
  bool ensureShaders();
  bool ensureTargets(int width_px, int height_px);
  void releaseTargets();

  struct alignas(16) StarfieldConstants {
    float time_sec = 0.0f;
    float dt_sec = 0.016f;
    float bass = 0.0f;
    float mid = 0.0f;
    float high = 0.0f;
    float pulse = 0.0f;
    float mode_phase = 0.0f;
    float aspect = 1.0f;
    float width = 1.0f;
    float height = 1.0f;
    float active = 0.0f;
    float pad = 0.0f;
  };
  static_assert(sizeof(StarfieldConstants) % 16 == 0, "Constant buffer must be 16-byte aligned");

  ID3D11Device* device = nullptr;
  ID3D11DeviceContext* context = nullptr;

  tt::win::ComPtr<ID3D11VertexShader> vs;
  tt::win::ComPtr<ID3D11PixelShader> ps;
  tt::win::ComPtr<ID3D11Buffer> constant_buf;
  tt::win::ComPtr<ID3D11SamplerState> linear_sampler;
  tt::win::ComPtr<ID3D11RasterizerState> raster_state;
  tt::win::ComPtr<ID3D11Texture1D> wave_tex;
  tt::win::ComPtr<ID3D11ShaderResourceView> wave_srv;

  int tex_w = 0;
  int tex_h = 0;
  tt::win::ComPtr<ID3D11Texture2D> tex_a;
  tt::win::ComPtr<ID3D11Texture2D> tex_b;
  tt::win::ComPtr<ID3D11RenderTargetView> rtv_a;
  tt::win::ComPtr<ID3D11RenderTargetView> rtv_b;
  tt::win::ComPtr<ID3D11ShaderResourceView> srv_a;
  tt::win::ComPtr<ID3D11ShaderResourceView> srv_b;
  tt::win::ComPtr<ID3D11Texture2D> staging_tex;

  ID2D1DeviceContext* cached_dc = nullptr;
  tt::win::ComPtr<ID2D1Bitmap1> d2d_bmp_a;
  tt::win::ComPtr<ID2D1Bitmap1> d2d_bmp_b;

  ID2D1RenderTarget* cached_rt = nullptr;
  tt::win::ComPtr<ID2D1Bitmap> d2d_cpu_bmp;
  int cpu_bmp_w = 0;
  int cpu_bmp_h = 0;

  bool ping_pong = false;
  bool has_frame = false;

  float total_time = 0.0f;
  float smooth_bass = 0.0f;
  float smooth_mid = 0.0f;
  float smooth_high = 0.0f;
  float beat_pulse = 0.0f;
  float mode_timer = 0.0f;
  float mode_phase = 0.0f;
};

} // namespace tt::visual
