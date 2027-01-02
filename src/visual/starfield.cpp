#include "visual/starfield.hpp"
#include "core/logger.hpp"

#include <d3dcompiler.h>
#include <dxgi1_3.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace tt::visual {
namespace detail {

char const* const kFullscreenVsHlsl = R"(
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

char const* const kStrokeVsHlsl = R"(
struct Stroke {
  float2 a;
  float2 b;
  uint rgb;
  float sigma;
  float gain;
  float halo;
};

StructuredBuffer<Stroke> strokes : register(t0);

cbuffer StrokeDims : register(b0) {
  float4 dims; // (logic_w, logic_h, render_w, render_h)
};

struct LightVertex {
  float4 position : SV_POSITION;
  float2 local    : TEXCOORD0;
  float  len      : TEXCOORD1;
  float  sigma    : TEXCOORD2;
  float  halo     : TEXCOORD3;
  float3 rgb      : TEXCOORD4;
};

LightVertex main(uint corner : SV_VertexID, uint id : SV_InstanceID) {
  Stroke s = strokes[id];
  float2 d = s.b - s.a;
  float len = length(d);
  float2 dir = len > 0.00001 ? d / len : float2(1.0, 0.0);
  float2 n = float2(-dir.y, dir.x);

  float pixel = dims.y / dims.w;
  float sigma = sqrt(s.sigma * s.sigma + pixel * pixel * 0.085);
  float k = s.sigma / sigma;
  float gain = s.gain * k * (len + 2.5 * s.sigma) / (len + 2.5 * sigma);
  float pad = sigma * 5.5;
  float2 local = float2((corner & 1u) ? len + pad : -pad, (corner & 2u) ? pad : -pad);
  float2 xy = (s.a + dir * local.x + n * local.y) / dims.xy;
  float2 clip = (xy * 2.0 - 1.0) * float2(1.0, -1.0);

  uint3 c = uint3((s.rgb >> 16) & 255u, (s.rgb >> 8) & 255u, s.rgb & 255u);
  float3 rgb = float3(c) * (gain / 255.0);

  LightVertex o;
  o.position = float4(clip, 0.0, 1.0);
  o.local = local;
  o.len = len;
  o.sigma = sigma;
  o.halo = s.halo;
  o.rgb = rgb;
  return o;
}
)";

char const* const kStrokePsHlsl = R"(
struct LightVertex {
  float4 position : SV_POSITION;
  float2 local    : TEXCOORD0;
  float  len      : TEXCOORD1;
  float  sigma    : TEXCOORD2;
  float  halo     : TEXCOORD3;
  float3 rgb      : TEXCOORD4;
};

float4 main(LightVertex v) : SV_TARGET {
  float2 d = v.local - float2(clamp(v.local.x, 0.0, v.len), 0.0);
  float r2 = dot(d, d) / (v.sigma * v.sigma);
  float light = exp(-0.5 * r2) + v.halo * exp(-0.08 * r2);
  return float4(v.rgb * light, 1.0);
}
)";

char const* const kBuildMapPsHlsl = R"(
cbuffer ParamsCB : register(b0) {
  int p_width;
  int p_height;
  int p_cx;
  int p_cy;
  int p_speed;
  int p_mode;
  int p_shear_x;
  int p_shear_y;
  int p_hyper;
  int p_rebuild;
  float p_old_blend;
  float p_blend;
  float p_step;
  float p_decay;
  float p_pad0;
  float p_pad1;
};

Texture2D<float4> old_map : register(t0);
Buffer<int> sine_table    : register(t1);

int sineLookup(int i, int speed) {
  int j = i & 65535;
  return (j == 65535) ? speed : sine_table[j];
}

float mapUnit() {
  return (max(p_width, p_height) > 1536) ? 16.0 : 1.0;
}

