#pragma once
#import <Metal/Metal.h>
#import <CoreGraphics/CoreGraphics.h>
#include "Lyrics.hpp"
#include <memory>

@interface FullscreenLyrics : NSObject
@property(nonatomic,copy) NSDictionary *options;
@property(nonatomic,copy) NSString *fallback;
@property(nonatomic) int64_t positionMs, durationMs;
@property(nonatomic) BOOL transparent;
- (void)setTimeline:(std::shared_ptr<const lyrics::Timeline>)timeline;
- (void)encode:(id<MTLRenderCommandEncoder>)encoder pipeline:(id<MTLRenderPipelineState>)pipeline
          rect:(CGRect)rect scale:(CGFloat)scale overlapping:(BOOL)overlap;
// 鼠标坐标使用视图左上角为原点的逻辑点。
- (void)beginDragAt:(CGPoint)point;
- (BOOL)dragTo:(CGPoint)point;
- (int64_t)endDrag;
- (void)cancelDrag;
@end
