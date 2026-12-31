#pragma once
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace lab {
constexpr int defaultMaxLogicalPixels = 480 * 270;

struct LogicalSize {
  int width, height;
};

// 只缩小逻辑画布。小窗口直接使用渲染尺寸，保持原有像素密度。
inline LogicalSize dreamHDSize(int width, int height,
                               int maxLogicalPixels = defaultMaxLogicalPixels) {
  if (width < 16 || height < 16 || width > 4096 || height > 4096)
    throw std::invalid_argument("渲染宽高必须在 16 至 4096 之间。");
  if (maxLogicalPixels < 16 * 16 || maxLogicalPixels > 4096 * 4096)
    throw std::invalid_argument("最大逻辑像素数必须在 256 至 16777216 之间。");
  if (width * height <= maxLogicalPixels)
    return {width, height};

  const float scale = std::sqrt(float(maxLogicalPixels) / (width * height));
  const float x = std::max(width, height) * scale;
  const float y = std::min(width, height) * scale;
  int longer = int(std::lround(x));
  int shorter = std::max(16, int(std::lround(y)));
  if (longer * shorter > maxLogicalPixels) {
    // 四舍五入可能超限。极窄画布还需为短边保留至少 16 个像素。
    shorter = std::max(16, int(y));
    longer = std::min(int(x), maxLogicalPixels / shorter);
  }
  return width >= height ? LogicalSize{longer, shorter} : LogicalSize{shorter, longer};
}
} // namespace lab