float2 destination(int2 xy) {
  if (p_mode == 5)
    return float2(0.0, float(132 - min(p_speed, 131)) / 16.0);

  int2 v = xy - int2(p_cx, p_cy);
  int x = v.x * 512 + p_shear_x * v.y;
  int y = v.y * 512 + p_shear_y * v.x;
  int s = p_speed * 16;
  if (p_hyper != 0) {
    x += sineLookup(-y, p_speed) / 2;
    y += sineLookup(x, p_speed) / 2;
  }
  int dx = x / 512;
  int dy = y / 512;
  int d = dx * dx + dy * dy;
  switch (p_mode) {
    case 1:
      s = s * (1024 + sine_table[(-4 * d) & 65535] / 64) / 1024;
      break;
    case 2:
      s += (d * 4) >> 10;
      break;
    case 3:
      s -= (d * 4) >> 9;
      break;
    case 4:
      s -= (d * 4) >> 4;
      break;
    case 6:
      x += sineLookup(d - y, p_speed) / 2;
      y += sineLookup(x + d, p_speed) / 2;
      break;
    case 7:
      x += sineLookup(d - y / 2, p_speed);
      y += sineLookup(x / 2 + d, p_speed);
      s = 2048;
      break;
    default:
      break;
  }
  float scale = float(max(s, -3024)) * (1.0 / 1048576.0);
  float2 offset = float2(float(x), float(y)) * scale - float2(float(v.x), float(v.y));
  if (offset.x == 0.0 && offset.y == 0.0)
    offset = float2(v.y > 0 ? 0.125 : -0.125, v.x > 0 ? 0.125 : -0.125);
  return offset;
}

float4 main(float4 pos : SV_POSITION, float2 uv : TEXCOORD0) : SV_TARGET {
  int2 xy = int2(pos.xy);
  float2 start = float2(0.0, 0.0);
  if (p_rebuild != 2) {
    float4 prev = old_map.Load(int3(xy, 0));
    start = lerp(prev.xy, prev.zw, p_old_blend);
  }
  float2 dst = destination(xy) / mapUnit();
  return float4(start, dst);
}
)";

char const* const kWarpHdPsHlsl = R"(
cbuffer ParamsCB : register(b0) {
  int p_width;
  int p_height;
  int p_cx;
  int p_cy;
  int p_speed;
  int p_mode;
  int p_shear_x;
  int p_shear_y;
  int p_hyper;
  int p_rebuild;
  float p_old_blend;
  float p_blend;
  float p_step;
  float p_decay;
  float p_pad0;
  float p_pad1;
};

Texture2D<float4> history_tex : register(t0);
Texture2D<float4> lights_tex  : register(t1);
Texture2D<float4> maps_tex    : register(t2);
SamplerState      lin_clamp   : register(s0);
SamplerState      lin_border  : register(s1);

float mapUnit() {
  return (max(p_width, p_height) > 1536) ? 16.0 : 1.0;
}

struct PSOut {
  float4 hist : SV_TARGET0;
  float4 bgra : SV_TARGET1;
};

PSOut main(float4 pos : SV_POSITION, float2 uv : TEXCOORD0) {
  float out_w, out_h;
  lights_tex.GetDimensions(out_w, out_h);
  float2 dims = float2(out_w, out_h);
  float2 ref = float2(float(p_width), float(p_height));
  int2 xy = int2(pos.xy);

  float3 c = lights_tex.Load(int3(xy, 0)).rgb;
  if (p_rebuild != 2) {
    float2 m_uv = (float2(xy) + 0.5) / dims;
    float4 m = maps_tex.SampleLevel(lin_clamp, m_uv, 0);
    float2 delta = lerp(m.xy, m.zw, p_blend) * mapUnit() * p_step;
    float2 q = m_uv + delta / ref;
    float2 f = frac(delta);
    float2 spread = 0.53 * sqrt(f * (1.0 - f)) * max(0.0, 1.0 - ref / dims) / ref;
    float2 off = spread * float2(1.0, -1.0);
    float3 sum = history_tex.SampleLevel(lin_border, q + spread, 0).rgb
               + history_tex.SampleLevel(lin_border, q - spread, 0).rgb
               + history_tex.SampleLevel(lin_border, q + off, 0).rgb
               + history_tex.SampleLevel(lin_border, q - off, 0).rgb;
    c += sum * (0.25 * p_decay);
  }
  c = saturate(c);

  PSOut o;
  o.hist = float4(c, 1.0);
  o.bgra = float4(c, 1.0);
  return o;
}
)";

