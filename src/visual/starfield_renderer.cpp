#include "visual/starfield_renderer.hpp"
#include "core/logger.hpp"

#include <d3dcompiler.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace tt::visual {
namespace detail {

char const* const kStarfieldVsHlsl = R"(
struct VSOut {
  float4 pos : SV_POSITION;
  float2 uv  : TEXCOORD0;
};

VSOut main(uint id : SV_VertexID) {
  VSOut o;
  float2 uv = float2((id << 1) & 2, id & 2);
  o.uv = float2(uv.x, 1.0 - uv.y);
  o.pos = float4(uv * 2.0 - 1.0, 0.0, 1.0);
  return o;
}
)";

char const* const kStarfieldPsHlsl = R"(
cbuffer StarCB : register(b0) {
  float time_sec;
  float dt_sec;
  float bass;
  float mid;
  float high;
  float pulse;
  float mode_phase;
  float aspect;
  float width;
  float height;
  float active;
  float pad;
};

Texture2D<float4> prev_tex : register(t0);
Texture1D<float>  wave_tex : register(t1);
SamplerState      lin_samp : register(s0);

float hash21(float2 p) {
  p = frac(p * float2(123.34, 456.21));
  p += dot(p, p + 45.32);
  return frac(p.x * p.y);
}

float3 palette(float t) {
  float3 a = float3(0.45, 0.50, 0.58);
  float3 b = float3(0.45, 0.42, 0.42);
  float3 c = float3(1.0, 1.0, 1.0);
  float3 d = float3(0.05, 0.33, 0.67);
  return a + b * cos(6.2831853 * (c * t + d));
}

