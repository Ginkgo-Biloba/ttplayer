R"MSL(
#include <metal_stdlib>
using namespace metal;
// 避免收缩为融合乘加，便于逐像素核对 CPU 参考实现。
#pragma clang fp contract(off)

// 与 DreamCore.hpp 的 Params 一致。两个坐标表保存位移，单位为像素。
struct Params {
  int width, height, cx, cy, speed, mode, shearX, shearY;
  int hyper, rebuild;
  float oldBlend, blend, step, decay;
};
struct MapPair { float2 a, b; };
inline int sine(device const int *table, int i, int speed) {
  int j = i & 65535;
  return j == 65535 ? speed : table[j];
}

inline float2 destination(int2 xy, constant Params &p, device const int *table) {
  if (p.mode == 5)
    return float2(0, (132 - min(p.speed, 131)) / 16.0f);
  int2 v = xy - int2(p.cx, p.cy);
  int x = v.x * 512 + p.shearX * v.y;
  int y = v.y * 512 + p.shearY * v.x;
  int s = p.speed * 16;
  if (p.hyper) {
    x += sine(table, -y, p.speed) / 2;
    y += sine(table, x, p.speed) / 2;
  }
  int dx = x / 512, dy = y / 512;
  int d = dx * dx + dy * dy;
  switch (p.mode) {
    case 1: s = s * (1024 + table[(-4 * d) & 65535] / 64) / 1024; break;
    case 2: s += (d * 4) >> 10; break;
    case 3: s -= (d * 4) >> 9; break;
    case 4: s -= (d * 4) >> 4; break;
    case 6:
      x += sine(table, d - y, p.speed) / 2;
      y += sine(table, x + d, p.speed) / 2;
      break;
    case 7:
      x += sine(table, d - y / 2, p.speed);
      y += sine(table, x / 2 + d, p.speed);
      s = 2048;
      break;
  }
  float scale = max(s, -3024) * (1.0f / 1048576.0f);
  float2 offset = float2(x, y) * scale - float2(v);
  if (all(offset == 0.0f))
    offset = float2(v.y > 0 ? 0.125f : -0.125f, v.x > 0 ? 0.125f : -0.125f);
  return offset;
}

kernel void feedback(texture2d<float, access::read> src [[texture(0)]],
                     texture2d<half, access::write> dst [[texture(1)]],
                     device uchar4 *layer [[buffer(0)]],
                     device uchar4 *output [[buffer(1)]],
                     device MapPair *maps [[buffer(2)]],
                     device const int *table [[buffer(3)]],
                     constant Params &p [[buffer(4)]],
                     uint2 tid [[thread_position_in_grid]]) {
  int2 xy = int2(tid);
  int i = xy.y * p.width + xy.x;
  MapPair m;
  if (p.rebuild == 2) {
    m.a = float2(0);
  } else {
    m = maps[i];
    if (p.rebuild) m.a += (m.b - m.a) * p.oldBlend;
  }
  if (p.rebuild) {
    m.b = destination(xy, p, table);
    maps[i] = m;
  }

  float2 q = float2(xy) + (m.a + (m.b - m.a) * p.blend) * p.step;
  int2 size = int2(p.width, p.height);
  float3 history = 0;
  // 首帧无历史。手动双线性插值，保留 FP32 权重，越界按黑色处理。
  if (p.rebuild != 2 && all(q >= 0.0f) && all(q <= float2(size - 1))) {
    uint2 pos = min(uint2(q), uint2(size - 2));
    float2 f = q - float2(pos);
    float3 a = src.read(pos).rgb;
    float3 b = src.read(pos + uint2(0, 1)).rgb;
    a += (src.read(pos + uint2(1, 0)).rgb - a) * f.x;
    b += (src.read(pos + uint2(1, 1)).rgb - b) * f.x;
    history = a + (b - a) * f.y;
  }
  float3 color = clamp(history * p.decay + float3(layer[i].zyx), 0.0f, 255.0f);
  // 写回时显式就近舍入为半精度，避免浮点纹理隐式截断造成累积偏暗。
  dst.write(half4(half3(color), 1.0h), tid);
  output[i] = uchar4(uchar3(color.zyx + 0.5f), 0);
  layer[i] = uchar4(0);
}
)MSL"