bool compileShader(
    char const* src,
    char const* target,
    char const* name,
    tt::win::ComPtr<ID3DBlob>& out_blob) {
  tt::win::ComPtr<ID3DBlob> err;
  HRESULT const hr = D3DCompile(
      src, std::strlen(src), name,
      nullptr, nullptr, "main", target,
      D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
      out_blob.GetAddressOf(), err.GetAddressOf());
  if (FAILED(hr)) {
    if (err) {
      TT_LOG_WARN(L"DreamHD shader compile error ({}): {}",
                  std::wstring(name, name + std::strlen(name)),
                  std::string(static_cast<char const*>(err->GetBufferPointer()), err->GetBufferSize()));
    }
    return false;
  }
  return true;
}

} // namespace detail

bool StarfieldRenderer::initialize(ID3D11Device* d3d_dev, ID3D11DeviceContext* d3d_ctx) {
  device = d3d_dev;
  context = d3d_ctx;
  if (!device || !context)
    return false;
  return ensureShaders() && ensureSineTable();
}

void StarfieldRenderer::shutdown() {
  releaseTargets();
  core.reset();
  stroke_srv.Reset();
  stroke_buf.Reset();
  stroke_capacity = 0;
  sine_srv.Reset();
  sine_buf.Reset();
  linear_border_sampler.Reset();
  linear_clamp_sampler.Reset();
  raster_state.Reset();
  opaque_blend.Reset();
  additive_blend.Reset();
  stroke_dims_cb.Reset();
  params_cb.Reset();
  warp_hd_ps.Reset();
  build_map_ps.Reset();
  fullscreen_vs.Reset();
  stroke_ps.Reset();
  stroke_vs.Reset();
  device = nullptr;
  context = nullptr;
}

void StarfieldRenderer::setMaxLogicalPixels(int max_pixels) {
  int const clamped = std::clamp(max_pixels, dream::kMinLogicalPixels, dream::kMaxLogicalPixels);
  if (clamped == max_logical_pixels)
    return;
  max_logical_pixels = clamped;
  // Force logical size & DreamHDControl rebuild on next render call.
  logical_w = 0;
  logical_h = 0;
  has_frame = false;
}

bool StarfieldRenderer::ensureShaders() {
  if (stroke_vs && stroke_ps && fullscreen_vs && build_map_ps && warp_hd_ps)
    return true;
  if (!device)
    return false;

  tt::win::ComPtr<ID3DBlob> fs_vs_blob;
  tt::win::ComPtr<ID3DBlob> st_vs_blob;
  tt::win::ComPtr<ID3DBlob> st_ps_blob;
  tt::win::ComPtr<ID3DBlob> bm_ps_blob;
  tt::win::ComPtr<ID3DBlob> wp_ps_blob;
  if (!detail::compileShader(detail::kFullscreenVsHlsl, "vs_5_0", "DreamHD_FullscreenVS", fs_vs_blob) ||
      !detail::compileShader(detail::kStrokeVsHlsl, "vs_5_0", "DreamHD_StrokeVS", st_vs_blob) ||
      !detail::compileShader(detail::kStrokePsHlsl, "ps_5_0", "DreamHD_StrokePS", st_ps_blob) ||
      !detail::compileShader(detail::kBuildMapPsHlsl, "ps_5_0", "DreamHD_BuildMapPS", bm_ps_blob) ||
      !detail::compileShader(detail::kWarpHdPsHlsl, "ps_5_0", "DreamHD_WarpHdPS", wp_ps_blob)) {
    return false;
  }

  if (FAILED(device->CreateVertexShader(fs_vs_blob->GetBufferPointer(), fs_vs_blob->GetBufferSize(), nullptr, fullscreen_vs.GetAddressOf())) ||
      FAILED(device->CreateVertexShader(st_vs_blob->GetBufferPointer(), st_vs_blob->GetBufferSize(), nullptr, stroke_vs.GetAddressOf())) ||
      FAILED(device->CreatePixelShader(st_ps_blob->GetBufferPointer(), st_ps_blob->GetBufferSize(), nullptr, stroke_ps.GetAddressOf())) ||
      FAILED(device->CreatePixelShader(bm_ps_blob->GetBufferPointer(), bm_ps_blob->GetBufferSize(), nullptr, build_map_ps.GetAddressOf())) ||
      FAILED(device->CreatePixelShader(wp_ps_blob->GetBufferPointer(), wp_ps_blob->GetBufferSize(), nullptr, warp_hd_ps.GetAddressOf()))) {
    return false;
  }

  D3D11_BUFFER_DESC cbd{};
  cbd.ByteWidth = sizeof(dream::Params);
  cbd.Usage = D3D11_USAGE_DEFAULT;
  cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
  if (FAILED(device->CreateBuffer(&cbd, nullptr, params_cb.GetAddressOf())))
    return false;

  cbd.ByteWidth = sizeof(StrokeDimsCB);
  if (FAILED(device->CreateBuffer(&cbd, nullptr, stroke_dims_cb.GetAddressOf())))
    return false;

  D3D11_BLEND_DESC bd{};
  bd.RenderTarget[0].BlendEnable = TRUE;
  bd.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
  bd.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
  bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
  bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
  bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
  bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
  bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
  if (FAILED(device->CreateBlendState(&bd, additive_blend.GetAddressOf())))
    return false;

  D3D11_BLEND_DESC obd{};
  obd.RenderTarget[0].BlendEnable = FALSE;
  obd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
  if (FAILED(device->CreateBlendState(&obd, opaque_blend.GetAddressOf())))
    return false;

  D3D11_SAMPLER_DESC sd{};
  sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
  sd.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
  sd.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
  sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
  if (FAILED(device->CreateSamplerState(&sd, linear_clamp_sampler.GetAddressOf())))
    return false;

  sd.AddressU = D3D11_TEXTURE_ADDRESS_BORDER;
  sd.AddressV = D3D11_TEXTURE_ADDRESS_BORDER;
  sd.AddressW = D3D11_TEXTURE_ADDRESS_BORDER;
  sd.BorderColor[0] = 0.0f;
  sd.BorderColor[1] = 0.0f;
  sd.BorderColor[2] = 0.0f;
  sd.BorderColor[3] = 0.0f;
  if (FAILED(device->CreateSamplerState(&sd, linear_border_sampler.GetAddressOf())))
    return false;

  D3D11_RASTERIZER_DESC rd{};
  rd.FillMode = D3D11_FILL_SOLID;
  rd.CullMode = D3D11_CULL_NONE;
  rd.DepthClipEnable = TRUE;
  if (FAILED(device->CreateRasterizerState(&rd, raster_state.GetAddressOf())))
    return false;

  return true;
}

