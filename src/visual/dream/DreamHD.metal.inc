R"MSL(
// 本文件接在经典 Feedback.metal.inc 后面。每个实例是一个点或一段波形。
struct Stroke {
  float2 a, b;
  uint rgb;
  float sigma, gain, halo;
};
struct LightVertex {
  float4 position [[position]];
  float2 local;
  float length, sigma, halo;
  float3 rgb;
};

vertex LightVertex strokeVertex(uint corner [[vertex_id]], uint id [[instance_id]],
                                device const Stroke *list [[buffer(0)]],
                                constant float4 &dims [[buffer(1)]]) {
  Stroke s = list[id];
  float2 d = s.b - s.a;
  float len = length(d);
  float2 dir = len > 0.00001f ? d / len : float2(1,0);
  float2 n = float2(-dir.y, dir.x);
  // 低分辨率下按像素足迹展宽，并补偿光斑总能量。
  float pixel = dims.y / dims.w;
  float sigma = sqrt(s.sigma*s.sigma + pixel*pixel * 0.085f);
  float k = s.sigma / sigma;
  float gain = s.gain * k * (len + 2.5f*s.sigma) / (len + 2.5f*sigma);
  float pad = sigma * 5.5f;
  float2 local = float2((corner & 1) ? len+pad : -pad, (corner & 2) ? pad : -pad);
  float2 xy = (s.a + dir*local.x + n*local.y) / dims.xy;
  // Metal 的纹理行零对应裁剪空间上边。显示层会按底行在前读取。
  float2 clip = (xy * 2.0f - 1.0f) * float2(1,-1);
  float3 rgb = float3(uint3(s.rgb >> 16, s.rgb >> 8, s.rgb) & 255u) * (gain/255.0f);
  return {float4(clip,0,1), local, len, sigma, s.halo, rgb};
}

fragment half4 strokeLight(LightVertex v [[stage_in]]) {
  float2 d = v.local - float2(clamp(v.local.x,0.0f,v.length), 0);
  float r2 = dot(d,d) / (v.sigma*v.sigma);
  float light = exp(-0.5f*r2) + v.halo * exp(-0.08f*r2);
  return half4(half3(v.rgb*light), 1.0h);
}

// 大画布边缘的水晶球位移可能超出 half 的范围。用二的幂缩放后存储。
inline float mapUnit(constant Params &p) {
  return max(p.width, p.height) > 1536 ? 16.0f : 1.0f;
}

// 每次控制器切换模式才重建位移表。保留上一次过渡的中间状态。
kernel void buildMap(texture2d<float, access::read> oldMap [[texture(0)]],
                     texture2d<half, access::write> newMap [[texture(1)]],
                     constant Params &p [[buffer(0)]], device const int *table [[buffer(1)]],
                     uint2 xy [[thread_position_in_grid]]) {
  float2 start = 0;
  if (p.rebuild != 2) {
    float4 prev = oldMap.read(xy);
    start = mix(prev.xy, prev.zw, p.oldBlend);
  }
  newMap.write(half4(float4(start, destination(int2(xy), p, table) / mapUnit(p))), xy);
}

kernel void warpHD(texture2d<float> history [[texture(0)]],
                   texture2d<half, access::write> dst [[texture(1)]],
                   texture2d<float, access::read> lights [[texture(2)]],
                   texture2d<float> maps [[texture(3)]],
                   constant Params &p [[buffer(0)]],
                   uint2 xy [[thread_position_in_grid]]) {
  constexpr sampler linearMap(coord::normalized, address::clamp_to_edge, filter::linear);
  constexpr sampler linearBlack(coord::normalized, address::clamp_to_zero, filter::linear);
  float2 dims = float2(dst.get_width(), dst.get_height());
  float2 ref = float2(p.width, p.height);
  float3 c = lights.read(xy).rgb;
  if (p.rebuild != 2) {
    float2 uv = (float2(xy) + 0.5f) / dims;
    float4 m = maps.sample(linearMap, uv);
    float2 delta = mix(m.xy, m.zw, p.blend) * mapUnit(p) * p.step;
    float2 q = uv + delta/ref;
    // 双线性重采样在参考网格上产生的扩散随小数位移变化。
    // 用四个对称采样补回一部分，避免高分屏上拖尾收缩成细线。
    float2 f = fract(delta);
    float2 spread = 0.53f * sqrt(f*(1.0f-f)) * max(0.0f, 1.0f-ref/dims) / ref;
    float2 off = spread * float2(1,-1);
    float3 sum = history.sample(linearBlack, q+spread).rgb + history.sample(linearBlack, q-spread).rgb
               + history.sample(linearBlack, q+off).rgb + history.sample(linearBlack, q-off).rgb;
    c += sum * (0.25f*p.decay);
  }
  c = saturate(c);
  dst.write(half4(half3(c), 1.0h), xy);
}
)MSL"
