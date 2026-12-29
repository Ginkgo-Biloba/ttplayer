#pragma once
#import <AppKit/AppKit.h>

// 与 NSCursorFrameResizePosition 的方向位相同，兼容 macOS 14。
enum PanelEdge : unsigned {
  PanelTop = 1, PanelLeft = 2, PanelBottom = 4, PanelRight = 8
};

@interface PanelDrag : NSObject
- (instancetype)initWithSource:(NSWindow *)source anchor:(NSPoint)anchor
                       windows:(NSArray<NSWindow *> *)windows distance:(NSInteger)distance
                         edges:(unsigned)edges minimum:(NSSize)minimum;
- (void)moveTo:(NSPoint)point;
- (void)moveWithEvent:(NSEvent *)event;
@end

#include <span>
namespace panelLayout {
// XML 以主屏左上角为原点，AppKit 以主屏左下角为原点。
NSRect decode(NSString *text, CGFloat primaryTop);
NSString *encode(NSRect rect, CGFloat primaryTop);
NSSize restoredSize(NSRect rect, NSSize minimum, std::span<const NSRect> areas);
void rescale(std::span<NSRect> frames, std::span<const NSSize> sizes, CGFloat ratio);
void recover(std::span<NSRect> frames, std::span<const NSRect> areas, CGFloat snap);
}