bool StarfieldRenderer::ensureSineTable() {
  if (sine_srv)
    return true;
  if (!device)
    return false;

  std::vector<int> table(65536, 0);
  dream::FilterBase::initSine(table.data());

  D3D11_BUFFER_DESC bd{};
  bd.ByteWidth = static_cast<UINT>(table.size() * sizeof(int));
  bd.Usage = D3D11_USAGE_IMMUTABLE;
  bd.BindFlags = D3D11_BIND_SHADER_RESOURCE;

  D3D11_SUBRESOURCE_DATA init{};
  init.pSysMem = table.data();
  if (FAILED(device->CreateBuffer(&bd, &init, sine_buf.GetAddressOf())))
    return false;

  D3D11_SHADER_RESOURCE_VIEW_DESC srvd{};
  srvd.Format = DXGI_FORMAT_R32_SINT;
  srvd.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
  srvd.Buffer.FirstElement = 0;
  srvd.Buffer.NumElements = static_cast<UINT>(table.size());
  return SUCCEEDED(device->CreateShaderResourceView(sine_buf.Get(), &srvd, sine_srv.GetAddressOf()));
}

void StarfieldRenderer::releaseOutputBitmaps() {
  d2d_out_bmp.Reset();
  cached_dc = nullptr;
  d2d_cpu_bmp.Reset();
  cached_rt = nullptr;
  cpu_bmp_w = 0;
  cpu_bmp_h = 0;
}

void StarfieldRenderer::releaseTargets() {
  if (tex_w > 0 || tex_h > 0 || logical_w > 0 || logical_h > 0) {
    TT_LOG_DEBUG(L"[Starfield] releaseTargets old render=%dx%d logic=%dx%d",
                 tex_w, tex_h, logical_w, logical_h);
  }
  releaseOutputBitmaps();
  for (int i = 0; i < 2; ++i) {
    maps_srv[i].Reset();
    maps_rtv[i].Reset();
    maps_tex[i].Reset();
    hist_srv[i].Reset();
    hist_rtv[i].Reset();
    hist_tex[i].Reset();
  }
  lights_srv.Reset();
  lights_rtv.Reset();
  lights_tex.Reset();
  out_rtv.Reset();
  out_tex.Reset();
  staging_tex.Reset();
  tex_w = 0;
  tex_h = 0;
  logical_w = 0;
  logical_h = 0;
  maps_cur = 0;
  hist_cur = 0;
  has_frame = false;
}

