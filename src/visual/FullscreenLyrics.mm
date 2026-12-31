#import "FullscreenLyrics.h"
#import "FontResolver.h"
#import "VisualController.h"
#import <CoreText/CoreText.h>
#include <simd/simd.h>
#include <algorithm>
#include <cmath>

namespace {
struct LyricQuad {
  simd_float4 rect, normal, highlight, effect;
};

simd_float4 color(NSString *hex) {
  NSColor *c = TTVisualColor(hex);
  return {float(c.redComponent),float(c.greenComponent),float(c.blueComponent),1};
}

id<MTLTexture> maskTexture(id<MTLDevice> device, int width, int height, const void *bytes) {
  auto desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR8Unorm
    width:width height:height mipmapped:NO];
  desc.storageMode = MTLStorageModeShared;
  auto mask = [device newTextureWithDescriptor:desc];
  [mask replaceRegion:MTLRegionMake2D(0,0,width,height) mipmapLevel:0 withBytes:bytes bytesPerRow:width];
  return mask;
}

// 仅新出现的行需要整形并生成灰度字形。颜色、进度和边缘渐隐由 GPU 处理。
id<MTLTexture> makeLine(id<MTLDevice> device, NSString *text, NSFont *font,
                        CGFloat width, int align, bool fit) {
  NSAttributedString *string = [[NSAttributedString alloc] initWithString:text
    attributes:@{NSFontAttributeName:font, NSForegroundColorAttributeName:NSColor.whiteColor}];
  CTLineRef line = CTLineCreateWithAttributedString((__bridge CFAttributedStringRef)string);
  CGFloat ascent, descent;
  CGFloat advance = CTLineGetTypographicBounds(line,&ascent,&descent,nullptr);
  CGFloat scale = fit && advance > width ? width / advance * .98 : 1;
  CGFloat drawn = advance * scale;
  int w = std::max(1,int(std::ceil(std::min(drawn,width))))+4;
  // 只沿滚动方向保存双倍采样，横向尺寸和卡拉 OK 分界保持不变。
  int h = 2*(std::max(1,int(std::ceil((ascent+descent)*scale)))+4);
  std::vector<uint8_t> pixels(w*h);
  auto space = CGColorSpaceCreateDeviceGray();
  auto ctx = CGBitmapContextCreate(pixels.data(),w,h,8,w,space,kCGImageAlphaNone);
  CGColorSpaceRelease(space);
  if (!ctx) {
    CFRelease(line);
    return nil;
  }
  CGContextSetShouldSmoothFonts(ctx,false);
  CGContextSetShouldAntialias(ctx,true);
  CGFloat left = 2 + std::min<CGFloat>(0,width-drawn)*align*.5;
  CGContextScaleCTM(ctx,1,2);
  CGContextTranslateCTM(ctx,left,2+descent*scale);
  CGContextScaleCTM(ctx,scale,scale);
  CGContextSetTextPosition(ctx,0,0);
  CTLineDraw(line,ctx);
  CGContextRelease(ctx);
  CFRelease(line);
  return maskTexture(device,w,h,pixels.data());
}
}

@implementation FullscreenLyrics {
  std::shared_ptr<const lyrics::Timeline> _timeline;
  NSCache<NSString *,id<MTLTexture>> *_masks;
  id<MTLTexture> _white;
  NSFont *_font;
  CGFloat _maskWidth, _rowHeight;
  int _align;
  BOOL _fit;
  simd_float4 _text, _highlight, _background;
  CGRect _hitRect;
  BOOL _tracking, _dragging;
  CGFloat _anchorY;
  double _scroll, _anchorRow;
  int64_t _target;
}

- (instancetype)init {
  if (!(self = [super init])) return nil;
  _masks = [NSCache new];
  _masks.totalCostLimit = 24 * 1024 * 1024;
  _masks.countLimit = 256;
  return self;
}

- (void)setOptions:(NSDictionary *)options {
  if ([_options isEqual:options]) return;
  _options = [options copy];
  _text = color(options[@"lyric_color_text"]);
  _highlight = color(options[@"lyric_color_hilight"]);
  _background = color(options[@"lyric_color_bg"]);
  _align = std::clamp([options[@"lyric_align"] intValue],0,2);
  _fit = [options[@"lyric_auto_font"] boolValue];
  _font = nil;
  [_masks removeAllObjects];
}

- (void)setTimeline:(std::shared_ptr<const lyrics::Timeline>)timeline {
  _timeline = std::move(timeline);
  [self cancelDrag];
  [_masks removeAllObjects];
}

- (void)beginDragAt:(CGPoint)point {
  _tracking = _timeline && !_timeline->lines.empty() && !_transparent &&
    CGRectContainsPoint(_hitRect,point);
  _anchorY = point.y;
  _anchorRow = _scroll;
}

- (BOOL)dragTo:(CGPoint)point {
  if (!_tracking || (!_dragging && std::abs(point.y-_anchorY) <= 3)) return NO;
  _dragging = YES;
  _scroll = std::clamp(_anchorRow - (point.y-_anchorY)/_rowHeight,0.,double(_timeline->lines.size()-1));
  _target = _timeline->seek(_scroll,_durationMs);
  return YES;
}

- (int64_t)endDrag {
  int64_t result = _dragging ? _target : -1;
  [self cancelDrag];
  return result;
}
- (void)cancelDrag { _tracking = _dragging = NO; }

