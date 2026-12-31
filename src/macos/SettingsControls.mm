#import "SettingsControls.h"
#include <initializer_list>

namespace {
void fill(NSRect rect, NSColor *color) {
  [color setFill];
  NSRectFillUsingOperation(rect, NSCompositingOperationSourceOver);
}

void frame(NSRect rect, NSColor *color) {
  [color setStroke];
  [NSBezierPath strokeRect:NSInsetRect(rect, .5, .5)];
}

void text(NSString *title, NSRect rect, NSColor *color, BOOL centered, BOOL bold = NO) {
  NSMutableParagraphStyle *paragraph = [NSMutableParagraphStyle new];
  paragraph.alignment = centered ? NSTextAlignmentCenter : NSTextAlignmentLeft;
  paragraph.lineBreakMode = NSLineBreakByTruncatingTail;
  auto font = [NSFont systemFontOfSize:13 weight:bold ? NSFontWeightSemibold : NSFontWeightRegular];
  NSDictionary *style = @{NSFontAttributeName:font, NSForegroundColorAttributeName:color,
                          NSParagraphStyleAttributeName:paragraph};
  CGFloat h = ceil([title sizeWithAttributes:style].height);
  rect.origin.y += floor((NSHeight(rect) - h) / 2);
  rect.size.height = h;
  [title drawInRect:rect withAttributes:style];
}

void focus(NSControl *control) {
  if (control.window.keyWindow && control.window.firstResponder == control)
    frame(control.bounds, NSColor.keyboardFocusIndicatorColor);
}

NSColor *ink(NSControl *control) {
  return control.enabled ? NSColor.labelColor : NSColor.secondaryLabelColor;
}
}

@implementation SettingsFrame
- (BOOL)canBecomeKeyWindow { return YES; }
- (BOOL)canBecomeMainWindow { return YES; }
- (void)performClose:(id)sender { [self close]; }
- (void)cancelOperation:(id)sender { [self.windowController cancelOperation:sender]; }
- (BOOL)performKeyEquivalent:(NSEvent *)event {
  if ((event.modifierFlags & NSEventModifierFlagDeviceIndependentFlagsMask) == NSEventModifierFlagCommand) {
    NSString *key = event.charactersIgnoringModifiers.lowercaseString;
    id responder = self.firstResponder;
    SEL action = nil;
    if ([key isEqual:@"a"]) action = @selector(selectAll:);
    else if ([key isEqual:@"c"]) action = @selector(copy:);
    else if ([key isEqual:@"x"]) action = @selector(cut:);
    else if ([key isEqual:@"v"]) action = @selector(paste:);
    if (action && [responder tryToPerform:action with:nil]) return YES;
  }
  return [super performKeyEquivalent:event];
}
@end

@implementation SettingsTitleBar
- (BOOL)acceptsFirstMouse:(NSEvent *)event { return YES; }
- (BOOL)mouseDownCanMoveWindow { return NO; }
- (void)mouseDown:(NSEvent *)event { [self.window performWindowDragWithEvent:event]; }
- (void)drawRect:(NSRect)dirty {
  fill(self.bounds, NSColor.windowBackgroundColor);
  fill(NSMakeRect(0, 0, NSWidth(self.bounds), 1), NSColor.separatorColor);
  text(self.window.title, NSInsetRect(self.bounds, 10, 0), NSColor.labelColor, NO);
}
@end

@implementation SettingsButton
- (void)drawRect:(NSRect)dirty {
  fill(self.bounds, self.highlighted ? NSColor.selectedContentBackgroundColor : NSColor.controlBackgroundColor);
  frame(self.bounds, NSColor.separatorColor);
  text(self.title, self.bounds, self.highlighted ? NSColor.alternateSelectedControlTextColor : ink(self), YES);
  focus(self);
}
@end

@implementation SettingsCheck
- (BOOL)isFlipped { return YES; }
- (void)drawRect:(NSRect)dirty {
  CGFloat y = floor((NSHeight(self.bounds) - 14) / 2);
  NSRect box = NSMakeRect(1, y, 14, 14);
  BOOL selected = self.state == NSControlStateValueOn;
  BOOL accent = self.enabled && selected;
  fill(box, accent ? NSColor.controlAccentColor : NSColor.controlBackgroundColor);
  frame(box, self.enabled ? NSColor.secondaryLabelColor : NSColor.separatorColor);
  if (selected) {
    NSBezierPath *mark = [NSBezierPath bezierPath];
    mark.lineWidth = 1.7;
    [mark moveToPoint:NSMakePoint(3.5, y + 7)];
    [mark lineToPoint:NSMakePoint(7, y + 10.5)];
    [mark lineToPoint:NSMakePoint(12.5, y + 3)];
    [(accent ? NSColor.alternateSelectedControlTextColor : ink(self)) setStroke];
    [mark stroke];
  }
  text(self.title, NSMakeRect(20, 0, NSWidth(self.bounds) - 20, NSHeight(self.bounds)), ink(self), NO);
  focus(self);
}
@end

