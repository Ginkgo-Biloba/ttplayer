#pragma once
#import <AppKit/AppKit.h>
#import <MetalKit/MetalKit.h>
#include <simd/simd.h>
#include <vector>
#include <algorithm>
#include <cmath>

namespace visual {
inline constexpr int pixels[] = {380*240,480*270,480*360,640*360,640*480,960*540,960*720};

struct Frame {
  int mode = 2, logicalPixels = pixels[5], fade = 2;
  float width = 6, dt = 1.f / 30;
  bool paused = false, playing = false;
  simd_float4 peak{}, top{}, mid{}, bottom{}, wave{};
  std::vector<float> samples, bars, peaks;
};

struct Layout {
  int content = 2, position = 0, lyricPercent = 100, renderPercent = 100;
};

// 输入和输出均为左上原点的物理像素。先分屏，再按视觉区长边等比缩小。
inline CGRect region(int content, int position, int percent, CGSize size) {
  if (content == 1) return CGRectZero;
  CGRect r = {CGPointZero, size};
  if (content != 3 || !position || percent >= 100) return r;
  double ratio = std::clamp(percent, 10, 100) / 100.;
  if (position <= 2) {
    if (position == 1) r.origin.y = round(size.height * ratio);
    r.size.height = position == 1 ? size.height - r.origin.y : round(size.height * (1 - ratio));
  } else {
    if (position == 3) r.origin.x = round(size.width * ratio);
    r.size.width = position == 3 ? size.width - r.origin.x : round(size.width * (1 - ratio));
  }
  return r;
}

inline CGRect lyricRegion(Layout layout, CGSize size) {
  if (layout.content == 2) return CGRectZero;
  CGRect full = {CGPointZero,size};
  if (layout.content != 3 || !layout.position || layout.lyricPercent >= 100) return full;
  CGRect image = region(3,layout.position,layout.lyricPercent,size);
  switch (layout.position) {
    case 1: return CGRectMake(0,0,size.width,CGRectGetMinY(image));
    case 2: return CGRectMake(0,CGRectGetMaxY(image),size.width,size.height-CGRectGetMaxY(image));
    case 3: return CGRectMake(0,0,CGRectGetMinX(image),size.height);
    default: return CGRectMake(CGRectGetMaxX(image),0,size.width-CGRectGetMaxX(image),size.height);
  }
}

inline CGSize renderSize(CGSize size, int percent) {
  if (size.width <= 0 || size.height <= 0) return CGSizeZero;
  double scale = std::min(1., std::max(std::clamp(percent, 5, 100) / 100.,
                                      10. / std::min(size.width, size.height)));
  return {round(size.width * scale), round(size.height * scale)};
}
}

@class FullscreenLyrics;
@interface MetalVisual : MTKView
@property(nonatomic,strong) FullscreenLyrics *lyrics;
@property(nonatomic) BOOL embedded;
- (void)presentFrame:(const visual::Frame &)frame layout:(visual::Layout)layout cover:(id<MTLTexture>)cover;
- (id<MTLCommandBuffer>)encodeFrame:(const visual::Frame &)frame layout:(visual::Layout)layout
                              cover:(id<MTLTexture>)cover output:(id<MTLTexture>)output;
- (void)resetHistory;
@end