- (void)encode:(id<MTLRenderCommandEncoder>)encoder pipeline:(id<MTLRenderPipelineState>)pipeline
          rect:(CGRect)rect scale:(CGFloat)scale overlapping:(BOOL)overlap {
  if (CGRectIsEmpty(rect)) return;
  auto device = encoder.device;
  if (!_white) {
    uint8_t white = 255;
    _white = maskTexture(device,1,1,&white);
  }
  CGFloat w = rect.size.width, h = rect.size.height;
  _hitRect = CGRectMake(rect.origin.x/scale,rect.origin.y/scale,w/scale,h/scale);
  [encoder setViewport:MTLViewport{rect.origin.x,rect.origin.y,w,h,0,1}];
  [encoder setScissorRect:MTLScissorRect{NSUInteger(rect.origin.x),NSUInteger(rect.origin.y),NSUInteger(w),NSUInteger(h)}];
  [encoder setRenderPipelineState:pipeline];
  auto quad = [&](id<MTLTexture> mask, CGFloat x, CGFloat y, CGFloat width, CGFloat height,
                  simd_float4 base, simd_float4 hi, float progress, float fade) {
    if (!mask) return;
    LyricQuad q{{float(x/w),float(y/h),float(width/w),float(height/h)},base,hi,{progress,fade,0,0}};
    [encoder setVertexBytes:&q length:sizeof(q) atIndex:0];
    [encoder setFragmentBytes:&q length:sizeof(q) atIndex:0];
    [encoder setFragmentTexture:mask atIndex:0];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
  };
  if (!overlap && !_transparent) quad(_white,0,0,w,h,_background,_background,0,0);

  CGFloat base = std::clamp([_options[@"lyric_font_size"] intValue],12,96);
  // 只对行距取整。所有行共用同一个连续滚动偏移，拖动按同样的行距换算。
  CGFloat row = round((base*1.38 + std::clamp([_options[@"lyric_line_space"] intValue],0,64))*scale);
  _rowHeight = row/scale;
  CGFloat pad = std::max(2.,w*.04);
  CGFloat fontSize = base*scale;
  CGFloat usable = std::clamp(w-2*pad,1.,16380.);
  if (!_font || _maskWidth != usable || std::abs(_font.pointSize-fontSize) > .001) {
    _font = TTFontFromFamilyList(_options[@"lyric_font_family"],fontSize);
    _maskWidth = usable;
    [_masks removeAllObjects];
  }
  auto line = [&](NSString *text, CGFloat center, simd_float4 normal, float progress, float fade) {
    if (!text.length) return;
    id<MTLTexture> mask = [_masks objectForKey:text];
    if (!mask) {
      mask = makeLine(device,text,_font,usable,_align,_fit);
      if (!mask) return;
      [_masks setObject:mask forKey:text cost:mask.width*mask.height];
    }
    CGFloat width = mask.width, height = mask.height*.5;
    CGFloat x = pad + (w-2*pad-(width-4))*_align*.5 - 2;
    float split = progress > 0 ? (2+progress*(mask.width-4))/mask.width : 0;
    quad(mask,round(x),center-height*.5,width,height,normal,_highlight,split,fade);
  };
  if (!_timeline || _timeline->lines.empty()) {
    line(_fallback,h*.5,_text,0,0);
    return;
  }
  const auto &timeline = *_timeline;
  auto current = timeline.at(_positionMs,_durationMs);
  if (!_dragging) _scroll = current.row();
  int active = _dragging ? int(std::lround(_scroll)) : current.index;
  bool karaoke = !_dragging && [_options[@"lyric_karaoke"] boolValue];
  bool transition = !_dragging && [_options[@"lyric_fade_current"] boolValue];
  int fade = std::clamp([_options[@"lyric_fade_mode"] intValue],0,3);
  int first = std::max(0,int(std::floor(_scroll-h*.5/row)));
  int last = std::min(int(timeline.lines.size())-1,int(std::ceil(_scroll+h*.5/row)));
  CGFloat firstCenter = h*.5+(first-_scroll)*row;
  int64_t query = _positionMs + timeline.offset;
  for (int i=first; i<=last; ++i) {
    float amount = 0, progress = 0;
    if (i == active) {
      if (karaoke) progress = current.progress;
      else amount = 1;
    } else if (transition && active >= 0) {
      if (i == active-1) amount = 1-std::clamp((query-timeline.lines[active].start)/500.f,0.f,1.f);
      if (!karaoke && i == active+1)
        amount = 1-std::clamp((timeline.end(active,_durationMs)-query)/500.f,0.f,1.f);
    }
    line(@(timeline.lines[i].text.c_str()),firstCenter+(i-first)*row,_text+(_highlight-_text)*amount,
         progress,fade ? float(1 << fade)/32 : 0);
  }
  if (_dragging) {
    quad(_white,0,h*.5,w,scale,_highlight,_highlight,0,0);
    auto seconds = _target/1000;
    NSString *stamp = [NSString stringWithFormat:@"%02lld:%02lld",seconds/60,seconds%60];
    quad(_white,0,h-row,w,row,simd_float4{0,0,0,.78f},_highlight,0,0);
    line(stamp,h-row*.5,_highlight,0,0);
  }
}
@end
