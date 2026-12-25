#include "core/geometry.hpp"

#include <cmath>
#include <cstdlib>

namespace tt::tests {

static void check(bool cond) {
  if (!cond)
    std::exit(1);
}

static void testScaleAndHit() {
  tt::core::ScaleTransform const xform{192, 1.0f};
  tt::core::RectI const design{0, 0, 327, 141};
  tt::core::RectI const px = xform.designToPixel(design);
  check(px.width == 654);
  check(px.height == 282);

  tt::core::PointF const back = xform.pixelToDesign({200, 100});
  check(std::fabs(back.x - 100.0f) < 0.01f);
  check(std::fabs(back.y - 50.0f) < 0.01f);

  tt::core::ScaleTransform const x150{144, 1.0f};
  tt::core::RectI const a{10, 10, 15, 20};
  tt::core::RectI const b{25, 10, 15, 20};
  tt::core::RectI const pa = x150.designToPixel(a);
  tt::core::RectI const pb = x150.designToPixel(b);
  check(pa.right() == pb.left());
}

static void testNinePatch() {
  tt::core::RectI const src{0, 0, 30, 30};
  tt::core::RectI const dst{10, 20, 100, 80};
  tt::core::InsetsI const insets{4, 5, 6, 7};
  auto const slices = tt::core::computeNinePatch(src, dst, insets);

  check(slices[0].dst.x == 10 && slices[0].dst.y == 20 && slices[0].dst.width == 4 && slices[0].dst.height == 5);
  check(slices[4].dst.x == 14 && slices[4].dst.y == 25 && slices[4].dst.width == 90 && slices[4].dst.height == 68);
  check(slices[8].dst.right() == 110 && slices[8].dst.bottom() == 100);
  check(slices[8].dst.width == 6 && slices[8].dst.height == 7);
}

} // namespace tt::tests

int main() {
  tt::tests::testScaleAndHit();
  tt::tests::testNinePatch();
  return 0;
}
