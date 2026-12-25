#include "core/geometry.hpp"

#include <algorithm>

namespace tt::core {

std::array<NinePatchPair, 9> computeNinePatch(
    RectI const& src_bounds,
    RectI const& dst_bounds,
    InsetsI const& insets) {
  int const sl = std::clamp(insets.left, 0, src_bounds.width);
  int const sr = std::clamp(insets.right, 0, src_bounds.width - sl);
  int const st = std::clamp(insets.top, 0, src_bounds.height);
  int const sb = std::clamp(insets.bottom, 0, src_bounds.height - st);

  int const dl = std::clamp(insets.left, 0, dst_bounds.width);
  int const dr = std::clamp(insets.right, 0, dst_bounds.width - dl);
  int const dt = std::clamp(insets.top, 0, dst_bounds.height);
  int const db = std::clamp(insets.bottom, 0, dst_bounds.height - dt);

  int const sx[4] = {
    src_bounds.x,
    src_bounds.x + sl,
    src_bounds.right() - sr,
    src_bounds.right()
  };
  int const sy[4] = {
    src_bounds.y,
    src_bounds.y + st,
    src_bounds.bottom() - sb,
    src_bounds.bottom()
  };
  int const dx[4] = {
    dst_bounds.x,
    dst_bounds.x + dl,
    dst_bounds.right() - dr,
    dst_bounds.right()
  };
  int const dy[4] = {
    dst_bounds.y,
    dst_bounds.y + dt,
    dst_bounds.bottom() - db,
    dst_bounds.bottom()
  };

  std::array<NinePatchPair, 9> result{};
  size_t idx = 0;
  for (int row = 0; row < 3; ++row) {
    for (int col = 0; col < 3; ++col) {
      result[idx].src = {sx[col], sy[row], sx[col + 1] - sx[col], sy[row + 1] - sy[row]};
      result[idx].dst = {dx[col], dy[row], dx[col + 1] - dx[col], dy[row + 1] - dy[row]};
      ++idx;
    }
  }
  return result;
}

} // namespace tt::core