@implementation SettingsStepper
- (void)scrollWheel:(NSEvent *)event {
  if ([self.target isKindOfClass:NSTextField.class]) [self.target scrollWheel:event];
  else [super scrollWheel:event];
}

- (void)drawRect:(NSRect)dirty {
  fill(self.bounds, NSColor.controlBackgroundColor);
  frame(self.bounds, NSColor.separatorColor);
  CGFloat x = NSMidX(self.bounds), mid = NSMidY(self.bounds);
  fill(NSMakeRect(0, mid, NSWidth(self.bounds), 1), NSColor.separatorColor);
  for (int direction : {-1, 1}) {
    CGFloat dy = self.isFlipped ? -direction : direction;
    CGFloat y = mid + dy * mid / 2;
    NSBezierPath *arrow = [NSBezierPath bezierPath];
    [arrow moveToPoint:NSMakePoint(x - 3, y - dy)];
    [arrow lineToPoint:NSMakePoint(x, y + 2 * dy)];
    [arrow lineToPoint:NSMakePoint(x + 3, y - dy)];
    arrow.lineWidth = 1.4;
    [ink(self) setStroke];
    [arrow stroke];
  }
  focus(self);
}
@end

@implementation SettingsPopup
- (BOOL)isFlipped { return YES; }
- (void)drawRect:(NSRect)dirty {
  fill(self.bounds, NSColor.controlBackgroundColor);
  frame(self.bounds, NSColor.separatorColor);
  text(self.titleOfSelectedItem ?: @"", NSMakeRect(8, 0, NSWidth(self.bounds) - 31, NSHeight(self.bounds)),
       ink(self), NO);
  CGFloat x = NSWidth(self.bounds) - 13, y = floor(NSMidY(self.bounds));
  NSBezierPath *arrow = [NSBezierPath bezierPath];
  [arrow moveToPoint:NSMakePoint(x - 4, y - 2)];
  [arrow lineToPoint:NSMakePoint(x, y + 2)];
  [arrow lineToPoint:NSMakePoint(x + 4, y - 2)];
  arrow.lineWidth = 1.5;
  [ink(self) setStroke];
  [arrow stroke];
  focus(self);
}
@end

@implementation SettingsColor
- (void)mouseDown:(NSEvent *)event {
  if (!self.enabled) return;
  // 无边框色块默认用于拖放颜色。单击整个色块时独占系统拾色器。
  [self activate:YES];
  [NSColorPanel.sharedColorPanel orderFront:self];
}

- (void)drawRect:(NSRect)dirty {
  fill(self.bounds, self.color);
  if (_caption.length) {
    NSColor *rgb = [self.color colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
    CGFloat light = .299 * rgb.redComponent + .587 * rgb.greenComponent + .114 * rgb.blueComponent;
    text(_caption, self.bounds, light > .55 ? NSColor.blackColor : NSColor.whiteColor, YES);
  }
  frame(self.bounds, self.active ? NSColor.controlAccentColor : NSColor.separatorColor);
  focus(self);
}
@end

@implementation SettingsModes
- (void)drawRect:(NSRect)dirty {
  CGFloat x = 0;
  for (NSInteger i = 0; i < self.segmentCount; ++i) {
    CGFloat next = round(NSWidth(self.bounds) * (i + 1) / self.segmentCount);
    NSRect r = NSMakeRect(x, 0, next - x, NSHeight(self.bounds));
    BOOL selected = self.selectedSegment == i;
    fill(r, selected ? NSColor.controlAccentColor : NSColor.controlBackgroundColor);
    text([self labelForSegment:i], r, selected ? NSColor.alternateSelectedControlTextColor : ink(self), YES);
    if (i) fill(NSMakeRect(x, 0, 1, NSHeight(r)), NSColor.separatorColor);
    x = next;
  }
  frame(self.bounds, NSColor.separatorColor);
  focus(self);
}
@end