float4 main(float4 pos : SV_POSITION, float2 uv : TEXCOORD0) : SV_TARGET {
  float2 p = (uv - 0.5) * float2(aspect, 1.0);
  float r = length(p);
  float ang = atan2(p.y, p.x);

  // 1) Goom-style multi-mode feedback warp driven by bass & pulse
  float zoom_speed = (0.010 + bass * 0.032 + pulse * 0.028) * (dt_sec * 60.0);
  float rot_speed  = (0.004 + mid * 0.014) * sin(time_sec * 0.35) * (dt_sec * 60.0);

  float m0 = frac(mode_phase * 0.2);
  float2 warp_p = p;
  if (m0 < 0.25) {
    // Mode A: Vertical aurora waterfall + gentle wave pull (like classic Goom top/bottom split)
    float pull = (0.008 + bass * 0.025 + pulse * 0.02) * (dt_sec * 60.0);
    warp_p.y -= sign(p.y + 1e-4) * pull;
    warp_p.x += sin(p.y * 8.0 + time_sec * 2.5) * 0.003 * (dt_sec * 60.0);
    warp_p *= (1.0 - zoom_speed * 0.4);
  } else if (m0 < 0.5) {
    // Mode B: Spiral galaxy zoom + vortex twist
    float swirl = sin(r * 6.0 - time_sec * 1.8) * (0.006 + bass * 0.014) * (dt_sec * 60.0);
    warp_p = p * (1.0 - zoom_speed);
    float ca = cos(rot_speed + swirl);
    float sa = sin(rot_speed + swirl);
    warp_p = float2(warp_p.x * ca - warp_p.y * sa, warp_p.x * sa + warp_p.y * ca);
  } else if (m0 < 0.75) {
    // Mode C: Radial water-ripple expansion
    float ripple = cos(r * 16.0 - time_sec * 4.2) * (0.004 + high * 0.006) * (dt_sec * 60.0);
    warp_p = p * (1.0 - zoom_speed * 0.85) + normalize(p + 1e-4) * ripple;
  } else {
    // Mode D: Kaleidoscopic diagonal shear + zoom
    warp_p = p * (1.0 - zoom_speed);
    warp_p += float2(p.y, -p.x) * (0.008 + mid * 0.015) * sin(time_sec * 0.6) * (dt_sec * 60.0);
  }

  float2 prev_uv = warp_p / float2(aspect, 1.0) + 0.5;
  float3 prev = prev_tex.SampleLevel(lin_samp, prev_uv, 0).rgb;
  // Longer aurora/nebula persistence like classic Goom
  float decay = pow(0.56, dt_sec) * (0.95 + 0.04 * bass);
  float3 col = prev * decay;

  // 2) Dense fine starfield dust (1-2px crisp twinkling stars, not big blobs)
  float star_speed = time_sec * (0.20 + bass * 0.65);
  [unroll]
  for (int layer = 0; layer < 4; ++layer) {
    float fl = float(layer);
    float depth = frac(star_speed * (0.35 + fl * 0.25) + fl * 0.25);
    float scale = lerp(34.0, 9.0, depth);
    float2 grid_uv = p * scale + float2(fl * 17.3, fl * 31.7);
    float2 id = floor(grid_uv);
    float2 gv = frac(grid_uv) - 0.5;
    float rnd = hash21(id + fl * 71.0);
    if (rnd > 0.80) {
      float2 offs = float2(rnd - 0.90, frac(rnd * 37.0) - 0.5) * 0.6;
      float d = length(gv - offs);
      float twinkle = 0.5 + 0.5 * sin(time_sec * (4.0 + rnd * 9.0) + rnd * 6.28);
      float bright = smoothstep(0.08, 0.005, d) * smoothstep(0.0, 0.2, depth) * smoothstep(1.0, 0.75, depth);
      bright *= twinkle * (0.55 + high * 1.2 + pulse * 0.6);
      float3 scol = lerp(float3(0.82, 0.92, 1.0), palette(rnd + time_sec * 0.09), 0.45);
      col += scol * bright;
    }
  }

  // 3) Crisp dual stereo Goom waveforms + fine IFS sparkle bursts (feeds into aurora curtains)
  if (active > 0.5) {
    float px_step = 1.0 / max(1.0, height);

    // Top channel crisp glowing waveform (magenta/violet/cyan cycling)
    float w_top = wave_tex.SampleLevel(lin_samp, uv.x, 0);
    float y_top = 0.22 + 0.06 * sin(time_sec * 0.8 + uv.x * 4.0) + w_top * (0.14 + bass * 0.16);
    float d_top = abs(uv.y - y_top);
    float core_top = smoothstep(px_step * 2.2, 0.0, d_top);
    float halo_top = smoothstep(px_step * 14.0, 0.0, d_top) * 0.45;
    float3 c_top = palette(0.78 + time_sec * 0.05 + uv.x * 0.25);
    col += c_top * (halo_top * (0.6 + mid * 0.8)) + lerp(c_top, float3(1.0, 1.0, 1.0), 0.75) * core_top * (0.75 + high * 0.6);

    // Bottom channel crisp glowing waveform (gold/amber/emerald cycling)
    float w_btm = wave_tex.SampleLevel(lin_samp, 1.0 - uv.x, 0);
    float y_btm = 0.78 - 0.06 * sin(time_sec * 0.8 + uv.x * 4.0) + w_btm * (0.14 + bass * 0.16);
    float d_btm = abs(uv.y - y_btm);
    float core_btm = smoothstep(px_step * 2.2, 0.0, d_btm);
    float halo_btm = smoothstep(px_step * 14.0, 0.0, d_btm) * 0.45;
    float3 c_btm = palette(0.14 + time_sec * 0.05 - uv.x * 0.25);
    col += c_btm * (halo_btm * (0.6 + mid * 0.8)) + lerp(c_btm, float3(1.0, 1.0, 1.0), 0.75) * core_btm * (0.75 + high * 0.6);

    // Subtle beat shockwave on heavy bass hits
    if (pulse > 0.30) {
      float ring_r = 0.06 + (1.0 - pulse) * 0.35 + w_top * 0.025;
      float ring_d = abs(r - ring_r);
      float ring_glow = smoothstep(0.012, 0.0, ring_d) * (pulse - 0.30) * 1.1;
      col += palette(ang / 6.2831853 + time_sec * 0.12) * ring_glow;
    }

    // Fine IFS-like crisp star-dust bursts (small sharp sparks, not giant blobs)
    [unroll]
    for (int k = 0; k < 10; ++k) {
      float fk = float(k);
      float ta = time_sec * (1.2 + fk * 0.37) + fk * 0.628318;
      float tr = 0.05 + 0.32 * frac(sin(fk * 12.9898 + time_sec * 0.25) * 43758.5453);
      float2 tp = float2(cos(ta * (1.0 + 0.1 * fk)), sin(ta * (1.3 - 0.05 * fk))) * tr;
      float td = length(p - tp);
      float spark = smoothstep(0.012, 0.001, td) * (0.5 + pulse * 0.8 + high * 0.7);
      col += lerp(palette(fk * 0.1 + time_sec * 0.12), float3(1.0, 1.0, 1.0), 0.5) * spark;
    }
  }

  col = saturate(col);
  return float4(col, 1.0);
}
)";

} // namespace detail

