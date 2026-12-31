#pragma once
#include "DreamHDSize.hpp"
#include <cstdint>
#include <memory>
#include <span>

namespace lab {
// 共享的逐帧参数。位移以像素计，混合、衰减与时间步长均为 FP32。
struct Params {
  int width, height, cx, cy, speed, mode, shearX, shearY;
  int hyper, rebuild;
  float oldBlend, blend, step, decay;
};
static_assert(sizeof(Params) == 56);

// 点和线共用带圆头的线段。坐标和光斑标准差都使用参考像素。
struct Stroke {
  float ax, ay, bx, by;
  uint32_t rgb;
  float sigma, gain, halo;
};
static_assert(sizeof(Stroke) == 32);

struct DreamFrame {
  Params params;
  // 点线由控制器持有，有效期至下一次 prepare 或控制器销毁。
  std::span<const Stroke> strokes;
};

class DreamCore {
public:
  DreamCore(int width, int height, int maxLogicalPixels);
  DreamCore(int width, int height, int maxLogicalPixels, uint32_t seed);
  ~DreamCore();

  const LogicalSize size;
  static void initSine(int *table);
  // 512 帧交错双声道，dt 为两帧之间的秒数。
  DreamFrame prepare(std::span<const float, 1024> pcm, float dt);

private:
  struct Impl;
  std::unique_ptr<Impl> impl;
};
} // namespace lab
