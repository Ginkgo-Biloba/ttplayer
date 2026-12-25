#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace tt::core {

template <typename T>
struct PointT {
  T x = T{};
  T y = T{};
};

template <typename T>
struct SizeT {
  T width = T{};
  T height = T{};
};

template <typename T>
struct RectT {
  T x = T{};
  T y = T{};
  T width = T{};
  T height = T{};

  T left() const { return x; }
  T top() const { return y; }
  T right() const { return x + width; }
  T bottom() const { return y + height; }
  bool empty() const { return width <= T{} || height <= T{}; }

  bool contains(PointT<T> pt) const {
    if (empty())
      return false;
    return pt.x >= x && pt.x < right() && pt.y >= y && pt.y < bottom();
  }

  RectT<T> intersected(RectT<T> const& other) const {
    T const l = std::max(left(), other.left());
    T const t = std::max(top(), other.top());
    T const r = std::min(right(), other.right());
    T const b = std::min(bottom(), other.bottom());
    if (r <= l || b <= t)
      return {};
    return {l, t, r - l, b - t};
  }
};

using PointI = PointT<int>;
using PointF = PointT<float>;
using SizeI = SizeT<int>;
using SizeF = SizeT<float>;
using RectI = RectT<int>;
using RectF = RectT<float>;

struct InsetsI {
  int left = 0;
  int top = 0;
  int right = 0;
  int bottom = 0;
};

struct NinePatchPair {
  RectI src;
  RectI dst;
};

struct ScaleTransform {
  int dpi = 96;
  float user_scale = 1.0f;

  float totalScale() const {
    float const safe_dpi = dpi > 0 ? static_cast<float>(dpi) : 96.0f;
    float const safe_user = user_scale > 0.0f ? user_scale : 1.0f;
    return (safe_dpi / 96.0f) * safe_user;
  }

  int designToPixel(int coord) const {
    return static_cast<int>(std::lround(static_cast<double>(coord) * totalScale()));
  }

  RectI designToPixel(RectI const& rect) const {
    int const l = designToPixel(rect.left());
    int const t = designToPixel(rect.top());
    int const r = designToPixel(rect.right());
    int const b = designToPixel(rect.bottom());
    return {l, t, std::max(0, r - l), std::max(0, b - t)};
  }

  PointF pixelToDesign(PointI pt) const {
    float const s = totalScale();
    if (s <= 0.0f)
      return {static_cast<float>(pt.x), static_cast<float>(pt.y)};
    return {static_cast<float>(pt.x) / s, static_cast<float>(pt.y) / s};
  }
};

// Computes 9-patch source/destination slices with shared-edge rounding (no 1px seams)
std::array<NinePatchPair, 9> computeNinePatch(
    RectI const& src_bounds,
    RectI const& dst_bounds,
    InsetsI const& insets);

} // namespace tt::core