bool StarfieldRenderer::initialize(ID3D11Device* d3d_dev, ID3D11DeviceContext* d3d_ctx) {
  if (!d3d_dev || !d3d_ctx)
    return false;
  if (device == d3d_dev && vs && ps)
    return true;
  shutdown();
  device = d3d_dev;
  context = d3d_ctx;
  return ensureShaders();
}

void StarfieldRenderer::shutdown() {
  releaseTargets();
  d2d_cpu_bmp.Reset();
  cached_rt = nullptr;
  cpu_bmp_w = 0;
  cpu_bmp_h = 0;
  wave_srv.Reset();
  wave_tex.Reset();
  raster_state.Reset();
  linear_sampler.Reset();
  constant_buf.Reset();
  ps.Reset();
  vs.Reset();
  device = nullptr;
  context = nullptr;
  has_frame = false;
}

bool StarfieldRenderer::ensureShaders() {
  if (!device)
    return false;
  if (vs && ps && constant_buf && linear_sampler && raster_state && wave_tex && wave_srv)
    return true;

  tt::win::ComPtr<ID3DBlob> vs_blob;
  tt::win::ComPtr<ID3DBlob> err_blob;
  HRESULT hr = D3DCompile(
      detail::kStarfieldVsHlsl,
      std::strlen(detail::kStarfieldVsHlsl),
      "StarfieldVS",
      nullptr,
      nullptr,
      "main",
      "vs_4_0",
      D3DCOMPILE_OPTIMIZATION_LEVEL3,
      0,
      &vs_blob,
      &err_blob);
  if (FAILED(hr) || !vs_blob) {
    TT_LOG_ERROR(L"Starfield VS compile failed hr=0x%08X", static_cast<unsigned>(hr));
    return false;
  }

  hr = device->CreateVertexShader(vs_blob->GetBufferPointer(), vs_blob->GetBufferSize(), nullptr, &vs);
  if (FAILED(hr) || !vs)
    return false;

  tt::win::ComPtr<ID3DBlob> ps_blob;
  err_blob.Reset();
  hr = D3DCompile(
      detail::kStarfieldPsHlsl,
      std::strlen(detail::kStarfieldPsHlsl),
      "StarfieldPS",
      nullptr,
      nullptr,
      "main",
      "ps_4_0",
      D3DCOMPILE_OPTIMIZATION_LEVEL3,
      0,
      &ps_blob,
      &err_blob);
  if (FAILED(hr) || !ps_blob) {
    TT_LOG_ERROR(L"Starfield PS compile failed hr=0x%08X", static_cast<unsigned>(hr));
    return false;
  }

  hr = device->CreatePixelShader(ps_blob->GetBufferPointer(), ps_blob->GetBufferSize(), nullptr, &ps);
  if (FAILED(hr) || !ps)
    return false;

  D3D11_BUFFER_DESC cbd{};
  cbd.ByteWidth = sizeof(StarfieldConstants);
  cbd.Usage = D3D11_USAGE_DYNAMIC;
  cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
  cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
  if (FAILED(device->CreateBuffer(&cbd, nullptr, &constant_buf)) || !constant_buf)
    return false;

  D3D11_SAMPLER_DESC sd{};
  sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
  sd.AddressU = D3D11_TEXTURE_ADDRESS_BORDER;
  sd.AddressV = D3D11_TEXTURE_ADDRESS_BORDER;
  sd.AddressW = D3D11_TEXTURE_ADDRESS_BORDER;
  sd.MaxLOD = D3D11_FLOAT32_MAX;
  if (FAILED(device->CreateSamplerState(&sd, &linear_sampler)) || !linear_sampler)
    return false;

  D3D11_RASTERIZER_DESC rd{};
  rd.FillMode = D3D11_FILL_SOLID;
  rd.CullMode = D3D11_CULL_NONE;
  rd.DepthClipEnable = FALSE;
  if (FAILED(device->CreateRasterizerState(&rd, &raster_state)) || !raster_state)
    return false;

  D3D11_TEXTURE1D_DESC wd{};
  wd.Width = 256;
  wd.MipLevels = 1;
  wd.ArraySize = 1;
  wd.Format = DXGI_FORMAT_R32_FLOAT;
  wd.Usage = D3D11_USAGE_DYNAMIC;
  wd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
  wd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
  if (FAILED(device->CreateTexture1D(&wd, nullptr, &wave_tex)) || !wave_tex)
    return false;

  if (FAILED(device->CreateShaderResourceView(wave_tex.Get(), nullptr, &wave_srv)) || !wave_srv)
    return false;

  return true;
}

