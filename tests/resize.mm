#import "AppearanceSettings.h"
#import "PanelDrag.h"
#import "Playback.h"
#import "PlaylistView.h"
#import "SkinController.h"
#import "SkinPanel.h"
#include <filesystem>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { NSLog(@"失败，第 %d 行：%s", __LINE__, #x); return 1; } } while (0)

// 使用真实窗口坐标和视图命中测试，不向系统投递鼠标事件。
static bool resize(SkinPanel *panel, unsigned edges, CGFloat dx, CGFloat dy) {
  NSWindow *window = panel.window;
  NSPoint local = NSMakePoint(edges & PanelLeft ? 2 : edges & PanelRight ? NSWidth(panel.bounds) - 2 : NSMidX(panel.bounds),
                              edges & PanelTop ? 2 : edges & PanelBottom ? NSHeight(panel.bounds) - 2 : NSMidY(panel.bounds));
  if ([panel resizeEdgesAt:local] != edges ||
      [panel hitTest:[panel convertPoint:local toView:panel.superview]] != panel) return false;
  NSPoint anchor = [window convertPointToScreen:[panel convertPoint:local toView:nil]];
  auto send = [&](NSEventType type, CGFloat fraction) {
    NSPoint cursor = NSMakePoint(anchor.x + dx * fraction, anchor.y + dy * fraction);
    NSEvent *event = [NSEvent mouseEventWithType:type location:[window convertPointFromScreen:cursor]
      modifierFlags:0 timestamp:0 windowNumber:window.windowNumber context:nil eventNumber:1 clickCount:1 pressure:1];
    if (type == NSEventTypeLeftMouseDown) [panel mouseDown:event];
    else if (type == NSEventTypeLeftMouseDragged) [panel mouseDragged:event];
    else [panel mouseUp:event];
  };
  send(NSEventTypeLeftMouseDown, 0);
  send(NSEventTypeLeftMouseDragged, .5);
  send(NSEventTypeLeftMouseDragged, 1);
  send(NSEventTypeLeftMouseUp, 1);
  return NSEqualSizes(window.frame.size, panel.frame.size);
}

