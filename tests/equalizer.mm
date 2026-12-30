#import "AppearanceSettings.h"
#import "Playback.h"
#import "SkinController.h"
#import "SkinPanel.h"
#include <filesystem>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { NSLog(@"失败，第 %d 行：%s", __LINE__, #x); return 1; } } while (0)

@interface SkinController (EqualizerTest)
- (NSMenu *)popupForResource:(NSInteger)resource;
@end

static NSPoint hitPoint(SkinPanel *panel, NSString *name) {
  NSRect rect = NSIntersectionRect(panel.bounds, [panel frameForControl:name]);
  NSPoint center = {floor(NSMidX(rect)), floor(NSMidY(rect))};
  if ([[panel controlAt:center] isEqual:name]) return center;
  for (NSInteger y = NSMinY(rect); y < NSMaxY(rect); ++y)
    for (NSInteger x = NSMinX(rect); x < NSMaxX(rect); ++x)
      if ([[panel controlAt:NSMakePoint(x, y)] isEqual:name])
        return NSMakePoint(x, y);
  return NSMakePoint(-1, -1);
}

static void click(NSView *view, NSPoint point) {
  NSWindow *window = view.window;
  NSPoint location = [view convertPoint:point toView:nil];
  for (NSEventType type : {NSEventTypeLeftMouseDown, NSEventTypeLeftMouseUp}) {
    NSEvent *event = [NSEvent mouseEventWithType:type location:location modifierFlags:0
      timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:window.windowNumber
      context:nil eventNumber:1 clickCount:1 pressure:1];
    type == NSEventTypeLeftMouseDown ? [view mouseDown:event] : [view mouseUp:event];
  }
}

static void drag(NSView *view, NSPoint start, NSPoint end) {
  NSWindow *window = view.window;
  auto event = [&](NSEventType type, NSPoint point) {
    return [NSEvent mouseEventWithType:type location:[view convertPoint:point toView:nil]
      modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime
      windowNumber:window.windowNumber context:nil eventNumber:1 clickCount:1 pressure:1];
  };
  [view mouseDown:event(NSEventTypeLeftMouseDown, start)];
  [view mouseDragged:event(NSEventTypeLeftMouseDragged, end)];
  [view mouseUp:event(NSEventTypeLeftMouseUp, end)];
}

static BOOL runMenu(NSMenu *menu, NSInteger tag) {
  [menu update];
  NSMenuItem *item = [menu itemWithTag:tag];
  return item && item.enabled && [NSApp sendAction:item.action to:item.target from:item];
}

int main(int argc, char **argv) {
  @autoreleasepool {
    CHECK(argc == 3);
    [NSApplication.sharedApplication setActivationPolicy:NSApplicationActivationPolicyProhibited];
    namespace fs = std::filesystem;
    auto pattern = (fs::path(argv[1]) / "equalizer.XXXXXX").string();
    CHECK(mkdtemp(pattern.data()));
    NSURL *data = [NSURL fileURLWithPath:@(pattern.c_str()) isDirectory:YES];
    NSURL *resources = [NSURL fileURLWithPath:@(argv[2]) isDirectory:YES];
    AppearanceSettings *settings = [[AppearanceSettings alloc] initWithDirectory:data];
    Playback *playback = [[Playback alloc] initSilent:YES];
    SkinController *controller = [[SkinController alloc] initWithData:data resources:resources
      settings:settings playback:playback];
    CHECK(controller);
    SkinPanel *panel = (SkinPanel *)[controller windowForRole:@"equalizer"].contentView;
    CHECK(panel && [panel frameForControl:@"enabled"].size.width > 0);
    CHECK(!playback.equalizerEnabled && [panel stateForControl:@"enabled"] == 0);
    CHECK([panel stateForControl:@"eqfactor0"] == 3 && [panel stateForControl:@"balance"] != 3);

    click(panel, hitPoint(panel, @"enabled"));
    CHECK(playback.equalizerEnabled && playback.equalizerProfile == 0);
    CHECK([panel stateForControl:@"enabled"] == 2 && [panel stateForControl:@"eqfactor0"] != 3);
    CHECK([playback equalizerBand:0] == 4);

    NSMenu *profiles = [controller popupForResource:144];
    CHECK(runMenu(profiles, 32302));
    CHECK(playback.equalizerProfile == -1);
    CHECK(![profiles itemWithTitle:@"可选类别"] && [profiles itemWithTitle:@"流行"] &&
          [profiles itemWithTitle:@"人声"]);
    CHECK(runMenu(profiles, 32303));
    CHECK(playback.equalizerProfile == 1 && [playback equalizerBand:0] == 3);
    CHECK(runMenu(profiles, 32301));
    CHECK(playback.equalizerProfile == 0 && [playback equalizerBand:0] == 4);
    CHECK(runMenu(profiles, 32300));
    CHECK(!playback.equalizerEnabled && playback.equalizerProfile == -2);
    CHECK(runMenu(profiles, 32300));
    CHECK(playback.equalizerEnabled && playback.equalizerProfile == 0);

    NSPoint slider = hitPoint(panel, @"eqfactor0");
    CHECK(slider.x >= 0);
    drag(panel, slider, NSMakePoint(slider.x, NSMaxY([panel frameForControl:@"eqfactor0"]) - 2));
    CHECK(playback.equalizerProfile == -1 && [playback equalizerBand:0] <= -10);
    click(panel, hitPoint(panel, @"reset"));
    CHECK([playback equalizerPreamp] == 0 && [playback equalizerBand:0] == 0);
    click(panel, hitPoint(panel, @"surround"));
    CHECK(playback.equalizerSurround == 8);
    CHECK([settings valuesInSection:@"Equalizer"][@"Current"]);
    CHECK([settings valuesInSection:@"Equalizer"][@"Surround"].integerValue == 8);

    Playback *restored = [[Playback alloc] initSilent:YES];
    [restored configure:data settings:settings];
    CHECK(restored.equalizerSurround == 8 && restored.equalizerProfile == -1);
    CHECK([restored equalizerBand:0] == 0 && restored.equalizerPreamp == 0);
    [controller.window close];
    fs::remove_all(pattern);
    NSLog(@"均衡器控件、菜单和持久化通过");
    return 0;
  }
}
