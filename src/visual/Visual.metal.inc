R"MSL(
struct Varying {
  float4 position [[position]];
  float2 uv;
};
vertex Varying screenQuad(uint i [[vertex_id]]) {
  float2 uv = float2(i & 1, i >> 1);
  return {float4(uv.x*2-1, 1-uv.y*2, 0, 1), uv};
}
constexpr sampler linearTex(coord::normalized, address::clamp_to_edge, filter::linear);
fragment float4 copyFrame(Varying f [[stage_in]], texture2d<float> image [[texture(0)]],
                          constant float &flip [[buffer(0)]]) {
  if (flip > 0) f.uv.y = 1-f.uv.y;
  return image.sample(linearTex, f.uv);
}
struct Palette {
  float4 peak, top, mid, bottom;
  float4 size;
};
fragment float4 spectrum(Varying f [[stage_in]], constant Palette &p [[buffer(0)]],
                         constant float *levels [[buffer(1)]], constant float *peaks [[buffer(2)]]) {
  int index = clamp(int(f.uv.x*p.size.x), 0, int(p.size.x)-1);
  float y = 1-f.uv.y;
  float peak = peaks[index];
  float h = clamp(p.size.y * .015f, 1.5f, 4.f) / p.size.y;
  if (peak > .005f && y >= peak && y < peak+h) return p.peak;
  if (y > levels[index]) return 0;
  return y < .5f ? mix(p.bottom, p.mid, y*2) : mix(p.mid, p.top, y*2-1);
}
fragment float4 trail(Varying f [[stage_in]], texture2d<float> image [[texture(0)]],
                      constant float &decay [[buffer(0)]]) {
  float2 size = float2(image.get_width(), image.get_height());
  float spread = clamp(size.y*.05f,.8f,2.2f);
  float2 uv = .5f+(f.uv-.5f)*size/(size+2*spread);
  float4 glow = image.sample(linearTex,uv)*(.45f*decay);
  float4 center = image.sample(linearTex,f.uv)*(.55f*decay);
  return center + glow*(1-center.a);
}
struct WavePoint {
  float4 position [[position]];
  float2 local;
  float len, radius;
};
vertex WavePoint waveVertex(uint corner [[vertex_id]], uint i [[instance_id]],
                            device const float *samples [[buffer(0)]],
                            constant float4 &dims [[buffer(1)]]) {
  float2 a = float2(float(i)*dims.x/(dims.z-1), dims.y*(.5f-.46f*samples[i]));
  float2 b = float2(float(i+1)*dims.x/(dims.z-1), dims.y*(.5f-.46f*samples[i+1]));
  float len = max(.0001f, length(b-a));
  float2 axis = (b-a)/len;
  float r = dims.w*.5f;
  float2 v = float2((corner&1) ? len+r+1 : -r-1, (corner&2) ? r+1 : -r-1);
  float2 pt = (a+axis*v.x+float2(-axis.y,axis.x)*v.y)/dims.xy;
  return {float4(2*pt.x-1,1-2*pt.y,0,1), v, len, r};
}
fragment float4 waveColor(WavePoint f [[stage_in]], constant float4 &color [[buffer(0)]]) {
  float2 v = f.local;
  v.x -= clamp(v.x,0.f,f.len);
  return color*saturate(f.radius+.5f-length(v));
}
)MSL"