bool StarfieldRenderer::ensureTargets(int width_px, int height_px) {
  int const w = std::clamp(width_px, dream::kMinLogicalDim, dream::kMaxCanvasDim);
  int const h = std::clamp(height_px, dream::kMinLogicalDim, dream::kMaxCanvasDim);
  dream::LogicalSize const lsz = dream::dreamHDSize(w, h, max_logical_pixels);

  bool const render_changed = (w != tex_w || h != tex_h || !out_tex || !lights_tex || !hist_tex[0]);
  bool const logic_changed = (lsz.width != logical_w || lsz.height != logical_h || !maps_tex[0] || !core);

  if (!render_changed && !logic_changed)
    return true;

  if (render_changed) {
    TT_LOG_DEBUG(L"[Starfield] ensureTargets render %dx%d -> %dx%d (logic %dx%d -> %dx%d)",
                 tex_w, tex_h, w, h, logical_w, logical_h, lsz.width, lsz.height);
    bool const had_old_targets = (out_tex != nullptr || lights_tex != nullptr || hist_tex[0] != nullptr);
    releaseOutputBitmaps();
    lights_srv.Reset();
    lights_rtv.Reset();
    lights_tex.Reset();
    for (int i = 0; i < 2; ++i) {
      hist_srv[i].Reset();
      hist_rtv[i].Reset();
      hist_tex[i].Reset();
    }
    out_rtv.Reset();
    out_tex.Reset();
    staging_tex.Reset();
    if (had_old_targets && context) {
      context->ClearState();
      context->Flush();
      tt::win::ComPtr<IDXGIDevice3> dxgi_dev3;
      if (SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(dxgi_dev3.GetAddressOf()))) && dxgi_dev3)
        dxgi_dev3->Trim();
    }

    auto makeTex = [&](DXGI_FORMAT fmt, int tw, int th,
                       tt::win::ComPtr<ID3D11Texture2D>& tex,
                       tt::win::ComPtr<ID3D11RenderTargetView>& rtv,
                       tt::win::ComPtr<ID3D11ShaderResourceView>* srv) -> bool {
      D3D11_TEXTURE2D_DESC td{};
      td.Width = static_cast<UINT>(tw);
      td.Height = static_cast<UINT>(th);
      td.MipLevels = 1;
      td.ArraySize = 1;
      td.Format = fmt;
      td.SampleDesc.Count = 1;
      td.Usage = D3D11_USAGE_DEFAULT;
      td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
      if (FAILED(device->CreateTexture2D(&td, nullptr, tex.GetAddressOf())))
        return false;
      if (FAILED(device->CreateRenderTargetView(tex.Get(), nullptr, rtv.GetAddressOf())))
        return false;
      if (srv && FAILED(device->CreateShaderResourceView(tex.Get(), nullptr, srv->GetAddressOf())))
        return false;
      return true;
    };

    if (!makeTex(DXGI_FORMAT_R8G8B8A8_UNORM, w, h, lights_tex, lights_rtv, &lights_srv) ||
        !makeTex(DXGI_FORMAT_R16G16B16A16_FLOAT, w, h, hist_tex[0], hist_rtv[0], &hist_srv[0]) ||
        !makeTex(DXGI_FORMAT_R16G16B16A16_FLOAT, w, h, hist_tex[1], hist_rtv[1], &hist_srv[1]) ||
        !makeTex(DXGI_FORMAT_B8G8R8A8_UNORM, w, h, out_tex, out_rtv, nullptr)) {
      releaseTargets();
      return false;
    }

    static float const kBlack[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    context->ClearRenderTargetView(hist_rtv[0].Get(), kBlack);
    context->ClearRenderTargetView(hist_rtv[1].Get(), kBlack);
    context->ClearRenderTargetView(out_rtv.Get(), kBlack);
    hist_cur = 0;
    tex_w = w;
    tex_h = h;
    has_frame = false;
  }

  if (logic_changed) {
    for (int i = 0; i < 2; ++i) {
      maps_srv[i].Reset();
      maps_rtv[i].Reset();
      maps_tex[i].Reset();
    }
    D3D11_TEXTURE2D_DESC mtd{};
    mtd.Width = static_cast<UINT>(lsz.width);
    mtd.Height = static_cast<UINT>(lsz.height);
    mtd.MipLevels = 1;
    mtd.ArraySize = 1;
    mtd.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    mtd.SampleDesc.Count = 1;
    mtd.Usage = D3D11_USAGE_DEFAULT;
    mtd.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    for (int i = 0; i < 2; ++i) {
      if (FAILED(device->CreateTexture2D(&mtd, nullptr, maps_tex[i].GetAddressOf())) ||
          FAILED(device->CreateRenderTargetView(maps_tex[i].Get(), nullptr, maps_rtv[i].GetAddressOf())) ||
          FAILED(device->CreateShaderResourceView(maps_tex[i].Get(), nullptr, maps_srv[i].GetAddressOf()))) {
        releaseTargets();
        return false;
      }
    }
    static float const kZero[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    context->ClearRenderTargetView(maps_rtv[0].Get(), kZero);
    context->ClearRenderTargetView(maps_rtv[1].Get(), kZero);
    maps_cur = 0;
    logical_w = lsz.width;
    logical_h = lsz.height;
    core = std::make_unique<dream::DreamHDControl>(lsz);
    has_frame = false;
  }

  return true;
}