void StarfieldRenderer::releaseTargets() {
  d2d_bmp_a.Reset();
  d2d_bmp_b.Reset();
  cached_dc = nullptr;
  staging_tex.Reset();
  srv_a.Reset();
  srv_b.Reset();
  rtv_a.Reset();
  rtv_b.Reset();
  tex_a.Reset();
  tex_b.Reset();
  tex_w = 0;
  tex_h = 0;
  has_frame = false;
}

bool StarfieldRenderer::ensureTargets(int width_px, int height_px) {
  if (!device || width_px <= 0 || height_px <= 0)
    return false;
  if (tex_w == width_px && tex_h == height_px && tex_a && tex_b && rtv_a && rtv_b && srv_a && srv_b)
    return true;

  releaseTargets();

  D3D11_TEXTURE2D_DESC td{};
  td.Width = static_cast<UINT>(width_px);
  td.Height = static_cast<UINT>(height_px);
  td.MipLevels = 1;
  td.ArraySize = 1;
  td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
  td.SampleDesc.Count = 1;
  td.Usage = D3D11_USAGE_DEFAULT;
  td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;

  if (FAILED(device->CreateTexture2D(&td, nullptr, &tex_a)) ||
      FAILED(device->CreateTexture2D(&td, nullptr, &tex_b)) ||
      FAILED(device->CreateRenderTargetView(tex_a.Get(), nullptr, &rtv_a)) ||
      FAILED(device->CreateRenderTargetView(tex_b.Get(), nullptr, &rtv_b)) ||
      FAILED(device->CreateShaderResourceView(tex_a.Get(), nullptr, &srv_a)) ||
      FAILED(device->CreateShaderResourceView(tex_b.Get(), nullptr, &srv_b))) {
    releaseTargets();
    return false;
  }

  float const black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
  context->ClearRenderTargetView(rtv_a.Get(), black);
  context->ClearRenderTargetView(rtv_b.Get(), black);

  tex_w = width_px;
  tex_h = height_px;
  ping_pong = false;
  has_frame = false;
  return true;
}