static bool preview(SkinPanel *panel, NSString *name) {
  NSBitmapImageRep *bitmap = [panel bitmapImageRepForCachingDisplayInRect:panel.bounds];
  [panel cacheDisplayInRect:panel.bounds toBitmapImageRep:bitmap];
  if (!bitmap.bitmapData) return false;
  NSString *folder = NSProcessInfo.processInfo.environment[@"TT_SKIN_PREVIEWS"];
  if (!folder.length) return true;
  NSString *file = [folder stringByAppendingPathComponent:[name stringByAppendingString:@".png"]];
  return [[bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:file atomically:YES];
}

static int test(NSURL *data, NSURL *resources, NSString *name) {
  auto start = [&] {
    return [[SkinController alloc] initWithData:data resources:resources
      settings:[[AppearanceSettings alloc] initWithDirectory:data] playback:[[Playback alloc] initSilent:YES]];
  };
  auto controller = start();
  CHECK(controller && [controller selectSkin:name]);
  AppearanceSettings *settings = [[AppearanceSettings alloc] initWithDirectory:data];
  CHECK([settings saveValues:@{@"Snap_Windows":@10} inSection:@"General"]);
  NSWindow *host = controller.window;
  NSWindow *list = [controller windowForRole:@"playlist"];
  NSWindow *lyrics = [controller windowForRole:@"lyric"];
  NSWindow *equalizer = [controller windowForRole:@"equalizer"];
  NSRect work = host.screen.visibleFrame;
  CGFloat x = NSMinX(work) + 80, top = NSMaxY(work) - 70;
  for (NSWindow *window in @[host, list, lyrics, equalizer]) {
    window.alphaValue = 0;
    window.ignoresMouseEvents = YES;
    [window orderFront:nil];
  }
  [host setFrameOrigin:NSMakePoint(x, top - NSHeight(host.frame))];
  [list setFrameOrigin:NSMakePoint(x, NSMinY(host.frame) - NSHeight(list.frame))];
  [lyrics setFrameOrigin:NSMakePoint(x + 520, top - NSHeight(lyrics.frame))];
  [equalizer setFrameOrigin:NSMakePoint(x + 520, top - 390)];
  CHECK(![(SkinPanel *)host.contentView resizeEdgesAt:NSMakePoint(1, 2)]);
  CHECK(![(SkinPanel *)equalizer.contentView resizeEdgesAt:NSMakePoint(1, 2)]);
  NSRect initialMain = host.frame, initialEQ = equalizer.frame;
  // 同一批鼠标事件入队后才搬动窗口，递送时窗口原点可能已经变化。
  SkinPanel *main = (SkinPanel *)host.contentView;
  NSPoint anchor = [main convertPoint:NSMakePoint(120, 10) toView:nil];
  auto event = [&](NSEventType type, CGFloat dx) {
    NSEvent *input = [NSEvent mouseEventWithType:type location:NSMakePoint(anchor.x + dx, anchor.y)
      modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:host.windowNumber
      context:nil eventNumber:1 clickCount:1 pressure:1];
    // 合成 NSEvent 会延迟换算屏幕坐标，先锁定采样位置。
    CGEventRef captured = CGEventCreateCopy(input.CGEvent);
    NSEvent *result = [NSEvent eventWithCGEvent:captured];
    CFRelease(captured);
    return result;
  };
  [main mouseDown:event(NSEventTypeLeftMouseDown, 0)];
  NSEvent *first = event(NSEventTypeLeftMouseDragged, 10);
  NSEvent *second = event(NSEventTypeLeftMouseDragged, 20);
  NSEvent *end = event(NSEventTypeLeftMouseUp, 23);
  [main mouseDragged:first];
  [main mouseDragged:second];
  CHECK(NSEqualRects(host.frame, NSOffsetRect(initialMain, 20, 0)));
  [main mouseUp:end];
  CHECK(NSEqualRects(host.frame, NSOffsetRect(initialMain, 23, 0)));
  [host setFrameOrigin:initialMain.origin];
  SkinPanel *playlist = (SkinPanel *)list.contentView;
  SkinPanel *lyric = (SkinPanel *)lyrics.contentView;
  for (SkinPanel *panel in @[playlist, lyric]) {
    NSWindow *window = panel.window;
    NSRect initial = window.frame;
    CHECK([panel resizeEdgesAt:NSMakePoint(7, 1)] == (PanelTop | PanelLeft));
    CHECK([panel resizeEdgesAt:NSMakePoint(7, 7)] == 0);
    unsigned handles[] = {PanelTop, PanelRight, PanelBottom, PanelLeft, PanelTop | PanelLeft,
                          PanelTop | PanelRight, PanelBottom | PanelRight, PanelBottom | PanelLeft};
    for (unsigned edges : handles) {
      CGFloat dx = edges & PanelLeft ? -23 : 23;
      CGFloat dy = edges & PanelTop ? 31 : -31;
      CHECK(resize(panel, edges, dx, dy));
      NSRect changed = window.frame;
      CHECK(NSMinX(changed) == NSMinX(initial) - (edges & PanelLeft ? 23 : 0));
      CHECK(NSMaxX(changed) == NSMaxX(initial) + (edges & PanelRight ? 23 : 0));
      CHECK(NSMinY(changed) == NSMinY(initial) - (edges & PanelBottom ? 31 : 0));
      CHECK(NSMaxY(changed) == NSMaxY(initial) + (edges & PanelTop ? 31 : 0));
      CHECK(resize(panel, edges, -dx, -dy) && NSEqualRects(initial, window.frame));
    }
    CHECK(resize(panel, PanelLeft | PanelTop, 800, -800));
    CHECK(NSEqualSizes(window.frame.size, panel.minimumPanelSize));
    CHECK(NSMaxX(window.frame) == NSMaxX(initial) && NSMinY(window.frame) == NSMinY(initial));
    [window setFrame:initial display:NO];
  }

  auto before = controller.playlistView;
  NSRect listOrigin = list.frame;
  CGFloat font = before.listFont.pointSize;
  for (NSInteger scale : {125, 150, 175, 100}) {
    controller.skinScalePercent = scale;
    CHECK(NSWidth(host.frame) == round(NSWidth(initialMain) * scale / 100.));
    CHECK(NSMaxY(list.frame) == NSMinY(host.frame) && NSMinX(list.frame) == NSMinX(host.frame));
    CHECK(NSWidth(list.frame) == round(NSWidth(listOrigin) * scale / 100.));
    CHECK(fabs(NSWidth(main.bounds) - NSWidth(initialMain)) < .001);
    CHECK(fabs(NSHeight(main.bounds) - NSHeight(initialMain)) < .001);
    CHECK(before == controller.playlistView && before.listFont.pointSize == font);
    CHECK(fabs([before convertSize:NSMakeSize(10, 10) toView:nil].width - 10) < .001);
    CHECK(NSEqualRects(before.frame, playlist.listBounds));
    NSRect bar = [playlist frameForControl:@"toolbar"];
    CHECK(NSEqualRects(playlist.subviews.lastObject.frame, bar));
    NSPoint mid = [playlist convertPoint:NSMakePoint(NSMidX(bar), NSMidY(bar)) toView:playlist.superview];
    CHECK([playlist hitTest:mid] == playlist.subviews.lastObject);
    if (scale == 175) {
      auto scaled = start();
      CHECK(scaled.skinScalePercent == scale && NSEqualRects(scaled.window.frame, host.frame));
      CHECK(NSEqualRects([scaled windowForRole:@"playlist"].frame, list.frame));
      CHECK(fabs([scaled.playlistView convertSize:NSMakeSize(10, 10) toView:nil].width - 10) < .001);
      [scaled.window close];
    }
  }
  CHECK(NSEqualRects(list.frame, listOrigin) && NSEqualRects(host.frame, initialMain));
  CHECK(NSEqualRects(equalizer.frame, initialEQ));
  controller.skinScalePercent = 125;
  NSRect scaledList = list.frame;
  CHECK(resize(playlist, PanelRight | PanelBottom, 33, -29));
  CHECK(NSWidth(list.frame) == NSWidth(scaledList) + 33 && NSHeight(list.frame) == NSHeight(scaledList) + 29);
  CHECK(fabs([before convertSize:NSMakeSize(10, 10) toView:nil].width - 10) < .001);
  CHECK(resize(playlist, PanelRight | PanelBottom, -33, 29));
  controller.skinScalePercent = 100;
  CHECK(NSEqualRects(list.frame, listOrigin));
  NSRect table = before.frame, toolbar = [playlist frameForControl:@"toolbar"];
  NSRect close = [playlist frameForControl:@"close"], lyricArea = lyric.lyricBounds;
  NSRect lyricClose = [lyric frameForControl:@"close"];
  CHECK(resize(playlist, PanelRight | PanelBottom, 101, -93));
  CHECK(before == controller.playlistView && NSEqualRects(before.frame, playlist.listBounds));
  CHECK(NSWidth(before.frame) == NSWidth(table) + 101 && NSHeight(before.frame) == NSHeight(table) + 93);
  CHECK(NSMinX([playlist frameForControl:@"close"]) == NSMinX(close) + 101);
  NSRect bar = [playlist frameForControl:@"toolbar"];
  CHECK(NSMinY(bar) == NSMinY(toolbar) + (name.length ? 93 : 0));
  CHECK(NSEqualRects(playlist.subviews.lastObject.frame, bar));
  NSPoint buttonPoint = NSMakePoint(NSMidX(bar), NSMidY(bar));
  CHECK([playlist hitTest:[playlist convertPoint:buttonPoint toView:playlist.superview]] == playlist.subviews.lastObject);
  CHECK(resize(lyric, PanelRight | PanelBottom, 40, -79));
  CHECK(NSMinX([lyric frameForControl:@"close"]) == NSMinX(lyricClose) + 40);
  CHECK(NSWidth(lyric.lyricBounds) == NSWidth(lyricArea) + 40);
  CHECK(NSHeight(lyric.lyricBounds) == NSHeight(lyricArea) + 79);
  CHECK(NSEqualRects(host.frame, initialMain) && NSEqualRects(equalizer.frame, initialEQ));
  for (SkinPanel *panel in @[playlist, lyric]) {
    NSRect button = [panel frameForControl:@"close"];
    NSPoint center = NSMakePoint(NSMidX(button), NSMidY(button));
    CHECK(![panel resizeEdgesAt:center] && [[panel controlAt:center] isEqual:@"close"]);
  }
  NSString *skin = name.length ? @"TT601" : @"内置";
  CHECK(preview(playlist, [skin stringByAppendingString:@"列表调整尺寸"]));
  CHECK(preview(lyric, [skin stringByAppendingString:@"歌词调整尺寸"]));
  auto restored = start();
  CHECK(NSEqualRects([restored windowForRole:@"playlist"].frame, list.frame));
  CHECK(NSEqualRects([restored windowForRole:@"lyric"].frame, lyrics.frame));
  CHECK(NSEqualRects([(SkinPanel *)[restored windowForRole:@"lyric"].contentView frameForControl:@"close"],
                     [lyric frameForControl:@"close"]));
  CHECK(NSEqualRects(restored.playlistView.frame, before.frame));
  [restored.window close];

  CHECK([settings saveValues:@{@"Snap_Windows":@65546} inSection:@"General"]);
  NSRect fixed = list.frame, target = lyrics.frame;
  CGFloat gap = NSMinX(target) - NSMaxX(fixed);
  CHECK(resize(playlist, PanelRight, gap - 11, 15));
  CHECK(NSMaxX(list.frame) == NSMinX(target) - 11);
  CHECK(resize(playlist, PanelRight, 1, 0));
  CHECK(NSMaxX(list.frame) == NSMinX(target) && NSEqualRects(lyrics.frame, target));
  CHECK(NSMinX(list.frame) == NSMinX(fixed) && NSMinY(list.frame) == NSMinY(fixed));
  CHECK(resize(playlist, PanelLeft, NSMinX(work) - NSMinX(list.frame) + 5, 0));
  CHECK(NSMinX(list.frame) == NSMinX(work) && NSMaxX(list.frame) == NSMinX(target));
  CHECK(resize(lyric, PanelBottom, 0, NSMaxY(equalizer.frame) - NSMinY(lyrics.frame) + 5));
  CHECK(NSMinY(lyrics.frame) == NSMaxY(equalizer.frame) && NSEqualRects(equalizer.frame, initialEQ));

  NSRect normal = lyrics.frame, connected = list.frame;
  SkinPanel *player = (SkinPanel *)host.contentView;
  PanelDrag *group = [player.delegate beginDrag:player at:NSZeroPoint edges:0];
  if (getenv("TT_DRAG_TIMING")) {
    for (SkinPanel *source in @[player, lyric]) {
      PanelDrag *motion = [source.delegate beginDrag:source at:NSZeroPoint edges:0];
      double total = 0, worst = 0;
      for (int i = 0; i < 480; ++i) @autoreleasepool {
        CGFloat delta = 20 + abs(i % 80 - 40);
        double start = CFAbsoluteTimeGetCurrent();
        [motion moveTo:NSMakePoint(delta, -delta)];
        double cost = (CFAbsoluteTimeGetCurrent() - start) * 1000;
        worst = MAX(worst, cost);
        total += cost;
      }
      [motion moveTo:NSZeroPoint];
      NSLog(@"%@ %@，480 次移窗平均 %.3f 毫秒，最慢 %.3f 毫秒", skin, source == player ? @"四窗" : @"单窗",
            total / 480, worst);
    }
  }
  [group moveTo:NSMakePoint(18, -12)];
  CHECK(NSEqualRects(list.frame, NSOffsetRect(connected, 18, -12)));
  CHECK(NSEqualRects(lyrics.frame, NSOffsetRect(normal, 18, -12)));
  CHECK(NSEqualRects(equalizer.frame, NSOffsetRect(initialEQ, 18, -12)));
  [group moveTo:NSZeroPoint];
  [player.delegate finishPanelDrag];
  [player.delegate panel:player activate:@"minimode"];
  SkinPanel *mini = (SkinPanel *)lyrics.contentView;
  CHECK(NSHeight(lyrics.frame) == NSHeight(host.frame) && NSWidth(lyrics.frame) == 200);
  CHECK([mini resizeEdgesAt:NSMakePoint(2, 1)] == 0);
  CHECK(resize(mini, PanelRight, 52, 45));
  CHECK(NSWidth(lyrics.frame) == 252 && NSHeight(lyrics.frame) == NSHeight(host.frame));
  auto miniRestored = start();
  CHECK(NSEqualRects([miniRestored windowForRole:@"lyric"].frame, lyrics.frame));
  CHECK(NSEqualSizes([miniRestored windowForRole:@"lyric"].contentView.bounds.size, lyrics.frame.size));
  [miniRestored.window close];
  controller.skinScalePercent = 150;
  CHECK(NSWidth(lyrics.frame) == 378 && NSHeight(lyrics.frame) == NSHeight(host.frame));
  CHECK(NSMaxX(host.frame) == NSMinX(lyrics.frame));
  controller.skinScalePercent = 100;
  player = (SkinPanel *)host.contentView;
  [player.delegate panel:player activate:@"minimode"];
  CHECK(lyrics.contentView == lyric && NSEqualRects(lyrics.frame, normal));
  for (NSInteger scale : {200, 250, 100}) {
    controller.skinScalePercent = scale;
    CHECK(NSWidth(host.frame) == round(NSWidth(initialMain) * scale / 100.));
    CHECK(fabs([before convertSize:NSMakeSize(10, 10) toView:nil].width - 10) < .001);
    CHECK(NSWidth(list.frame) >= playlist.scaledMinimumSize.width);
    CHECK(NSHeight(list.frame) >= playlist.scaledMinimumSize.height);
  }
  CHECK(NSEqualRects(list.frame, connected) && NSEqualRects(lyrics.frame, normal));
  [host close];
  [settings savePlayerValue:137 field:@"SkinScale"];
  auto legacy = start();
  CHECK(legacy.skinScalePercent == 125);
  CHECK(NSWidth(legacy.window.frame) == round(NSWidth(initialMain) * 1.25));
  legacy.skinScalePercent = 100;
  [legacy.window close];
  return 0;
}

int main(int argc, char **argv) {
  @autoreleasepool {
    CHECK(argc == 4);
    [NSApplication.sharedApplication setActivationPolicy:NSApplicationActivationPolicyProhibited];
    namespace fs = std::filesystem;
    auto pattern = (fs::path(argv[1]) / "resize.XXXXXX").string();
    CHECK(mkdtemp(pattern.data()));
    fs::path root(pattern);
    fs::create_directory(root / "Skin");
    NSURL *data = [NSURL fileURLWithPath:@(root.c_str()) isDirectory:YES];
    NSURL *resources = [NSURL fileURLWithPath:@(argv[2]) isDirectory:YES];
    CHECK(test(data, resources, @"") == 0);
    const auto tt601 = fs::path(argv[3]) / "TT601 for 5.0.1.skn";
    if (fs::exists(tt601)) {
      fs::copy_file(tt601, root / "Skin" / tt601.filename());
      CHECK(test(data, resources, @(tt601.filename().c_str())) == 0);
      auto settings = [[AppearanceSettings alloc] initWithDirectory:data];
      auto controller = [[SkinController alloc] initWithData:data resources:resources
        settings:settings playback:[[Playback alloc] initSilent:YES]];
      NSSize listSize = [controller windowForRole:@"playlist"].frame.size;
      CHECK([controller selectSkin:@""]);
      controller.skinScalePercent = 125;
      CHECK([controller selectSkin:@(tt601.filename().c_str())]);
      CHECK(NSWidth(controller.window.frame) == 420);
      CHECK(NSWidth([controller windowForRole:@"playlist"].frame) == round(listSize.width * 1.25));
      CHECK([settings playerValue:@"LayoutScale" fallback:0] == 125);
      [controller.window close];
    }
    fs::remove_all(root);
  }
}