bool StarfieldRenderer::ensureStrokeBuffer(size_t stroke_count) {
  if (stroke_count <= stroke_capacity && stroke_srv && stroke_buf)
    return true;
  size_t const new_cap = std::max<size_t>({stroke_count * 2, stroke_capacity * 2, 1024});
  stroke_srv.Reset();
  stroke_buf.Reset();
  stroke_capacity = 0;

  D3D11_BUFFER_DESC bd{};
  bd.ByteWidth = static_cast<UINT>(new_cap * sizeof(dream::Stroke));
  bd.Usage = D3D11_USAGE_DYNAMIC;
  bd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
  bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
  bd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
  bd.StructureByteStride = sizeof(dream::Stroke);
  if (FAILED(device->CreateBuffer(&bd, nullptr, stroke_buf.GetAddressOf())))
    return false;

  D3D11_SHADER_RESOURCE_VIEW_DESC srvd{};
  srvd.Format = DXGI_FORMAT_UNKNOWN;
  srvd.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
  srvd.Buffer.FirstElement = 0;
  srvd.Buffer.NumElements = static_cast<UINT>(new_cap);
  if (FAILED(device->CreateShaderResourceView(stroke_buf.Get(), &srvd, stroke_srv.GetAddressOf())))
    return false;

  stroke_capacity = new_cap;
  return true;
}