void StarfieldRenderer::updateAndRender(
    int width_px,
    int height_px,
    float dt_sec,
    bool is_playing,
    bool is_paused,
    std::vector<float> const& spectrum_bins,
    std::vector<float> const& waveform_samples) {
  if (!device || !context || !ensureShaders())
    return;

  int const w = std::max(8, width_px);
  int const h = std::max(8, height_px);
  if (!ensureTargets(w, h))
    return;

  if (is_paused && has_frame)
    return;

  float const dt = std::clamp(dt_sec, 0.001f, 0.10f);
  total_time += dt;
  mode_timer += dt;
  if (mode_timer > 8.0f) {
    mode_timer = 0.0f;
    mode_phase += 1.0f;
  }

  float raw_bass = 0.0f;
  float raw_mid = 0.0f;
  float raw_high = 0.0f;
  if (is_playing && !spectrum_bins.empty()) {
    size_t const n = spectrum_bins.size();
    size_t const b_end = std::max<size_t>(1, n / 6);
    size_t const m_end = std::max<size_t>(b_end + 1, (n * 5) / 9);
    for (size_t i = 0; i < b_end; ++i)
      raw_bass += spectrum_bins[i];
    raw_bass /= static_cast<float>(b_end);
    for (size_t i = b_end; i < m_end; ++i)
      raw_mid += spectrum_bins[i];
    raw_mid /= static_cast<float>(std::max<size_t>(1, m_end - b_end));
    for (size_t i = m_end; i < n; ++i)
      raw_high += spectrum_bins[i];
    raw_high /= static_cast<float>(std::max<size_t>(1, n - m_end));
  }

  float const bass_delta = raw_bass - smooth_bass;
  if (bass_delta > 0.12f)
    beat_pulse = std::min(1.0f, beat_pulse + bass_delta * 2.2f);
  beat_pulse = std::max(0.0f, beat_pulse - dt * 2.4f);

  float const atk = std::min(1.0f, dt * 14.0f);
  smooth_bass += (raw_bass - smooth_bass) * atk;
  smooth_mid += (raw_mid - smooth_mid) * atk;
  smooth_high += (raw_high - smooth_high) * atk;

  // Update 1D waveform texture
  {
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (SUCCEEDED(context->Map(wave_tex.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
      float* dst = static_cast<float*>(mapped.pData);
      if (is_playing && !waveform_samples.empty()) {
        size_t const sn = waveform_samples.size();
        for (size_t i = 0; i < 256; ++i) {
          size_t const si = (i * sn) / 256;
          dst[i] = std::clamp(waveform_samples[si], -1.0f, 1.0f);
        }
      } else {
        std::memset(dst, 0, sizeof(float) * 256);
      }
      context->Unmap(wave_tex.Get(), 0);
    }
  }

  // Update constant buffer
  {
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (SUCCEEDED(context->Map(constant_buf.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
      auto* cb = static_cast<StarfieldConstants*>(mapped.pData);
      cb->time_sec = total_time;
      cb->dt_sec = dt;
      cb->bass = smooth_bass;
      cb->mid = smooth_mid;
      cb->high = smooth_high;
      cb->pulse = beat_pulse;
      cb->mode_phase = mode_phase;
      cb->aspect = static_cast<float>(w) / static_cast<float>(h);
      cb->width = static_cast<float>(w);
      cb->height = static_cast<float>(h);
      cb->active = is_playing ? 1.0f : 0.0f;
      cb->pad = 0.0f;
      context->Unmap(constant_buf.Get(), 0);
    }
  }

  ID3D11ShaderResourceView* prev_srv = ping_pong ? srv_b.Get() : srv_a.Get();
  ID3D11RenderTargetView* cur_rtv = ping_pong ? rtv_a.Get() : rtv_b.Get();

  D3D11_VIEWPORT vp{};
  vp.Width = static_cast<float>(w);
  vp.Height = static_cast<float>(h);
  vp.MaxDepth = 1.0f;

  context->OMSetRenderTargets(1, &cur_rtv, nullptr);
  context->RSSetState(raster_state.Get());
  context->RSSetViewports(1, &vp);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->IASetInputLayout(nullptr);
  context->VSSetShader(vs.Get(), nullptr, 0);
  context->PSSetShader(ps.Get(), nullptr, 0);

  ID3D11Buffer* cbs[] = {constant_buf.Get()};
  context->PSSetConstantBuffers(0, 1, cbs);
  ID3D11ShaderResourceView* srvs[] = {prev_srv, wave_srv.Get()};
  context->PSSetShaderResources(0, 2, srvs);
  ID3D11SamplerState* samps[] = {linear_sampler.Get()};
  context->PSSetSamplers(0, 1, samps);

  context->Draw(3, 0);

  // Unbind SRVs/RTVs cleanly before D2D uses the surface
  ID3D11ShaderResourceView* null_srvs[2] = {nullptr, nullptr};
  context->PSSetShaderResources(0, 2, null_srvs);
  ID3D11RenderTargetView* null_rtvs[1] = {nullptr};
  context->OMSetRenderTargets(1, null_rtvs, nullptr);

  ping_pong = !ping_pong;
  has_frame = true;
}

void StarfieldRenderer::drawToDeviceContext(ID2D1DeviceContext* dc, D2D1_RECT_F const& dst_rect) {
  if (!dc || !has_frame || !tex_a || !tex_b)
    return;

  if (cached_dc != dc) {
    d2d_bmp_a.Reset();
    d2d_bmp_b.Reset();
    cached_dc = dc;
  }

  if (!d2d_bmp_a || !d2d_bmp_b) {
    D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_NONE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));

    tt::win::ComPtr<IDXGISurface> surf_a;
    tt::win::ComPtr<IDXGISurface> surf_b;
    if (SUCCEEDED(tex_a.As(&surf_a)) && surf_a) {
      HRESULT const hr_a = dc->CreateBitmapFromDxgiSurface(surf_a.Get(), &props, &d2d_bmp_a);
      if (FAILED(hr_a))
        TT_LOG_ERROR(L"CreateBitmapFromDxgiSurface A failed hr=0x%08X", static_cast<unsigned>(hr_a));
    }
    if (SUCCEEDED(tex_b.As(&surf_b)) && surf_b) {
      HRESULT const hr_b = dc->CreateBitmapFromDxgiSurface(surf_b.Get(), &props, &d2d_bmp_b);
      if (FAILED(hr_b))
        TT_LOG_ERROR(L"CreateBitmapFromDxgiSurface B failed hr=0x%08X", static_cast<unsigned>(hr_b));
    }
  }

  // Note: ping_pong was flipped after Draw(), so the most recently rendered target is the opposite of ping_pong
  ID2D1Bitmap1* bmp = ping_pong ? d2d_bmp_a.Get() : d2d_bmp_b.Get();
  if (bmp)
    dc->DrawBitmap(bmp, dst_rect, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
}

void StarfieldRenderer::drawToRenderTarget(ID2D1RenderTarget* rt, D2D1_RECT_F const& dst_rect) {
  if (!rt || !device || !context || !has_frame || tex_w <= 0 || tex_h <= 0)
    return;

  ID3D11Texture2D* cur_tex = ping_pong ? tex_a.Get() : tex_b.Get();
  if (!cur_tex)
    return;

  if (!staging_tex) {
    D3D11_TEXTURE2D_DESC sd{};
    sd.Width = static_cast<UINT>(tex_w);
    sd.Height = static_cast<UINT>(tex_h);
    sd.MipLevels = 1;
    sd.ArraySize = 1;
    sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    sd.SampleDesc.Count = 1;
    sd.Usage = D3D11_USAGE_STAGING;
    sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(device->CreateTexture2D(&sd, nullptr, &staging_tex)) || !staging_tex)
      return;
  }

  if (cached_rt != rt || cpu_bmp_w != tex_w || cpu_bmp_h != tex_h || !d2d_cpu_bmp) {
    d2d_cpu_bmp.Reset();
    D2D1_BITMAP_PROPERTIES bp = D2D1::BitmapProperties(
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    if (FAILED(rt->CreateBitmap(
            D2D1::SizeU(static_cast<UINT32>(tex_w), static_cast<UINT32>(tex_h)),
            nullptr,
            0,
            &bp,
            &d2d_cpu_bmp)) ||
        !d2d_cpu_bmp) {
      return;
    }
    cached_rt = rt;
    cpu_bmp_w = tex_w;
    cpu_bmp_h = tex_h;
  }

  context->CopyResource(staging_tex.Get(), cur_tex);
  D3D11_MAPPED_SUBRESOURCE mapped{};
  if (SUCCEEDED(context->Map(staging_tex.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
    D2D1_RECT_U const dst_u = D2D1::RectU(0, 0, static_cast<UINT32>(tex_w), static_cast<UINT32>(tex_h));
    d2d_cpu_bmp->CopyFromMemory(&dst_u, mapped.pData, mapped.RowPitch);
    context->Unmap(staging_tex.Get(), 0);
    rt->DrawBitmap(d2d_cpu_bmp.Get(), dst_rect, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
  }
}

} // namespace tt::visual