void StarfieldRenderer::updateAndRender(
    int width_px,
    int height_px,
    float dt_sec,
    bool is_playing,
    bool is_paused,
    std::vector<float> const&,
    std::vector<float> const& waveform_interleaved) {
  if (!device || !context)
    return;
  if (!ensureShaders() || !ensureSineTable() || !ensureTargets(width_px, height_px))
    return;

  if (is_paused && has_frame)
    return;

  if (!is_playing && !is_paused) {
    if (has_frame) {
      static float const kBlack[4] = {0.0f, 0.0f, 0.0f, 1.0f};
      context->ClearRenderTargetView(hist_rtv[0].Get(), kBlack);
      context->ClearRenderTargetView(hist_rtv[1].Get(), kBlack);
      context->ClearRenderTargetView(out_rtv.Get(), kBlack);
      hist_cur = 0;
      has_frame = false;
    }
    return;
  }

  float const dt = std::clamp(dt_sec, 0.001f, 0.1f);

  // Ensure exactly 512 stereo interleaved pairs (1024 floats).
  pcm_scratch.assign(1024, 0.0f);
  if (is_playing && !waveform_interleaved.empty()) {
    size_t const copy_n = std::min<size_t>(1024, waveform_interleaved.size());
    std::memcpy(pcm_scratch.data(), waveform_interleaved.data(), copy_n * sizeof(float));
  }

  core->prepare(pcm_scratch.data(), dt);
  auto& layer = core->filter;
  auto& p = layer.p;

  // Save/unbind SRVs before using textures as RTVs.
  ID3D11ShaderResourceView* const null_srvs[3] = {nullptr, nullptr, nullptr};
  context->PSSetShaderResources(0, 3, null_srvs);
  context->VSSetShaderResources(0, 1, null_srvs);

  context->IASetInputLayout(nullptr);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
  context->RSSetState(raster_state.Get());

  static float const kZero[4] = {0.0f, 0.0f, 0.0f, 0.0f};
  // Pass 1: Render additive sub-pixel strokes into lights_tex (render resolution).
  {
    D3D11_VIEWPORT vp{};
    vp.Width = static_cast<float>(tex_w);
    vp.Height = static_cast<float>(tex_h);
    vp.MaxDepth = 1.0f;
    context->RSSetViewports(1, &vp);
    context->ClearRenderTargetView(lights_rtv.Get(), kZero);

    ID3D11RenderTargetView* rtv = lights_rtv.Get();
    context->OMSetRenderTargets(1, &rtv, nullptr);

    if (!layer.strokes.empty() && ensureStrokeBuffer(layer.strokes.size())) {
      D3D11_MAPPED_SUBRESOURCE mapped{};
      if (SUCCEEDED(context->Map(stroke_buf.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        std::memcpy(mapped.pData, layer.strokes.data(), layer.strokes.size() * sizeof(dream::Stroke));
        context->Unmap(stroke_buf.Get(), 0);

        StrokeDimsCB dims{};
        dims.logic_w = static_cast<float>(logical_w);
        dims.logic_h = static_cast<float>(logical_h);
        dims.render_w = static_cast<float>(tex_w);
        dims.render_h = static_cast<float>(tex_h);
        context->UpdateSubresource(stroke_dims_cb.Get(), 0, nullptr, &dims, 0, 0);

        ID3D11Buffer* vcb = stroke_dims_cb.Get();
        ID3D11ShaderResourceView* vsrv = stroke_srv.Get();
        float const blend_factor[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        context->OMSetBlendState(additive_blend.Get(), blend_factor, 0xFFFFFFFFu);
        context->VSSetShader(stroke_vs.Get(), nullptr, 0);
        context->VSSetConstantBuffers(0, 1, &vcb);
        context->VSSetShaderResources(0, 1, &vsrv);
        context->PSSetShader(stroke_ps.Get(), nullptr, 0);
        context->DrawInstanced(4, static_cast<UINT>(layer.strokes.size()), 0, 0);
        context->VSSetShaderResources(0, 1, null_srvs);
      }
    }
  }

  context->UpdateSubresource(params_cb.Get(), 0, nullptr, &p, 0, 0);
  ID3D11Buffer* pcb = params_cb.Get();
  float const opaque_factor[4] = {0.0f, 0.0f, 0.0f, 0.0f};
  context->OMSetBlendState(opaque_blend.Get(), opaque_factor, 0xFFFFFFFFu);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(fullscreen_vs.Get(), nullptr, 0);

  // Pass 2: Rebuild displacement map (logical resolution) only when controller switches mode.
  if (p.rebuild != 0) {
    int const maps_next = 1 - maps_cur;
    D3D11_VIEWPORT vp{};
    vp.Width = static_cast<float>(logical_w);
    vp.Height = static_cast<float>(logical_h);
    vp.MaxDepth = 1.0f;
    context->RSSetViewports(1, &vp);

    ID3D11RenderTargetView* rtv = maps_rtv[maps_next].Get();
    context->OMSetRenderTargets(1, &rtv, nullptr);
    ID3D11ShaderResourceView* srvs[2] = {maps_srv[maps_cur].Get(), sine_srv.Get()};
    context->PSSetShader(build_map_ps.Get(), nullptr, 0);
    context->PSSetConstantBuffers(0, 1, &pcb);
    context->PSSetShaderResources(0, 2, srvs);
    context->Draw(3, 0);
    context->PSSetShaderResources(0, 2, null_srvs);
    maps_cur = maps_next;
  }

  // Pass 3: Warp history + spread compensation + add lights -> hist_next & out_tex (MRT).
  {
    int const hist_next = 1 - hist_cur;
    D3D11_VIEWPORT vp{};
    vp.Width = static_cast<float>(tex_w);
    vp.Height = static_cast<float>(tex_h);
    vp.MaxDepth = 1.0f;
    context->RSSetViewports(1, &vp);

    ID3D11RenderTargetView* rtvs[2] = {hist_rtv[hist_next].Get(), out_rtv.Get()};
    context->OMSetRenderTargets(2, rtvs, nullptr);
    ID3D11ShaderResourceView* srvs[3] = {
        hist_srv[hist_cur].Get(),
        lights_srv.Get(),
        maps_srv[maps_cur].Get(),
    };
    ID3D11SamplerState* samps[2] = {
        linear_clamp_sampler.Get(),
        linear_border_sampler.Get(),
    };
    context->PSSetShader(warp_hd_ps.Get(), nullptr, 0);
    context->PSSetConstantBuffers(0, 1, &pcb);
    context->PSSetShaderResources(0, 3, srvs);
    context->PSSetSamplers(0, 2, samps);
    context->Draw(3, 0);

    context->PSSetShaderResources(0, 3, null_srvs);
    ID3D11RenderTargetView* const null_rtvs[2] = {nullptr, nullptr};
    context->OMSetRenderTargets(2, null_rtvs, nullptr);

    hist_cur = hist_next;
  }

  p.rebuild = 0;
  has_frame = true;
}

void StarfieldRenderer::drawToDeviceContext(ID2D1DeviceContext* dc, D2D1_RECT_F const& dst_rect) {
  if (!dc || !has_frame || !out_tex)
    return;

  if (cached_dc != dc || !d2d_out_bmp) {
    d2d_out_bmp.Reset();
    cached_dc = dc;

    D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_NONE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));

    tt::win::ComPtr<IDXGISurface> surf;
    if (SUCCEEDED(out_tex->QueryInterface(IID_PPV_ARGS(surf.GetAddressOf()))))
      dc->CreateBitmapFromDxgiSurface(surf.Get(), &props, d2d_out_bmp.GetAddressOf());
  }

  if (d2d_out_bmp)
    dc->DrawBitmap(d2d_out_bmp.Get(), dst_rect, 1.0f, D2D1_INTERPOLATION_MODE_LINEAR);
}

void StarfieldRenderer::drawToRenderTarget(ID2D1RenderTarget* rt, D2D1_RECT_F const& dst_rect) {
  if (!rt || !device || !context || !has_frame || !out_tex || tex_w <= 0 || tex_h <= 0)
    return;

  if (!staging_tex) {
    D3D11_TEXTURE2D_DESC stdsc{};
    stdsc.Width = static_cast<UINT>(tex_w);
    stdsc.Height = static_cast<UINT>(tex_h);
    stdsc.MipLevels = 1;
    stdsc.ArraySize = 1;
    stdsc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    stdsc.SampleDesc.Count = 1;
    stdsc.Usage = D3D11_USAGE_STAGING;
    stdsc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(device->CreateTexture2D(&stdsc, nullptr, staging_tex.GetAddressOf())) || !staging_tex)
      return;
  }

  context->CopyResource(staging_tex.Get(), out_tex.Get());
  D3D11_MAPPED_SUBRESOURCE mapped{};
  if (FAILED(context->Map(staging_tex.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
    return;

  if (cached_rt != rt || !d2d_cpu_bmp || cpu_bmp_w != tex_w || cpu_bmp_h != tex_h) {
    d2d_cpu_bmp.Reset();
    cached_rt = rt;
    cpu_bmp_w = tex_w;
    cpu_bmp_h = tex_h;
    D2D1_BITMAP_PROPERTIES props = D2D1::BitmapProperties(
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
    rt->CreateBitmap(D2D1::SizeU(static_cast<UINT32>(tex_w), static_cast<UINT32>(tex_h)),
                     mapped.pData, mapped.RowPitch, props, d2d_cpu_bmp.GetAddressOf());
  } else {
    D2D1_RECT_U const dst_u = D2D1::RectU(0, 0, static_cast<UINT32>(tex_w), static_cast<UINT32>(tex_h));
    d2d_cpu_bmp->CopyFromMemory(&dst_u, mapped.pData, mapped.RowPitch);
  }
  context->Unmap(staging_tex.Get(), 0);

  if (d2d_cpu_bmp)
    rt->DrawBitmap(d2d_cpu_bmp.Get(), dst_rect, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
}

} // namespace tt::visual
