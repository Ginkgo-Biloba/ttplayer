#import "PlaylistView.h"
#import "PlaylistFile.h"
#import "AppearanceSettings.h"
#import "Playback.h"
#import "StatusControls.h"
#include "SilentWav.hpp"
#import "SkinController.h"
#import "SkinPanel.h"
#include <filesystem>
#include <fstream>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { NSLog(@"失败，第 %d 行：%s", __LINE__, #x); return 1; } } while (0)

@interface SkinPanel (ScrollTest)
- (void)advanceInfo;
@end

// 截获按钮所请求的弹出菜单，避免进入系统菜单的模态事件循环。
@interface SkinController (MenuTest) <SkinPanelDelegate>
@end
@interface TestController : SkinController
@property NSMenu *requestedModes;
@end
@implementation TestController
- (NSMenu *)popupForResource:(NSInteger)resource {
  NSMenu *menu = [super popupForResource:resource];
  if (resource != 150) return menu;
  self.requestedModes = menu;
  return nil;
}
@end

// 不激活应用或抢占用户的键盘焦点。
@interface PlaylistView (DrawingTest)
- (NSInteger)capacity;
- (BOOL)hasListFocus;
- (void)trashConfirmedPaths:(NSArray<NSString *> *)paths;
- (NSString *)view:(NSView *)view stringForToolTip:(NSToolTipTag)tag point:(NSPoint)p userData:(void *)data;
- (NSRect)dividerRect;
- (NSRect)dividerHitRect;
- (void)draw:(NSString *)text in:(NSRect)rect color:(NSColor *)color right:(BOOL)right;
@end

@interface TestPlaylist : PlaylistView
@property NSMutableDictionary<NSString *, NSColor *> *colors;
@property NSMutableDictionary<NSString *, NSValue *> *numbers;
@property BOOL focused;
@property BOOL allowClear;
@property NSArray<NSURL *> *importURLs;
@property NSURL *exportURL;
@property NSString *exportName;
@end
@implementation TestPlaylist
- (NSArray<NSURL *> *)choosePlaylistFiles { return _importURLs; }
- (NSURL *)destinationForPlaylist:(NSString *)name {
  _exportName = name;
  return _exportURL;
}
- (BOOL)confirmRemoveList:(NSString *)name { return _allowClear; }
- (BOOL)hasListFocus { return _focused; }
- (BOOL)confirmClearList { return _allowClear; }
- (void)drawRect:(NSRect)dirty {
  _colors = [NSMutableDictionary new];
  _numbers = [NSMutableDictionary new];
  [super drawRect:dirty];
}
- (void)draw:(NSString *)text in:(NSRect)rect color:(NSColor *)color right:(BOOL)right {
  _colors[text] = color;
  if (right && [text hasSuffix:@"."]) _numbers[text] = [NSValue valueWithRect:rect];
  [super draw:text in:rect color:color right:right];
}
@end

static NSURL *url(const std::filesystem::path &path) {
  return [NSURL fileURLWithFileSystemRepresentation:path.c_str() isDirectory:YES relativeToURL:nil];
}

static NSPoint hitPoint(SkinPanel *panel, NSString *name) {
  NSRect rect = NSIntersectionRect(panel.bounds, [panel frameForControl:name]);
  NSPoint center = {floor(NSMidX(rect)), floor(NSMidY(rect))};
  if ([[panel controlAt:center] isEqual:name]) return center;
  for (int y = NSMinY(rect); y < NSMaxY(rect); ++y) {
    for (int x = NSMinX(rect); x < NSMaxX(rect); ++x) {
      NSPoint point = NSMakePoint(x, y);
      if ([[panel controlAt:point] isEqual:name]) return point;
    }
  }
  return NSMakePoint(-1, -1);
}

static void mouse(NSView *panel, NSEventType type, NSPoint point, NSInteger clicks = 1) {
  NSEvent *event = [NSEvent mouseEventWithType:type location:[panel convertPoint:point toView:nil]
    modifierFlags:0 timestamp:0 windowNumber:panel.window.windowNumber context:nil
    eventNumber:1 clickCount:clicks pressure:1];
  switch (type) {
    case NSEventTypeMouseMoved: [panel mouseMoved:event]; break;
    case NSEventTypeLeftMouseDown: [panel mouseDown:event]; break;
    case NSEventTypeLeftMouseDragged: [panel mouseDragged:event]; break;
    case NSEventTypeLeftMouseUp: [panel mouseUp:event]; break;
    default: abort();
  }
}

static void click(NSView *panel, NSPoint point) {
  mouse(panel, NSEventTypeLeftMouseDown, point);
  mouse(panel, NSEventTypeLeftMouseUp, point);
}

static NSMenu *contextAt(NSView *view, NSPoint point) {
  NSEvent *event = [NSEvent mouseEventWithType:NSEventTypeRightMouseDown location:[view convertPoint:point toView:nil]
    modifierFlags:0 timestamp:0 windowNumber:view.window.windowNumber context:nil eventNumber:2 clickCount:1 pressure:1];
  return [view menuForEvent:event];
}

static BOOL invoke(NSMenuItem *item) {
  return item.enabled && [NSApp sendAction:item.action to:item.target from:item];
}

static NSBitmapImageRep *snapshot(NSView *panel) {
  NSBitmapImageRep *bitmap = [panel bitmapImageRepForCachingDisplayInRect:panel.bounds];
  [panel cacheDisplayInRect:panel.bounds toBitmapImageRep:bitmap];
  return bitmap;
}

static bool render(NSView *panel, NSString *name) {
  if (!panel) return false;
  NSBitmapImageRep *bitmap = snapshot(panel);
  if (!bitmap.bitmapData || bitmap.pixelsWide < panel.bounds.size.width) return false;
  NSString *output = NSProcessInfo.processInfo.environment[@"TT_SKIN_PREVIEWS"];
  if (!output.length) return true;
  NSString *file = [output stringByAppendingPathComponent:[name stringByAppendingString:@".png"]];
  return [[bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
           writeToFile:file atomically:YES];
}

// 按窗口实际坐标绘制测试预览，不抓取桌面。接缝两侧必须都有不透明像素。
static bool checkSeams(NSWindow *main, NSWindow *list, NSWindow *lyric, NSWindow *eq) {
  NSRect bounds = NSUnionRect(NSUnionRect(main.frame, list.frame), NSUnionRect(lyric.frame, eq.frame));
  CGFloat scale = main.backingScaleFactor;
  NSBitmapImageRep *image = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nil
    pixelsWide:NSWidth(bounds) * scale pixelsHigh:NSHeight(bounds) * scale bitsPerSample:8 samplesPerPixel:4
    hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
  image.size = bounds.size;
  [NSGraphicsContext saveGraphicsState];
  NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithBitmapImageRep:image];
  [NSColor.clearColor setFill];
  NSRectFill({NSZeroPoint, bounds.size});
  for (NSWindow *window in @[main, list, lyric, eq]) {
    NSRect r = NSOffsetRect(window.frame, -NSMinX(bounds), -NSMinY(bounds));
    [snapshot(window.contentView) drawInRect:r];
  }
  [NSGraphicsContext restoreGraphicsState];
  auto opaque = [&](NSInteger x, NSInteger y) {
    return [image colorAtX:x y:y].alphaComponent == 1;
  };
  NSInteger seam = NSWidth(main.frame) * scale;
  for (NSInteger y = 0; y < (NSHeight(lyric.frame) + NSHeight(eq.frame)) * scale; ++y)
    if (!opaque(seam - 1, y) || !opaque(seam, y)) return false;
  for (NSInteger x = 0; x < image.pixelsWide; ++x) {
    NSInteger y = NSHeight(x < seam ? main.frame : lyric.frame) * scale;
    if (!opaque(x, y - 1) || !opaque(x, y)) return false;
  }
  NSString *folder = NSProcessInfo.processInfo.environment[@"TT_SKIN_PREVIEWS"];
  if (!folder.length) return true;
  return [[image representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
    writeToFile:[folder stringByAppendingPathComponent:@"TT601拼接.png"] atomically:YES];
}

int main(int argc, char **argv) {
  @autoreleasepool {
    CHECK(argc == 4);
    [NSApplication.sharedApplication setActivationPolicy:NSApplicationActivationPolicyProhibited];
    namespace fs = std::filesystem;
    auto pattern = (fs::path(argv[1]) / "skins.XXXXXX").string();
    CHECK(mkdtemp(pattern.data()));
    const fs::path root(pattern);
    const fs::path source(argv[3]);
    NSURL *resources = url(argv[2]);
    NSApp.applicationIconImage = [[NSImage alloc] initWithContentsOfURL:
      [resources URLByAppendingPathComponent:@"TTPlayer.icns"]];
    CHECK(TTMenuIcon(resources, 0xe141).size.width == 16);
    auto start = [&] {
      AppearanceSettings *settings = [[AppearanceSettings alloc] initWithDirectory:url(root)];
      return [[TestController alloc] initWithData:url(root) resources:resources settings:settings];
    };
    auto controller = start();
    CHECK(controller && !controller.selectedName.length && !controller.window.visible);
    CHECK(controller.window.contentView.frame.size.width == 327);

    fs::create_directory(root / "Skin");
    size_t count = 1;
    if (fs::is_directory(source)) {
      for (const auto &entry : fs::directory_iterator(source)) {
        if (entry.path().extension() == ".skn") {
          fs::copy_file(entry.path(), root / "Skin" / entry.path().filename());
          ++count;
        }
      }
    }
    NSMenu *menu = [controller skinMenu];
    CHECK(menu.itemArray.count == count);
    for (NSMenuItem *item in menu.itemArray) {
      NSString *name = item.representedObject;
      NSLog(@"测试皮肤 %@", item.title);
      CHECK([NSApp sendAction:item.action to:item.target from:item]);
      CHECK([controller.selectedName isEqual:name]);
      SkinPanel *panel = (SkinPanel *)controller.window.contentView;
      for (NSString *control in @[@"lyric", @"equalizer", @"playlist"]) {
        CHECK(NSIntersectsRect(panel.bounds, [panel frameForControl:control]));
      }
      // 两套黑岩皮肤的播放矩形底边 229 小于顶边 271，沿用重制版空矩形语义。
      if ([name hasPrefix:@"千千皮肤_黒岩_改For501"]) {
        CHECK(NSIsEmptyRect([panel frameForControl:@"play"]));
      } else {
        CHECK(NSIntersectsRect(panel.bounds, [panel frameForControl:@"play"]));
      }
      if (!NSIsEmptyRect([panel frameForControl:@"info"])) {
        [panel setText:@"芦苇荡 Gy 한글" forControl:@"info"];
        if ([name hasPrefix:@"TT601"]) {
          NSArray *info = @[@"第一行", @"第二行"];
          [panel setInfoItems:info option:65537];
          NSData *line1 = snapshot(panel).TIFFRepresentation;
          [panel advanceInfo];
          NSInteger height = NSHeight([panel frameForControl:@"info"]);
          for (int i = 0; i < height; ++i) [panel advanceInfo];
          CHECK(![line1 isEqual:snapshot(panel).TIFFRepresentation]);
          [panel setInfoItems:info option:1];
          for (int i = 0; i < height + 2; ++i) [panel advanceInfo];
          CHECK([line1 isEqual:snapshot(panel).TIFFRepresentation]);
          NSString *title = [@"芦苇荡 Gy " stringByPaddingToLength:80 withString:@"滚动信息 " startingAtIndex:0];
          [panel setInfoItems:@[title, @"第二行"] option:65537];
          NSData *start = snapshot(panel).TIFFRepresentation;
          for (int i = 0; i < 25; ++i) [panel advanceInfo];
          CHECK([start isEqual:snapshot(panel).TIFFRepresentation]);
          for (int i = 0; i < 12; ++i) [panel advanceInfo];
          CHECK(![start isEqual:snapshot(panel).TIFFRepresentation]);
          // 长标题先往返，回到起点后才进入停留和纵向切换。
          NSInteger overflow = [[panel valueForKeyPath:@"controls.info.overflow"] integerValue];
          CHECK(overflow > 12);
          for (int i = 12; i < 2 * overflow + 25; ++i) [panel advanceInfo];
          CHECK([start isEqual:snapshot(panel).TIFFRepresentation]);
          for (int i = 0; i <= height; ++i) [panel advanceInfo];
          CHECK(![start isEqual:snapshot(panel).TIFFRepresentation]);
          [panel setText:@"芦苇荡" forControl:@"info"];
          [panel setText:title forControl:@"info"];
          CHECK([start isEqual:snapshot(panel).TIFFRepresentation]);
          [panel setText:@"芦苇荡" forControl:@"info"];
          NSBitmapImageRep *image = snapshot(panel);
          NSRect area = [panel frameForControl:@"info"];
          CGFloat scale = image.pixelsWide / NSWidth(panel.bounds);
          NSInteger top = NSMinY(area) * scale, bottom = NSMaxY(area) * scale;
          int ink = 0;
          for (NSInteger y = top; y < bottom; ++y) {
            for (NSInteger x = NSMinX(area) * scale; x < NSMaxX(area) * scale; ++x) {
              if ([image colorAtX:x y:y].redComponent < .6) continue;
              CHECK(y > top && y < bottom - 1);
              ++ink;
            }
          }
          CHECK(ink > 20);
        }
      }
      CHECK(render(panel, item.title));
      NSMenu *windows = [NSMenu new];
      [controller addWindowCommands:windows];
      for (NSString *role in @[@"playlist", @"equalizer", @"lyric"]) {
        NSPoint point = hitPoint(panel, role);
        CHECK(point.x >= 0 && [panel stateForControl:role] == 0);
        mouse(panel, NSEventTypeMouseMoved, point);
        CHECK([panel stateForControl:role] == 1);
        mouse(panel, NSEventTypeLeftMouseDown, point);
        CHECK([panel stateForControl:role] == 2);
        mouse(panel, NSEventTypeLeftMouseDragged, {-1, -1});
        CHECK([panel stateForControl:role] == 0);
        mouse(panel, NSEventTypeLeftMouseUp, {-1, -1});
        CHECK([panel stateForControl:role] == 0);
        click(panel, point);
        CHECK([panel stateForControl:role] == 2);
        SkinPanel *child = (SkinPanel *)[controller windowForRole:role].contentView;
        CHECK(render(child, [item.title stringByAppendingFormat:@"-%@", role]));
        if ([name hasPrefix:@"TT601"] && [role isEqual:@"lyric"]) {
          NSPoint pin = hitPoint(child, @"ontop");
          CHECK(pin.x >= 0);
          click(child, pin);
          CHECK(child.window.level == NSFloatingWindowLevel && [child stateForControl:@"ontop"] == 2);
          CHECK(render(child, @"TT601歌词置顶"));
          click(child, pin);
          CHECK(child.window.level == NSNormalWindowLevel && [child stateForControl:@"ontop"] == 0);
        }
        if ([item.title isEqual:@"Classic"] && ![role isEqual:@"equalizer"]) {
          CHECK(NSEqualRects([child frameForControl:@"title"], NSMakeRect(106, 8, 55, 13)));
        }
        if (![role isEqual:@"equalizer"] && child.minimumPanelSize.width > 0) {
          NSRect original = child.window.frame;
          NSRect expanded = original;
          expanded.size.width += 85;
          expanded.size.height += 46;
          expanded.origin.y -= 46;
          [child.window setFrame:expanded display:NO];
          CHECK(NSEqualSizes(child.bounds.size, expanded.size));
          if (!NSIsEmptyRect([child frameForControl:@"close"])) CHECK(hitPoint(child, @"close").x >= 0);
          if ([role isEqual:@"playlist"]) {
            CHECK(NSEqualRects(controller.playlistView.frame, child.listBounds));
            NSRect bar = [child frameForControl:@"toolbar"];
            if (!NSIsEmptyRect(bar)) CHECK(NSEqualRects(child.subviews.lastObject.frame, bar));
          }
          [child.window setFrame:original display:NO];
        }
        NSPoint close = hitPoint(child, @"close");
        if ([role isEqual:@"playlist"] && ([item.title isEqual:@"千千仿百度8默认皮肤"] ||
            [item.title isEqual:@"TT82土豪金2014新春版"])) {
          CHECK(NSIsEmptyRect([child frameForControl:@"close"]));
          click(panel, point);
        } else {
          CHECK(close.x >= 0);
          click(child, close);
        }
        CHECK([panel stateForControl:role] == 0);
        for (NSMenuItem *action in windows.itemArray) {
          if (![action.representedObject isEqual:role]) continue;
          CHECK([controller validateMenuItem:action] && !action.state);
          CHECK([NSApp sendAction:action.action to:action.target from:action]);
          CHECK([controller validateMenuItem:action] && action.state);
        }
        CHECK([panel stateForControl:role] == 2);
      }
      CHECK(render(panel, [item.title stringByAppendingString:@"-checked"]));
      auto restored = start();
      CHECK(restored && [restored.selectedName isEqual:name]);
      for (NSString *role in @[@"playlist", @"equalizer", @"lyric"]) {
        CHECK([(SkinPanel *)restored.window.contentView stateForControl:role] == 2);
        click(panel, hitPoint(panel, role));
        CHECK([panel stateForControl:role] == 0);
      }
      [restored.window close];
      NSSize normal = panel.frame.size;
      NSMenuItem *mini = [windows itemWithTitle:@"迷你模式"];
      if ([controller validateMenuItem:mini]) {
        CHECK([NSApp sendAction:mini.action to:controller from:mini]);
        SkinPanel *small = (SkinPanel *)controller.window.contentView;
        CHECK(small != panel && render(small, [item.title stringByAppendingString:@"-mini"]));
        CHECK([NSApp sendAction:mini.action to:controller from:mini]);
        CHECK(controller.window.contentView == panel && NSEqualSizes(panel.frame.size, normal));
      }
    }

    CHECK([controller selectSkin:@""]);
    SkinPanel *main = (SkinPanel *)controller.window.contentView;
    CHECK([main stateForControl:@"play"] == 3 && [main stateForControl:@"progress"] == 3);
    CHECK(controller.volume == 100 && !controller.muted);
    // 不激活应用，不生成系统鼠标事件。使用透明的独立 AppKit 窗口。
    NSWindow *host = controller.window;
    host.alphaValue = 0;
    host.ignoresMouseEvents = YES;
    [host orderFront:nil];
    CHECK(host.visible);
    for (NSString *role in @[@"playlist", @"equalizer", @"lyric"]) {
      NSWindow *child = [controller windowForRole:role];
      child.alphaValue = 0;
      child.ignoresMouseEvents = YES;
      click(main, hitPoint(main, role));
      CHECK(child.visible && !child.parentWindow);
      SkinPanel *panel = (SkinPanel *)child.contentView;
      click(panel, hitPoint(panel, @"close"));
      CHECK(!child.visible && !child.parentWindow);
    }
    NSMenu *popup = main.menu;
    [popup update];
    CHECK(!popup.showsStateColumn);
    NSMenu *checkedPopup = [controller popupForResource:138];
    checkedPopup.delegate = nil;
    [checkedPopup itemWithTag:90002].state = YES;
    [checkedPopup itemWithTag:90003].state = YES;
    CHECK(checkedPopup.size.width == popup.size.width);
    CHECK([popup itemAtIndex:0].tag == 57664);
    NSInteger commands[] = {57664, 141, 142, 150, 151, 145, 144, 90001, 155, 147, 146,
      90002, 90003, 90004, 32213, 390, 90005, 57665};
    size_t cursor = 0;
    for (NSMenuItem *item in popup.itemArray) {
      if (item.separatorItem) continue;
      CHECK(cursor < std::size(commands) && item.tag == commands[cursor++]);
      CHECK(!item.onStateImage && !item.offStateImage && item.image.size.width == 18 && !item.image.isTemplate);
    }
    CHECK(cursor == std::size(commands));
    NSMenu *adjust = [popup itemWithTag:90004].submenu;
    CHECK(!adjust.showsStateColumn && ![adjust itemAtIndex:0].image);
    for (NSInteger command : {90101, 90102, 90103, 90104, 90105, 90106, 90107, 90108})
      CHECK([adjust itemWithTag:command].enabled && ![adjust itemWithTag:command].action &&
            ![adjust itemWithTag:command].target);
    NSMenu *devices = [popup itemWithTag:90001].submenu;
    CHECK(devices.numberOfItems >= 1 && devices.showsStateColumn);
    for (NSMenuItem *device in devices.itemArray) CHECK(!device.image);
    CHECK([popup itemWithTag:90002].action && [popup itemWithTag:90005].action);
    CHECK(![popup itemWithTag:90003].enabled && [popup itemWithTag:90003].action);
    CHECK([popup itemWithTag:90004].submenu.numberOfItems >= 8);
    NSMenu *skinPopup = [popup itemWithTag:155].submenu;
    [skinPopup.delegate menuNeedsUpdate:skinPopup];
    [skinPopup update];
    CHECK(skinPopup.numberOfItems == NSInteger(count) + 2);
    CHECK([skinPopup itemAtIndex:0].tag == 31000 && [skinPopup itemAtIndex:2].state);
    CHECK(!skinPopup.showsStateColumn && [skinPopup itemAtIndex:2].image.isTemplate);
    CHECK([skinPopup itemAtIndex:2].image.size.width == 18);
    if (count > 1) CHECK(![skinPopup itemAtIndex:3].image.isTemplate);
    NSMenu *equalizerPopup = [popup itemWithTag:144].submenu;
    CHECK(!equalizerPopup.showsStateColumn);
    CHECK(invoke([equalizerPopup itemWithTag:32303]));
    [equalizerPopup update];
    CHECK([equalizerPopup itemWithTag:32303].state && [equalizerPopup itemWithTag:32303].image.isTemplate);
    CHECK(invoke([equalizerPopup itemWithTag:32301]));
    [equalizerPopup update];
    CHECK(![equalizerPopup itemWithTag:32303].state && ![equalizerPopup itemWithTag:32303].image.isTemplate);
    CHECK([equalizerPopup itemWithTag:32301].state && ![equalizerPopup itemWithTag:32301].image.isTemplate);
    NSMenu *windowsPopup = [popup itemWithTag:146].submenu;
    CHECK(![windowsPopup itemWithTag:32104] && ![windowsPopup itemWithTag:32588]);
    CHECK([windowsPopup itemWithTag:32102].image && [windowsPopup itemWithTag:32100].image);
    NSMenu *playerMenu = [popup itemWithTag:141].submenu;
    [playerMenu.delegate menuNeedsUpdate:playerMenu];
    [playerMenu update];
    CHECK(![playerMenu itemWithTag:32009] && [playerMenu itemWithTag:32001].hidden);
    CHECK(![playerMenu itemWithTag:32008].enabled && [playerMenu itemWithTag:57601].enabled);
    NSMenu *lyricPopup = [controller popupForResource:143];
    CHECK(![lyricPopup itemWithTag:32815]);
    CHECK(![lyricPopup itemWithTag:32821]);
    NSMenu *alphaMenu = [popup itemWithTag:147].submenu;
    CHECK(alphaMenu.numberOfItems == 11 && ![alphaMenu itemWithTag:32222]);
    CHECK(alphaMenu.showsStateColumn && ![alphaMenu itemAtIndex:0].image);
    NSMenu *fullscreen = [popup itemWithTag:390].submenu;
    CHECK(fullscreen.numberOfItems == 6);
    CHECK([fullscreen itemWithTag:32232] && [fullscreen itemWithTag:32233] && [fullscreen itemWithTag:32234]);
    CHECK([fullscreen itemWithTag:90302] && ![fullscreen itemWithTag:90302].enabled);
    NSMenu *volumeMenu = [popup itemWithTag:142].submenu;
    CHECK(invoke([volumeMenu itemWithTag:32011]) && controller.volume == 95);
    CHECK(invoke([volumeMenu itemWithTag:32010]) && controller.volume == 100);
    NSMenu *modes = [popup itemWithTag:150].submenu;
    CHECK(!modes.showsStateColumn);
    NSImage *unmarked = [modes itemWithTag:32582].image;
    CHECK(invoke([modes itemWithTag:32582]));
    [modes update];
    CHECK([modes itemWithTag:32582].state && ![modes itemWithTag:32583].state);
    CHECK([modes itemWithTag:32582].image != unmarked && ![modes itemWithTag:32582].image.isTemplate);
    CHECK(invoke([modes itemWithTag:32583]));
    [modes update];
    CHECK([modes itemWithTag:32582].image == unmarked);
    CHECK(hitPoint(main, @"icon").x >= 0);
    click(main, hitPoint(main, @"playlist"));
    click(main, hitPoint(main, @"lyric"));
    click(main, hitPoint(main, @"equalizer"));
    auto shown = [&] {
      return int([controller windowForRole:@"playlist"].visible) + int([controller windowForRole:@"lyric"].visible) +
             int([controller windowForRole:@"equalizer"].visible);
    };
    CHECK(shown() == 3);
    SkinPanel *lyricPanel = (SkinPanel *)[controller windowForRole:@"lyric"].contentView;
    NSPoint pinPoint = hitPoint(lyricPanel, @"ontop");
    CHECK(pinPoint.x >= 0);
    click(lyricPanel, pinPoint);
    NSMenu *lyricMenu = lyricPanel.menu;
    [lyricMenu update];
    CHECK([lyricMenu itemWithTag:32819].state && lyricPanel.window.level == NSFloatingWindowLevel);
    CHECK([lyricPanel stateForControl:@"ontop"] == 2);
    [controller.window.delegate windowWillMiniaturize:
      [NSNotification notificationWithName:NSWindowWillMiniaturizeNotification object:host]];
    CHECK(shown() == 1 && lyricPanel.window.visible);
    [controller.window.delegate windowDidDeminiaturize:
      [NSNotification notificationWithName:NSWindowDidDeminiaturizeNotification object:host]];
    CHECK(shown() == 3);
    click(lyricPanel, pinPoint);
    [lyricMenu update];
    CHECK(![lyricMenu itemWithTag:32819].state && lyricPanel.window.level == NSNormalWindowLevel);
    // 用一个无关窗口挡住整个播放器，观察同一进程内的真实窗口顺序。
    auto transparentWindow = [] {
      NSWindow *window = [[NSWindow alloc] initWithContentRect:NSMakeRect(100, 100, 300, 200)
        styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO];
      window.alphaValue = 0;
      window.ignoresMouseEvents = YES;
      [window orderFront:nil];
      return window;
    };
    NSWindow *optionsWindow = transparentWindow();
    controller.settingsWindow = optionsWindow;
    NSWindow *cover = transparentWindow();
    auto z = [](NSWindow *window) {
      return [[NSWindow windowNumbersWithOptions:0] indexOfObject:@(window.windowNumber)];
    };
    // 模拟从另一应用点入，AppKit 先把被点击的窗口移到遮挡窗前。
    auto activate = [&](NSWindow *target) {
      [cover orderFront:nil];
      [target orderFront:nil];
      [NSNotificationCenter.defaultCenter postNotificationName:NSApplicationDidBecomeActiveNotification object:NSApp];
    };
    NSArray *group = @[host, [controller windowForRole:@"playlist"], lyricPanel.window,
                       [controller windowForRole:@"equalizer"], optionsWindow];
    for (NSWindow *target in group) {
      activate(target);
      for (NSWindow *other in group) {
        CHECK(z(other) < z(cover));
        if (other != target) CHECK(z(target) < z(other));
      }
    }
    click(lyricPanel, pinPoint);
    activate(lyricPanel.window);
    CHECK(lyricPanel.window.level == NSFloatingWindowLevel && host.level == NSNormalWindowLevel);
    CHECK(z(host) < z(cover) && z(optionsWindow) < z(cover));
    click(lyricPanel, pinPoint);
    [cover orderFront:nil];
    [NSNotificationCenter.defaultCenter postNotificationName:NSWindowDidBecomeKeyNotification
                                                     object:[controller windowForRole:@"playlist"]];
    CHECK(z(cover) < z(host) && z(host) != NSNotFound);
    click(main, {120, 10});
    CHECK(z(host) < z(optionsWindow) && z(optionsWindow) < z(cover));
    for (NSString *role in @[@"playlist", @"equalizer", @"lyric"]) {
      NSWindow *child = [controller windowForRole:role];
      CHECK(z(host) < z(child) && z(child) < z(cover) && !child.parentWindow);
    }
    [optionsWindow orderOut:nil];
    click(main, hitPoint(main, @"equalizer"));
    activate([controller windowForRole:@"playlist"]);
    CHECK(!optionsWindow.visible && ![controller windowForRole:@"equalizer"].visible);
    CHECK(z(host) < z(cover) && z(lyricPanel.window) < z(cover));
    click(main, hitPoint(main, @"equalizer"));
    [cover orderFront:nil];
    click(main, {120, 10});
    CHECK(!optionsWindow.visible && z([controller windowForRole:@"playlist"]) < z(cover));
    [windowsPopup update];
    CHECK([windowsPopup itemWithTag:32102].state && [windowsPopup itemWithTag:32101].state);
    click(main, hitPoint(main, @"minimode"));
    CHECK(!shown());
    SkinPanel *miniPanel = (SkinPanel *)host.contentView;
    click(miniPanel, hitPoint(miniPanel, @"lyric"));
    CHECK(shown() == 1);
    cover.level = NSFloatingWindowLevel;
    [cover orderFront:nil];
    [miniPanel.delegate panelMouseDown:miniPanel];
    CHECK(shown() == 1 && z([controller windowForRole:@"lyric"]) < z(cover));
    NSWindow *miniLyric = [controller windowForRole:@"lyric"];
    activate(miniLyric);
    CHECK(z(miniLyric) < z(host) && z(host) < z(cover) && shown() == 1 && !optionsWindow.visible);
    [cover orderOut:nil];
    // 主窗带来的置顶不等于独立钉住。只有后者在最小化时保留迷你歌词。
    auto minimize = [&] {
      [host.delegate windowWillMiniaturize:
        [NSNotification notificationWithName:NSWindowWillMiniaturizeNotification object:host]];
    };
    auto restore = [&] {
      [host.delegate windowDidDeminiaturize:
        [NSNotification notificationWithName:NSWindowDidDeminiaturizeNotification object:host]];
    };
    [lyricMenu update];
    CHECK(![lyricMenu itemWithTag:32819].state && miniLyric.level == NSFloatingWindowLevel);
    minimize();
    CHECK(!shown());
    restore();
    CHECK(miniLyric.visible && invoke([lyricMenu itemWithTag:32819]));
    minimize();
    CHECK(shown() == 1 && miniLyric.visible);
    restore();
    CHECK(invoke([lyricMenu itemWithTag:32819]) && !controller.lyricPinned);
    click(miniPanel, hitPoint(miniPanel, @"lyric"));
    click(miniPanel, hitPoint(miniPanel, @"minimode"));
    CHECK(shown() == 3);
    for (NSString *role in @[@"playlist", @"equalizer", @"lyric"]) {
      click(main, hitPoint(main, role));
    }
    CHECK(!shown());
    [host orderOut:nil];
    click(main, hitPoint(main, @"mute"));
    CHECK(controller.muted && [main stateForControl:@"mute"] == 2);
    NSRect volume = [main frameForControl:@"volume"];
    NSPoint middle = {NSMidX(volume), NSMidY(volume)};
    mouse(main, NSEventTypeLeftMouseDown, middle);
    CHECK(controller.volume >= 45 && controller.volume <= 55);
    auto initial = controller.volume;
    mouse(main, NSEventTypeLeftMouseDragged, {middle.x, 0});
    CHECK(controller.volume == 100);
    [main cancelOperation:nil];
    CHECK(controller.volume == initial);
    mouse(main, NSEventTypeLeftMouseDown, middle);
    mouse(main, NSEventTypeLeftMouseDragged, {middle.x, 1000});
    mouse(main, NSEventTypeLeftMouseUp, {middle.x, 1000});
    CHECK(controller.volume == 0 && controller.muted);
    auto saved = start();
    CHECK(saved.volume == 0 && saved.muted);
    [saved.window close];
    if (fs::exists(root / "Skin/Classic.skn")) {
      CHECK([controller selectSkin:@"Classic.skn"]);
      main = (SkinPanel *)controller.window.contentView;
      volume = [main frameForControl:@"volume"];
      click(main, {NSMaxX(volume) - 1, NSMidY(volume)});
      CHECK(controller.volume == 100 && controller.muted);
    }

    // 在真实窗口坐标上重现 TT601 的两列布局。只向指定视图传递事件。
    if (fs::exists(root / "Skin/TT601 for 5.0.1.skn")) {
      CHECK([controller selectSkin:@"TT601 for 5.0.1.skn"]);
      main = (SkinPanel *)host.contentView;
      [host orderFront:nil];
      NSMenu *toolbarModes = [controller.playlistView.commands itemWithTitle:@"模式"].submenu;
      CHECK([toolbarModes.identifier isEqual:@"150"] && toolbarModes.numberOfItems == 8);
      NSArray *buttons = @[@"mode_single", @"mode_loop", @"mode_slider", @"mode_circle", @"mode_random"];
      for (NSInteger i = 0; i < 5; ++i) {
        CHECK(invoke([toolbarModes itemWithTag:32581 + i]));
        NSPoint point = hitPoint(main, buttons[i]);
        CHECK(point.x >= 0);
        controller.requestedModes = nil;
        click(main, point);
        NSMenu *offered = controller.requestedModes;
        CHECK(offered && controller.playback.mode == i && [offered itemWithTag:32581 + i].state);
        CHECK([[offered.itemArray valueForKey:@"tag"] isEqual:[toolbarModes.itemArray valueForKey:@"tag"]]);
      }
      CHECK(invoke([controller.requestedModes itemWithTag:32583]) && controller.playback.mode == 2);
      for (NSString *role in @[@"playlist", @"lyric", @"equalizer"])
        if (![controller windowForRole:role].visible) click(main, hitPoint(main, role));
      CHECK(shown() == 3);
      NSWindow *list = [controller windowForRole:@"playlist"];
      NSWindow *lyric = [controller windowForRole:@"lyric"];
      NSWindow *eq = [controller windowForRole:@"equalizer"];
      NSRect area = host.screen.visibleFrame;
      [host setFrameOrigin:NSMakePoint(NSMinX(area) + 80, NSMaxY(area) - 80 - NSHeight(host.frame))];
      [list setFrameOrigin:NSMakePoint(NSMinX(host.frame) + 17, NSMinY(host.frame) - NSHeight(list.frame) - 40)];
      [lyric setFrameOrigin:NSMakePoint(NSMaxX(host.frame) + 60, NSMaxY(host.frame) - 200)];
      [eq setFrameOrigin:NSMakePoint(NSMaxX(host.frame) + 85, NSMinY(lyric.frame) - 170)];
      auto drag = [](NSWindow *window, CGFloat x, CGFloat top) {
        SkinPanel *panel = (SkinPanel *)window.contentView;
        NSPoint down = {120, 10};
        if ([panel controlAt:down]) return false;
        NSPoint end = {down.x + x - NSMinX(window.frame), down.y - top + NSMaxY(window.frame)};
        mouse(panel, NSEventTypeLeftMouseDown, down);
        mouse(panel, NSEventTypeLeftMouseDragged, end);
        mouse(panel, NSEventTypeLeftMouseUp, down);
        return true;
      };
      CHECK(drag(list, NSMinX(host.frame) + 3, NSMinY(host.frame) - 1));
      CHECK(NSMaxY(list.frame) == NSMinY(host.frame) && NSMinX(list.frame) == NSMinX(host.frame));
      CHECK(drag(lyric, NSMaxX(host.frame) + 1, NSMaxY(host.frame) - 4));
      CHECK(NSMinX(lyric.frame) == NSMaxX(host.frame) && NSMaxY(lyric.frame) == NSMaxY(host.frame));
      CHECK(drag(eq, NSMinX(lyric.frame) - 2, NSMinY(lyric.frame) - 10));
      CHECK(NSMaxY(eq.frame) == NSMinY(lyric.frame) && NSMinX(eq.frame) == NSMinX(lyric.frame));
      CHECK(checkSeams(host, list, lyric, eq));
      // 鼠标松开后立即重建控制器，不依赖退出时的额外保存。
      auto reopened = start();
      CHECK(NSEqualRects(reopened.window.frame, host.frame));
      for (NSString *role in @[@"playlist", @"lyric", @"equalizer"])
        CHECK(NSEqualRects([reopened windowForRole:role].frame, [controller windowForRole:role].frame));
      [reopened.window close];
      NSRect oldList = list.frame, oldEq = eq.frame, oldLyric = lyric.frame;
      CHECK(drag(host, NSMinX(host.frame) + 18, NSMaxY(host.frame) - 25));
      CHECK(NSEqualRects(list.frame, NSOffsetRect(oldList, 18, -25)));
      CHECK(NSEqualRects(eq.frame, NSOffsetRect(oldEq, 18, -25)));
      CHECK(NSEqualRects(lyric.frame, NSOffsetRect(oldLyric, 18, -25)));
      NSRect oldHost = host.frame;
      CHECK(drag(list, NSMinX(host.frame) - 50, NSMinY(host.frame) - 55));
      CHECK(NSEqualRects(oldHost, host.frame));
      oldList = list.frame;
      click(main, hitPoint(main, @"playlist"));
      CHECK(drag(host, NSMinX(host.frame) - 20, NSMaxY(host.frame) + 20));
      click(main, hitPoint(main, @"playlist"));
      CHECK(NSEqualRects(oldList, list.frame));
      // 断开均衡器与主窗的直接接触，改为通过歌词窗相连。
      CHECK(drag(eq, NSMaxX(lyric.frame) - 2, NSMaxY(lyric.frame)));
      CHECK(NSMinX(eq.frame) == NSMaxX(lyric.frame));
      oldEq = eq.frame;
      CHECK(drag(host, NSMinX(host.frame) + 15, NSMaxY(host.frame) - 15));
      CHECK(NSEqualRects(eq.frame, NSOffsetRect(oldEq, 15, -15)));
      CHECK(NSEqualRects(oldList, list.frame));
      oldLyric = lyric.frame;
      click(main, hitPoint(main, @"minimode"));
      click((SkinPanel *)host.contentView, hitPoint((SkinPanel *)host.contentView, @"minimode"));
      CHECK(host.contentView == main && NSEqualRects(oldList, list.frame) && NSEqualRects(oldLyric, lyric.frame));
      AppearanceSettings *config = [[AppearanceSettings alloc] initWithDirectory:url(root)];
      CHECK([config saveValues:@{@"Snap_Windows":@10} inSection:@"General"]);
      CHECK(drag(host, NSMinX(host.frame) - 1, NSMaxY(host.frame)));
      CHECK(NSEqualRects(oldLyric, lyric.frame) && NSMinX(lyric.frame) == NSMaxX(host.frame) + 1);
      CHECK([config saveValues:@{@"Snap_Windows":@65546} inSection:@"General"]);
      [host orderOut:nil];
      for (NSString *role in @[@"playlist", @"lyric", @"equalizer"]) click(main, hitPoint(main, role));
    }

    // 旧设置可能同时记录桌面歌词已锁定、皮肤歌词已关闭。
    @autoreleasepool {
      const auto data = root / "歌词开关";
      fs::create_directories(data / "Skin");
      NSString *skin = @"TT601 for 5.0.1.skn";
      if (fs::exists(root / "Skin" / skin.UTF8String))
        fs::copy_file(root / "Skin" / skin.UTF8String, data / "Skin" / skin.UTF8String);
      else skin = @"";
      auto config = [[AppearanceSettings alloc] initWithDirectory:url(data)];
      [config saveSkin:skin playerValues:@{@"DesktopLyrics":@1, @"DesktopLyricsLocked":@1,
        @"LyricVisible":@0, @"LyricVisible2":@1}];
      auto cold = [[TestController alloc] initWithData:url(data) resources:resources settings:config];
      CHECK([cold.selectedName isEqual:skin]);
      NSWindow *lyric = [cold windowForRole:@"lyric"];
      SkinPanel *player = (SkinPanel *)cold.window.contentView;
      cold.window.alphaValue = lyric.alphaValue = 0;
      cold.window.ignoresMouseEvents = YES;
      [cold.window orderFront:nil];
      [cold.window.delegate windowDidDeminiaturize:
        [NSNotification notificationWithName:NSWindowDidDeminiaturizeNotification object:cold.window]];
      CHECK(cold.desktopLyricsMode && cold.desktopLyricsLocked && !lyric.visible);
      CHECK(!lyric.ignoresMouseEvents && [player stateForControl:@"lyric"] == 0);
      click(player, hitPoint(player, @"lyric"));
      CHECK(!cold.desktopLyricsMode && cold.desktopLyricsLocked && lyric.visible);
      CHECK(lyric.level == NSNormalWindowLevel && !lyric.ignoresMouseEvents);
      SkinPanel *panel = (SkinPanel *)lyric.contentView;
      click(panel, hitPoint(panel, @"close"));
      CHECK(!lyric.visible && [player stateForControl:@"lyric"] == 0);
      click(player, hitPoint(player, @"lyric"));
      CHECK(lyric.visible && invoke([player.menu itemWithTag:90002]));
      CHECK(!lyric.visible && cold.desktopLyricsMode);
      CHECK(invoke([player.menu itemWithTag:90002]) && lyric.visible);
      click(player, hitPoint(player, @"lyric"));
      CHECK(!lyric.visible && ![config playerValue:@"DesktopLyrics" fallback:1]);
      // 迷你歌词复用同一扇窗口，切换模式时也不能继承桌面歌词的锁定。
      CHECK(invoke([player.menu itemWithTag:90002]) && [cold selectSkin:@""]);
      player = (SkinPanel *)cold.window.contentView;
      click(player, hitPoint(player, @"minimode"));
      SkinPanel *mini = (SkinPanel *)cold.window.contentView;
      CHECK(cold.mini && !lyric.visible && !lyric.ignoresMouseEvents);
      click(mini, hitPoint(mini, @"lyric"));
      CHECK(lyric.visible && !cold.desktopLyricsMode && cold.desktopLyricsLocked);
      click(mini, hitPoint(mini, @"lyric"));
      CHECK(!lyric.visible && ![config playerValue:@"LyricVisible2" fallback:1]);
      [cold.window close];
    }

    // 整条链路使用 BASS 无声设备，覆盖按键切换、计时、下一首和定位。
    const auto first = root / "测试音乐.wav";
    const auto second = root / "第二首.wav";
    writeSilentWav(first);
    writeSilentWav(second);
    Playback *playback = [[Playback alloc] initSilent:YES];
    auto settings = [[AppearanceSettings alloc] initWithDirectory:url(root)];
    SkinController *music = [[SkinController alloc] initWithData:url(root) resources:resources
      settings:settings playback:playback];
    CHECK([music selectSkin:@""]);
    auto fileURL = [](const fs::path &path) {
      return [NSURL fileURLWithFileSystemRepresentation:path.c_str() isDirectory:NO relativeToURL:nil];
    };
    NSArray *tracks = @[fileURL(first), fileURL(second)];
    // 从已有 XML 冷启动。第一次操作就是右键，未播放、未左键点选。
    @autoreleasepool {
      const auto data = root / "右键";
      playlist::Library stored(data);
      auto list = stored.active();
      list.insert(0, playlist::collect({first, second, first}, false));
      CHECK(stored.save(0, list));
      auto config = [[AppearanceSettings alloc] initWithDirectory:url(data)];
      auto silent = [[Playback alloc] initSilent:YES];
      auto cold = [[SkinController alloc] initWithData:url(data) resources:resources
        settings:config playback:silent];
      NSMenu *mainPopup = [cold popupForResource:138];
      NSMenuItem *lock = [mainPopup itemWithTag:90003];
      CHECK(invoke([mainPopup itemWithTag:90002]));
      [mainPopup.delegate menuNeedsUpdate:mainPopup];
      CHECK(lock.enabled && [lock.title isEqual:@"锁定桌面歌词"]);
      NSImage *closed = lock.image;
      CHECK(invoke(lock));
      [mainPopup.delegate menuNeedsUpdate:mainPopup];
      CHECK([lock.title isEqual:@"解锁桌面歌词"] && lock.image != closed && lock.state);
      CHECK(TTMenuIcon(resources, 32833) && ![lock.image.TIFFRepresentation isEqual:closed.TIFFRepresentation]);
      CHECK(invoke(lock));
      [mainPopup.delegate menuNeedsUpdate:mainPopup];
      CHECK([lock.title isEqual:@"锁定桌面歌词"] && lock.image == closed && !lock.state);
      CHECK(invoke([mainPopup itemWithTag:90002]));
      PlaylistView *v = cold.playlistView;
      NSWindow *window = v.window;
      window.alphaValue = 0;
      window.ignoresMouseEvents = YES;
      [window orderFront:nil];
      [window makeFirstResponder:window.contentView];
      CHECK(!silent.currentTrack && !window.keyWindow);
      NSMenu *menu = contextAt(v, {125, 18});
      [menu.delegate menuWillOpen:menu];
      CHECK(window.firstResponder == v && [v hasListFocus]);
      CHECK([[v valueForKey:@"selection"] isEqual:[NSIndexSet indexSetWithIndex:1]]);
      CHECK(menu && [menu itemWithTag:32531].enabled && !silent.currentTrack);
      [menu.delegate menuDidClose:menu];
      CHECK([v hasListFocus] == window.keyWindow);
      [v selectRange:NSMakeRange(0, 2)];
      menu = contextAt(v, {125, 18});
      CHECK([[v valueForKey:@"selection"] count] == 2);
      CHECK(invoke([menu itemWithTag:32501]) && [silent marked:0]);
      menu = contextAt(v, {125, 35});
      CHECK([[v valueForKey:@"selection"] isEqual:[NSIndexSet indexSetWithIndex:2]]);
      CHECK(invoke([menu itemWithTag:32531]) && silent.library.active().rows.size() == 2);
      CHECK([silent marked:0] && fs::exists(first));
      SkinPanel *panel = (SkinPanel *)window.contentView;
      for (NSView *child in panel.subviews.copy) [child removeFromSuperview];
      auto probe = [[TestPlaylist alloc] initWithPanel:panel playback:silent layout:fileURL(data / "test.xml")];
      NSMenuItem *clear = [contextAt(probe, {125, 18}) itemWithTag:32532];
      CHECK(invoke(clear) && silent.library.active().rows.size() == 2 && [silent marked:0]);
      probe.allowClear = YES;
      CHECK([silent createList:@"另一个列表"] && [probe drop:tracks point:NSMakePoint(125, 4)]);
      CHECK(invoke([contextAt(probe, {125, 4}) itemWithTag:32532]));
      CHECK(silent.library.active().rows.empty() && silent.library.lists()[0].rows.size() == 2);
      [silent selectList:0];
      CHECK([silent marked:0]);
      clear = [contextAt(probe, {125, 18}) itemWithTag:32532];
      CHECK(invoke(clear) && silent.library.active().rows.empty() && !silent.currentTrack);
      CHECK(![silent canPerform:@"stop"] && ![probe canRunMenuCommand:32532]);
      CHECK(playlist::Library(data).active().rows.empty() && fs::exists(first) && fs::exists(second));
      NSMenu *defaultList = contextAt(probe, {4, 4});
      CHECK(![defaultList itemWithTag:32518] && ![defaultList itemWithTag:32514].enabled);
      CHECK([defaultList itemWithTag:32512].enabled && [defaultList itemWithTag:32515].enabled);
      NSMenu *blank = contextAt(probe, {4, 56});
      CHECK(![blank itemWithTag:32512].enabled && [blank itemWithTag:32515].enabled);
      [silent selectList:1];
      CHECK([probe drop:tracks point:NSMakePoint(125, 4)] && [silent playRow:0]);
      [silent selectList:0];
      NSMenu *rightList = contextAt(probe, {4, 18});
      CHECK([rightList itemWithTag:32514].enabled && [rightList itemWithTag:32512].enabled);
      auto output = data / "导出 & 测试.m3u8";
      probe.exportURL = fileURL(output);
      CHECK(invoke([rightList itemWithTag:32512]) && [probe.exportName isEqual:@"另一个列表"]);
      CHECK(silent.library.index() == 0 && silent.currentTrack && fs::exists(output));
      auto exported = playlist::readM3U(probe.exportURL, false);
      CHECK(exported && exported->size() == 2 && exported->front().path == first && exported->back().path == second);
      auto external = data / "外部列表.m3u";
      std::ofstream(external) << "\xef\xbb\xbf#EXTM3U\r\n#EXTINF:2.5,外部,标题\r\n"
        << first.lexically_relative(data).string() << "\r\n#EXTINF:12,跳过\nhttps://example.invalid/test.mp3\n离线.wav\n";
      auto loaded = playlist::readM3U(fileURL(external), false);
      CHECK(loaded && loaded->size() == 2 && loaded->front().title == "外部,标题" &&
            loaded->front().duration == 2500 && loaded->back().title.empty());
      CHECK([config saveValues:@{@"IgnoreBadFiles":@1} inSection:@"PlayList"]);
      probe.importURLs = @[probe.exportURL, fileURL(external)];
      [probe runMenuCommand:32515];
      CHECK(silent.library.lists().size() == 4 && silent.library.active().name == "外部列表");
      CHECK(silent.library.active().rows.size() == 1 && silent.library.active().rows.front().path == first);
      CHECK(playlist::Library(data).lists().size() == 4 && silent.library.playing() == 1);
      auto activeID = silent.library.active().id;
      auto sourceID = silent.library.lists()[1].id;
      const auto &lists = silent.library.lists();
      CHECK(invoke([contextAt(probe, {4, 55}) itemWithTag:32550]));
      CHECK(lists[1].name < lists[2].name && lists[2].name < lists[3].name);
      CHECK(invoke([contextAt(probe, {4, 55}) itemWithTag:32550]));
      CHECK(lists[1].name > lists[2].name && lists[2].name > lists[3].name);
      CHECK(silent.library.active().id == activeID && silent.library.lists()[silent.library.playing()].id == sourceID);
      probe.allowClear = NO;
      CHECK(invoke([rightList itemWithTag:32514]) && silent.library.lists().size() == 4);
      probe.allowClear = YES;
      CHECK(invoke([rightList itemWithTag:32514]) && silent.library.lists().size() == 3);
      CHECK(silent.library.active().id == activeID && !silent.currentTrack && fs::exists(first));
      CHECK(invoke([rightList itemWithTag:32514]) && silent.library.lists().size() == 3);
      auto special = silent.library.active();
      special.rows.resize(2);
      special.rows[0].path = data / "分轨.cue";
      special.rows[0].subTrack = 7;
      special.rows[1].path = data / "打包.zip";
      special.rows[1].member = "音乐/50% & #测试.wav";
      CHECK(playlist::writeM3U8(probe.exportURL, special));
      auto restored = playlist::readM3U(probe.exportURL, false);
      CHECK(restored && restored->size() == 2 && restored->front().subTrack == 7 &&
            restored->back().member == special.rows[1].member);
      CHECK(!playlist::readM3U(probe.exportURL, true));
      std::ofstream(output) << "#EXTM3U\n#EXT-X-TARGETDURATION:5\nsegment.ts\n";
      CHECK(![silent importPlaylist:probe.exportURL] && silent.library.lists().size() == 3);
      [window orderOut:nil];
    }
    StatusControls *buttons = [[StatusControls alloc] initWithPlayback:playback];
    auto button = [&](NSString *key) -> NSButton * {
      for (NSView *child in buttons.subviews)
        if ([child.identifier isEqual:key]) return (NSButton *)child;
      return nil;
    };
    NSButton *prev = button(@"prev"), *toggle = button(@"toggle"), *next = button(@"next");
    CHECK(prev.image.symbolConfiguration && next.image.symbolConfiguration && toggle.image.symbolConfiguration && !toggle.enabled);
    if (getenv("TT_TEST_TRASH_COPY")) {
      auto original = fs::path(argv[1]).parent_path().parent_path() / "audio.m4a";
      auto copy = root / ("TTPlayer-废纸篓测试-" + root.filename().string() + ".m4a");
      CHECK(fs::copy_file(original, copy) && !fs::equivalent(original, copy));
      auto list = playback.library.active();
      list.insert(0, playlist::collect({copy, copy}, false));
      CHECK([playback saveList:list]);
      PlaylistView *v = music.playlistView;
      [v selectRange:NSMakeRange(0, 1)];
      CHECK(![v canRunMenuCommand:32535]);
      CHECK([settings saveValues:@{@"DisableDelFile":@0} inSection:@"PlayList"]);
      [v refreshStyle];
      CHECK([v canRunMenuCommand:32535]);
      [v trashConfirmedPaths:@[@(copy.c_str())]];
      CHECK(fs::exists(original) && !fs::exists(copy) && playback.library.active().rows.empty());
      NSLog(@"已移到废纸篓的测试副本：%@", @(copy.c_str()));
      CHECK([settings saveValues:@{@"DisableDelFile":@1} inSection:@"PlayList"]);
      [v refreshStyle];
    }
    CHECK([playback openFiles:tracks]);
    [buttons menuWillOpen:[NSMenu new]];
    SkinPanel *playerPanel = (SkinPanel *)music.window.contentView;
    [playerPanel setInfoItems:@[@"甲", @"乙"] option:65541];
    CHECK([[playerPanel valueForKey:@"infoTimer"] timeInterval] == 5);
    [playerPanel setInfoItems:@[@"甲", @"乙"] option:65537];
    CHECK([[playerPanel valueForKey:@"infoTimer"] timeInterval] == 1);
    [playerPanel setInfoItems:@[@"甲", @"乙"] option:1];
    CHECK(![playerPanel valueForKey:@"infoTimer"]);
    [playback update:playerPanel];
    CHECK(playback.infoItems.count == 3 && [playback.infoItems.lastObject isEqual:@"长度：0:02"]);
    CHECK([playback.infoItems[1] hasPrefix:@"格式：PCM"] && [playback.infoItems[1] hasSuffix:@"单声道"]);
    auto tips = music.playlistView;
    NSString *tip = [tips view:tips stringForToolTip:0 point:{120, 3} userData:nullptr];
    CHECK([tip containsString:@"单声道"] && [tip containsString:@"0:02"] && [tip containsString:@(first.c_str())]);
    CHECK(![tips view:tips stringForToolTip:0 point:NSMakePoint(3, 3) userData:nullptr]);
    CHECK(!prev.enabled && next.enabled && toggle.image.symbolConfiguration && [toggle.toolTip isEqual:@"暂停"]);
    CHECK(render(buttons, @"菜单栏控制"));
    [toggle performClick:nil];
    CHECK([playback canPerform:@"play"] && [toggle.toolTip isEqual:@"播放"] && toggle.image);
    [toggle performClick:nil];
    [next performClick:nil];
    CHECK([playback marked:1] && prev.enabled && !next.enabled);
    [prev performClick:nil];
    CHECK([playback marked:0] && !prev.enabled && next.enabled);
    main = (SkinPanel *)music.window.contentView;
    CHECK([main stateForControl:@"progress"] != 3 && [main stateForControl:@"stop"] != 3);
    CHECK([main stateForControl:@"prev"] == 3 && [main stateForControl:@"next"] != 3);
    NSPoint pause = hitPoint(main, @"pause");
    CHECK(pause.x > 0);
    click(main, pause);
    CHECK([playback canPerform:@"play"] && ![playback canPerform:@"pause"]);
    NSRect track = [main frameForControl:@"progress"];
    click(main, {NSMidX(track), NSMidY(track)});
    click(main, hitPoint(main, @"led"));
    CHECK(!playback.elapsed && [settings playerValue:@"ShowElapsedTime" fallback:-1] == 0);
    CHECK(render(main, @"暂停与定位"));
    click(main, hitPoint(main, @"play"));
    CHECK([playback canPerform:@"pause"]);
    click(main, hitPoint(main, @"next"));
    CHECK([main stateForControl:@"prev"] != 3 && [main stateForControl:@"next"] == 3);
    click(main, hitPoint(main, @"prev"));
    CHECK([main stateForControl:@"prev"] == 3);
    click(main, hitPoint(main, @"stop"));
    CHECK([main stateForControl:@"progress"] == 3 && [main stateForControl:@"stop"] == 3);
    CHECK([playback canPerform:@"play"]);
    NSMenu *playMenu = [music playbackMenu];
    NSMenuItem *startItem = [playMenu itemWithTitle:@"播放"];
    CHECK([music validateMenuItem:startItem]);
    CHECK([NSApp sendAction:startItem.action to:music from:startItem]);
    CHECK(![music validateMenuItem:startItem]);
    [playback seek:9400 final:YES];
    NSDate *limit = [NSDate dateWithTimeIntervalSinceNow:2];
    while ([playback canPerform:@"next"] && limit.timeIntervalSinceNow > 0)
      [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.025]];
    CHECK([playback canPerform:@"prev"] && [playback canPerform:@"pause"]);
    CHECK([music selectSkin:@""] && [playback canPerform:@"pause"]);
    [playback seek:9600 final:YES];
    limit = [NSDate dateWithTimeIntervalSinceNow:2];
    while ([playback canPerform:@"pause"] && limit.timeIntervalSinceNow > 0)
      [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.025]];
    CHECK(![playback canPerform:@"stop"] && [playback canPerform:@"play"]);
    auto playlistPanel = [&] { return (SkinPanel *)[music windowForRole:@"playlist"].contentView; };
    auto view = [&] { return (PlaylistView *)playlistPanel().subviews.firstObject; };
    auto testList = [&](const fs::path &layout) {
      SkinPanel *panel = playlistPanel();
      for (NSView *v in panel.subviews.copy) [v removeFromSuperview];
      return [[TestPlaylist alloc] initWithPanel:panel playback:playback layout:fileURL(layout)];
    };
    CHECK([view() isKindOfClass:PlaylistView.class] && view().commands.numberOfItems == 7);
    mouse(view(), NSEventTypeLeftMouseDown, {126, 18}, 2);
    mouse(view(), NSEventTypeLeftMouseUp, {126, 18}, 2);
    CHECK([playback marked:1]);
    NSMenu *songs = [music.window.contentView.menu itemWithTag:151].submenu;
    [songs.delegate menuNeedsUpdate:songs];
    [songs update];
    CHECK(songs.numberOfItems == 2 && [songs itemAtIndex:1].state);
    auto smallList = playback.library.active();
    auto longList = smallList;
    for (int i = 0; i < 55; ++i) {
      auto track = smallList.rows[0];
      track.title = "歌曲 " + std::to_string(i + 3);
      track.artist = "演唱者";
      track.album = "专辑";
      longList.insert(longList.rows.size(), {track});
    }
    CHECK([playback saveList:longList]);
    for (int index : {0, 1, 28, 55, 56}) {
      CHECK([playback playRow:index]);
      [songs.delegate menuNeedsUpdate:songs];
      [songs update];
      NSScrollView *scroll = (NSScrollView *)[songs itemAtIndex:0].view;
      CHECK(songs.numberOfItems == 1 && [scroll isKindOfClass:NSScrollView.class]);
      NSRect visible = scroll.documentVisibleRect;
      NSView *document = scroll.documentView;
      CGFloat rowHeight = NSHeight(document.bounds) / longList.rows.size();
      if (index < 2) CHECK(NSMinY(visible) == 0);
      if (index > 54) CHECK(NSMaxY(visible) == NSHeight(document.bounds));
      if (index == 28) {
        CHECK(NSMidY(visible) == (index + .5) * rowHeight);
        CHECK(playback.infoItems.count == 6 && [playback.infoItems[2] isEqual:@"艺术家：演唱者"]);
        [scroll.contentView scrollToPoint:NSMakePoint(0, 4 * rowHeight)];
        mouse(document, NSEventTypeLeftMouseUp, {50, 5.5 * rowHeight});
        CHECK([playback marked:5]);
      }
    }
    // 经窗口命中和第一响应者分发，避免直接调用列表的按键方法掩盖焦点问题。
    NSWindow *listWindow = playlistPanel().window;
    listWindow.alphaValue = 0;
    listWindow.ignoresMouseEvents = YES;
    [listWindow orderFront:nil];
    [listWindow makeFirstResponder:playlistPanel()];
    auto sendMouse = [&](NSEventType type, NSPoint point) {
      [listWindow sendEvent:[NSEvent mouseEventWithType:type location:[view() convertPoint:point toView:nil]
        modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:listWindow.windowNumber
        context:nil eventNumber:1 clickCount:1 pressure:1]];
    };
    auto sendKey = [&](unsigned short code, unichar key, NSEventModifierFlags flags = 0) {
      NSString *text = [NSString stringWithCharacters:&key length:1];
      [listWindow sendEvent:[NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint
        modifierFlags:flags timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:listWindow.windowNumber
        context:nil characters:text charactersIgnoringModifiers:text isARepeat:NO keyCode:code]];
    };
    auto focusRow = [&] { return playback.library.active().find(playback.library.active().caret); };
    auto top = [&] { return [[view() valueForKey:@"top"] integerValue]; };
    sendMouse(NSEventTypeLeftMouseDown, {126, 5});
    sendMouse(NSEventTypeLeftMouseUp, {126, 5});
    CHECK(listWindow.firstResponder == view() && focusRow() == 0);
    sendKey(36, NSCarriageReturnCharacter);
    CHECK([playback marked:0]);
    sendKey(125, NSDownArrowFunctionKey, NSEventModifierFlagFunction);
    CHECK(focusRow() == 1 && [playback marked:0]);
    sendKey(76, NSEnterCharacter, NSEventModifierFlagNumericPad);
    CHECK([playback marked:1]);
    NSInteger page = view().capacity;
    sendKey(121, NSPageDownFunctionKey, NSEventModifierFlagFunction);
    CHECK(focusRow() == size_t(page + 1) && top() == 2);
    sendKey(116, NSPageUpFunctionKey, NSEventModifierFlagFunction);
    CHECK(focusRow() == 1 && top() == 1);
    sendKey(126, NSUpArrowFunctionKey, NSEventModifierFlagShift);
    CHECK(focusRow() == 0 && top() == 0 && [[view() valueForKey:@"selection"] count] == 2);
    sendKey(119, NSEndFunctionKey);
    sendKey(121, NSPageDownFunctionKey);
    CHECK(focusRow() == 56 && top() == 57 - page);
    sendKey(115, NSHomeFunctionKey);
    sendKey(116, NSPageUpFunctionKey);
    CHECK(focusRow() == 0 && top() == 0);
    [view() selectRange:NSMakeRange(1, 1)];
    [view() insertText:@"3" replacementRange:NSMakeRange(NSNotFound, 0)];
    CHECK(focusRow() == 2);
    [view() selectRange:NSMakeRange(0, 1)];
    CGFloat x = NSWidth(view().bounds) - playlistPanel().scrollbarWidth / 2;
    CGFloat h = NSHeight(view().bounds);
    CHECK(playlistPanel().scrollThumbs.count == 3 && playlistPanel().scrollButtons.count == 3);
    sendMouse(NSEventTypeLeftMouseDown, {x, 16});
    sendMouse(NSEventTypeLeftMouseDragged, {x, h + 40});
    sendMouse(NSEventTypeLeftMouseUp, {x, h + 40});
    CHECK(top() == 57 - page && focusRow() == 0 && [playback marked:1]);
    click(view(), {x, 2});
    CHECK(top() == 56 - page);
    click(view(), {x, 10});
    CHECK(top() == 56 - 2 * page);
    click(view(), {x, h - 2});
    CHECK(top() == 57 - 2 * page);
    [listWindow orderOut:nil];
    CHECK([playback saveList:smallList] && [playback playRow:1]);
    [songs.delegate menuNeedsUpdate:songs];
    CHECK(songs.numberOfItems == 2 && [songs itemAtIndex:1].state);
    NSMenu *control = [music.window.contentView.menu itemWithTag:141].submenu;
    [control.delegate menuNeedsUpdate:control];
    [control update];
    CHECK([control itemWithTag:32000].hidden && ![control itemWithTag:32001].hidden);
    CHECK([control itemWithTag:32003].enabled && [control itemWithTag:57602].enabled);
    auto slide = [&](CGFloat x, CGFloat offset = 0) {
      NSPoint start = NSMakePoint(NSMinX(view().dividerRect) + offset, 13);
      mouse(view(), NSEventTypeLeftMouseDown, start);
      mouse(view(), NSEventTypeLeftMouseDragged, {x, 13});
      mouse(view(), NSEventTypeLeftMouseUp, {x, 13});
    };
    CHECK(NSMinX(view().dividerRect) == 55 && NSWidth(view().dividerRect) == 1);
    CHECK(NSWidth(view().dividerHitRect) == 5 && NSMinX(view().dividerHitRect) == 53);
    slide(97, -2);
    CHECK(NSMinX(view().dividerRect) == 99 && [[settings history:@"SplitOnLists"] isEqual:@"99"]);
    CHECK([playback marked:1] && [music selectSkin:@""]);
    CHECK(NSMinX(view().dividerRect) == 99);
    slide(-40);
    CHECK(NSMinX(view().dividerRect) == 0);
    CHECK(NSMinX(view().dividerHitRect) == 0 && NSWidth(view().dividerHitRect) == 5);
    slide(1000, 4);
    CHECK(NSMaxX(view().dividerRect) == NSWidth(view().bounds) - 24);
    slide(77);
    CHECK([playback marked:1] && NSMinX(view().dividerRect) == 77);
    NSBitmapImageRep *lines = snapshot(view());
    NSInteger xLine = lround(77 * lines.pixelsWide / NSWidth(view().bounds));
    NSColor *lineColor = [lines colorAtX:xLine y:0];
    CHECK(lineColor.alphaComponent == 1);
    for (NSInteger y = 1; y < lines.pixelsHigh; ++y)
      CHECK([[lines colorAtX:xLine y:y] isEqual:lineColor]);
    CHECK(![[lines colorAtX:xLine - 1 y:lines.pixelsHigh - 1] isEqual:lineColor]);
    NSMenu *catalogueMenu = contextAt(view(), {4, 4});
    CHECK([catalogueMenu itemWithTag:32513].enabled && [catalogueMenu itemWithTag:32516].enabled);
    NSMenu *toolbar = view().commands;
    NSMenu *addMenu = [toolbar itemWithTitle:@"添加"].submenu;
    NSMenu *listMenu = [toolbar itemWithTitle:@"列表"].submenu;
    CHECK(listMenu.showsStateColumn && [listMenu itemWithTitle:@"显示列表目录"].state);
    NSMenu *findMenu = [toolbar itemWithTitle:@"查找"].submenu;
    NSMenu *editMenu = [toolbar itemWithTitle:@"编辑"].submenu;
    CHECK(editMenu.numberOfItems == 5);
    CHECK(![addMenu itemWithTitle:@"本地搜索…"] && [addMenu itemWithTitle:@"添加 URL"] &&
          ![addMenu itemWithTitle:@"添加 URL"].enabled);
    CHECK(![listMenu itemWithTitle:@"打开列表…"] && [listMenu itemWithTag:32516] &&
          [listMenu itemWithTag:32550]);
    CHECK([findMenu itemWithTag:32572] && [editMenu itemWithTag:32565] &&
          [editMenu itemWithTag:32567] && [editMenu itemWithTag:32566] &&
          [editMenu itemWithTag:32502]);
    NSMenu *single = contextAt(view(), {115, 4});
    CHECK([single itemWithTag:32501].enabled && [single itemWithTag:32502].enabled);
    CHECK(![single itemWithTag:32535].enabled && ![single itemWithTag:32525]);
    [view() selectRange:NSMakeRange(0, 2)];
    NSMenu *multiple = contextAt(view(), {115, 4});
    for (NSMenu *menu in @[single, multiple]) {
      [menu update];
      CHECK(!menu.showsStateColumn && [menu itemWithTag:32532].image.size.width == 18);
      NSInteger expected[] = {32501, 32502, 0, 32531, 32535, 32532, 0, 32503, 0, 32508, 0, 32509};
      CHECK(menu.numberOfItems == std::size(expected));
      for (NSInteger i = 0; i < menu.numberOfItems; ++i) {
        NSMenuItem *item = [menu itemAtIndex:i];
        if (!expected[i]) { CHECK(item.separatorItem); continue; }
        CHECK(item.tag == expected[i] && !item.submenu);
        CHECK(item.enabled == (item.tag != 32535 && item.tag != 32503));
      }
      CHECK(![menu itemWithTag:32503].action && [[menu itemWithTag:32532].title isEqual:@"清空列表"]);
    }
    NSMenu *blank = contextAt(view(), {115, 54});
    CHECK(blank.numberOfItems == 7 && ![[blank itemAtIndex:0].submenu itemWithTag:32524]);
    CHECK(![[blank itemAtIndex:1].submenu itemWithTag:32535].enabled);
    CHECK(contextAt(view(), {78, 2}) == nil);
    // 默认皮肤的选中文字和高亮都可能是白色，用不同的覆盖色验证优先级。
    const auto colors = root / "colors.xml";
    std::ofstream(colors) << R"(<ttplayer><PlayList Color_Hilight="#00ff00" Color_SelText="#ff0000"
      Color_Select="#ff00ff" Color_Duration="#0000ff"/></ttplayer>)";
    TestPlaylist *probe = testList(colors);
    NSColor *highlight = [NSColor colorWithSRGBRed:0 green:1 blue:0 alpha:1];
    NSColor *selected = [NSColor colorWithSRGBRed:1 green:0 blue:0 alpha:1];
    NSColor *duration = [NSColor colorWithSRGBRed:0 green:0 blue:1 alpha:1];
    NSString *catalogue = @(playback.library.active().name.c_str());
    [playback perform:@"pause"];
    snapshot(probe);
    CHECK([probe.colors[catalogue] isEqual:highlight] && [probe.colors[@"2."] isEqual:highlight]);
    CHECK([probe.colors[@"00:02"] isEqual:duration]);
    // 选中行的上下边缘和内部必须同色，两栏都不能再画渐变或焦点框。
    auto solidRow = [&](NSInteger x) {
      NSBitmapImageRep *rep = snapshot(probe);
      CGFloat scale = rep.pixelsWide / NSWidth(probe.bounds);
      NSColor *fill = [rep colorAtX:(x + 1) * scale y:2 * scale];
      for (int y = 0; y < (probe.listFont.pointSize + 4) * scale; ++y)
        if (![[rep colorAtX:x * scale y:y] isEqual:fill]) return false;
      NSColor *rgb = [fill colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
      return rgb.redComponent > .9 && rgb.blueComponent > .9 && rgb.greenComponent < .4;
    };
    probe.focused = YES;
    click(probe, {124, 18});
    snapshot(probe);
    CHECK([probe.colors[@"2."] isEqual:selected] && [probe.colors[catalogue] isEqual:highlight]);
    click(probe, {124, 2});
    CHECK(solidRow(NSMaxX(probe.dividerRect)));
    CHECK([probe.colors[@"1."] isEqual:selected] && [probe.colors[@"2."] isEqual:highlight]);
    click(probe, {4, 2});
    CHECK(solidRow(0));
    CHECK([probe.colors[catalogue] isEqual:selected] && ![probe.colors[@"1."] isEqual:selected]);
    CGFloat base = NSHeight(probe.numbers[@"1."].rectValue);
    std::ofstream(colors) << R"(<ttplayer><PlayList RowHeightMultiplier="2.0" Color_Hilight="#00ff00"
      Color_SelText="#ff0000" Color_Select="#ff00ff" Color_Duration="#0000ff"/></ttplayer>)";
    [probe refreshStyle];
    click(probe, {124, base + 2});
    snapshot(probe);
    CHECK(NSMinY(probe.numbers[@"2."].rectValue) == 2 * base);
    CHECK(render(probe, @"列表双倍行高"));
    CHECK(probe.capacity == floor(NSHeight(probe.bounds) / (2 * base)));
    CHECK([probe.colors[@"1."] isEqual:selected] && [probe.colors[@"2."] isEqual:highlight]);
    click(probe, {4, base + 2});
    snapshot(probe);
    CHECK([probe.colors[catalogue] isEqual:selected]);
    click(probe, {4, 2 * base + 3});
    snapshot(probe);
    CHECK([probe.colors[catalogue] isEqual:highlight] && [playback marked:1]);
    [playback perform:@"play"];
    CHECK([music selectSkin:@""]);
    CHECK([view() drop:tracks point:NSMakePoint(120, 1)]);
    CHECK(playback.library.active().rows.size() == 4 && [playback marked:3]);
    CHECK(render(playlistPanel(), @"列表插入"));
    NSMenuItem *reverse = [[view().commands itemWithTitle:@"排序"].submenu itemWithTitle:@"反转顺序"];
    CHECK(reverse && [NSApp sendAction:reverse.action to:reverse.target from:reverse]);
    CHECK([playback marked:0]);
    mouse(view(), NSEventTypeLeftMouseDown, {123, 1});
    mouse(view(), NSEventTypeLeftMouseDragged, {123, 35});
    mouse(view(), NSEventTypeLeftMouseUp, {123, 35});
    CHECK([playback marked:1]);
    CHECK([view() drop:tracks point:NSMakePoint(5, 36)]);
    CHECK(playback.library.lists().size() == 2 && playback.library.index() == 1);
    CHECK(![playback marked:0] && [playback canPerform:@"pause"]);
    CHECK([view() drop:tracks point:NSMakePoint(5, 4)]);
    CHECK(playback.library.lists()[0].rows.size() == 6 && playback.library.active().rows.size() == 2);
    NSMenu *otherList = contextAt(view(), {4, 4});
    CHECK(playback.library.index() == 1 && [otherList itemWithTag:32517].enabled);
    NSWindow *catalogueWindow = playlistPanel().window;
    catalogueWindow.alphaValue = 0;
    catalogueWindow.ignoresMouseEvents = YES;
    [catalogueWindow orderFront:nil];
    auto editor = [&]() -> NSTextView * {
      for (NSView *child in view().subviews) {
        if ([child.identifier isEqual:@"PlaylistName"])
          return (NSTextView *)[(NSTextField *)child currentEditor];
      }
      return nil;
    };
    CHECK(invoke([otherList itemWithTag:32516]) && editor());
    CHECK(editor().selectedRange.length == editor().string.length);
    editor().string = @"保留原名";
    editor().selectedRange = NSMakeRange(0, 0);
    NSEvent *selectName = [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint
      modifierFlags:NSEventModifierFlagCommand timestamp:0 windowNumber:catalogueWindow.windowNumber
      context:nil characters:@"a" charactersIgnoringModifiers:@"a" isARepeat:NO keyCode:0];
    CHECK([view() performKeyEquivalent:selectName] && editor().selectedRange.length == 4);
    [editor() doCommandBySelector:@selector(cancelOperation:)];
    CHECK(!editor() && playback.library.index() == 1 && playback.library.lists()[0].name != "保留原名");
    NSEvent *f2 = [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint
      modifierFlags:NSEventModifierFlagFunction timestamp:0 windowNumber:catalogueWindow.windowNumber
      context:nil characters:@"\uf705" charactersIgnoringModifiers:@"\uf705" isARepeat:NO keyCode:120];
    [view() keyDown:f2];
    CHECK(editor());
    editor().string = @"收藏 & 练习";
    [editor() doCommandBySelector:@selector(insertNewline:)];
    CHECK(!editor() && playback.library.lists()[0].name == "收藏 & 练习" && playback.library.index() == 1);
    CHECK(catalogueWindow.firstResponder == view() && [playback canPerform:@"pause"]);
    CHECK(invoke([[view().commands itemWithTitle:@"列表"].submenu itemWithTitle:@"重命名"]) && editor());
    editor().string = @"";
    [editor() doCommandBySelector:@selector(insertNewline:)];
    CHECK(!editor() && playback.library.lists()[0].name == "收藏 & 练习");
    CHECK(invoke([otherList itemWithTag:32516]) && editor());
    editor().string = @"默认列表";
    [catalogueWindow makeFirstResponder:view()];
    CHECK(!editor() && playback.library.lists()[0].name == "默认列表" && playback.library.index() == 1);
    [catalogueWindow orderOut:nil];
    CHECK(invoke([otherList itemWithTag:32517]) && playback.library.index() == 0);
    NSMenu *blankList = contextAt(view(), {4, 53});
    CHECK(![blankList itemWithTag:32514].enabled && ![blankList itemWithTag:32516].enabled);
    CHECK([playback marked:1]);
    click(view(), {122, 35});
    const auto caret = playback.library.active().rows[2].id;
    CHECK(playback.library.active().caret == caret && [playback marked:1]);
    click(view(), {4, 18});
    CHECK(playback.library.index() == 1 && ![playback marked:1]);
    click(view(), {4, 1});
    CHECK(playback.library.active().caret == caret && [playback marked:1]);
    mouse(view(), NSEventTypeLeftMouseDown, {4, 1}, 2);
    mouse(view(), NSEventTypeLeftMouseUp, {4, 1}, 2);
    CHECK([playback marked:2]);
    click(view(), {4, 55});
    CHECK(playback.library.index() == 0 && [playback marked:2]);
    NSMenu *options = [view().commands itemWithTag:150].submenu;
    CHECK(invoke([options itemWithTag:32587]) && playback.playFollowCursor);
    CHECK([settings playerValue:@"PlayFollowCursor" fallback:0] == 1);
    [view() selectRange:NSMakeRange(4, 1)];
    CHECK([playback marked:2]);
    [playback perform:@"prev"];
    CHECK([playback marked:1]);
    [playback perform:@"next"];
    CHECK([playback marked:4]);
    [playback perform:@"next"];
    CHECK([playback marked:5]);
    CHECK([playback playRow:1]);
    [view() selectRange:NSMakeRange(4, 1)];
    [playback selectList:1];
    [playback selectList:0];
    [playback perform:@"next"];
    CHECK([playback marked:2]);
    [view() selectRange:NSMakeRange(3, 1)];
    [playback rememberRow:5];
    [playback perform:@"next"];
    CHECK([playback marked:3]);
    [music selectMode:1];
    [view() selectRange:NSMakeRange(0, 1)];
    [playback seek:9600 final:YES];
    limit = [NSDate dateWithTimeIntervalSinceNow:2];
    while (![playback marked:0] && limit.timeIntervalSinceNow > 0)
      [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.025]];
    CHECK([playback marked:0]);
    [music selectMode:2];
    CHECK(invoke([options itemWithTag:32587]) && !playback.playFollowCursor);
    CHECK([playback playRow:5]);
    [playback selectList:1];
    CHECK([music saveSession]);
    CHECK([settings playerValue:@"ActiveList" fallback:-1] == 1);
    CHECK([settings playerValue:@"PlayLists" fallback:-1] == 2);
    CHECK([settings playerValue:@"Volume" fallback:-1] == music.volume);
    CHECK([settings playerValue:@"Mute" fallback:-1] == music.muted);
    CHECK([settings playerValue:@"PlayMode" fallback:-1] == playback.mode);
    CHECK([settings playerValue:@"ShowElapsedTime" fallback:-1] == playback.elapsed);
    CHECK([settings playerValue:@"PlayingTime" fallback:-1] >= 0);
    CHECK([[settings playerString:@"PlayingFileName"] isEqual:fileURL(second).path]);
    CHECK(!fs::exists(root / "PlayList/Index.xml"));
    Playback *restored = [[Playback alloc] initSilent:YES];
    [restored configure:url(root) settings:settings];
    CHECK(restored.library.index() == 1 && ![restored marked:0]);
    CHECK(restored.library.lists()[0].current == playback.library.lists()[0].rows[5].id);
    [playback selectList:0];
    playback.autoSwitch = YES;
    [playback seek:9600 final:YES];
    limit = [NSDate dateWithTimeIntervalSinceNow:2];
    while (playback.library.index() == 0 && limit.timeIntervalSinceNow > 0)
      [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.025]];
    CHECK(playback.library.index() == 1 && [playback marked:0]);
    [playback perform:@"stop"];
    CHECK(![playback marked:0]);
    CHECK([view() drop:tracks point:NSMakePoint(130, 18)]);
    CHECK(![playback canPerform:@"pause"]);
    [catalogueWindow orderFront:nil];
    CHECK(invoke([contextAt(view(), {4, 52}) itemWithTag:32513]) && editor());
    CHECK(playback.library.active().name == "新列表3");
    editor().string = @"后台测试";
    click(view(), {120, 3});
    CHECK(!editor() && playback.library.active().name == "后台测试");
    [catalogueWindow orderOut:nil];
    CHECK([settings saveValues:@{@"ReadInfoMode":@1} inSection:@"PlayList"]);
    [playback reloadListOptions];
    NSArray *bulk = @[tracks[0], tracks[1], tracks[0], tracks[1], tracks[0], tracks[1]];
    CHECK([playback openFiles:bulk]);
    CHECK([playback openFiles:@[tracks[0]]]);
    [playback perform:@"stop"];
    [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.12]];
    CHECK(playback.library.active().rows.size() == 1 && playback.library.active().rows[0].id == 7);
    [playback removeListAtIndex:playback.library.index()];
    CHECK([playback createList:@"本地音乐"]);
    [settings saveHistory:@"测试记录" folder:YES recursive:NO];
    CHECK(!settings.recursive && [[settings history:@"Folder"] isEqual:@"测试记录"]);
    NSString *samplePath = NSProcessInfo.processInfo.environment[@"TT_TEST_MUSIC"];
    if (samplePath.length) {
      NSURL *samples = [NSURL fileURLWithPath:samplePath isDirectory:YES];
      CHECK([view() drop:@[samples] point:NSMakePoint(128, 1)]);
      limit = [NSDate dateWithTimeIntervalSinceNow:4];
      while (std::any_of(playback.library.active().rows.begin(), playback.library.active().rows.end(),
                         [](const auto &t) { return !t.duration; }) && limit.timeIntervalSinceNow > 0)
        [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.025]];
      const auto &rows = playback.library.active().rows;
      CHECK(rows.size() == 6);
      for (const auto &track : rows) CHECK(track.duration > 0 && track.path.is_absolute());
      size_t sample = 1;
      for (size_t i = 0; i < rows.size(); ++i)
        if (rows[i].path.extension() == ".ogg") sample = i;
      CHECK([playback playRow:sample]);
      [view() selectRange:NSMakeRange(2, 1)];
      CHECK(render(playlistPanel(), @"本地音乐"));
      if (fs::exists(root / "Skin/Classic.skn")) {
        CHECK([music selectSkin:@"Classic.skn"]);
        CHECK(render(playlistPanel(), @"Classic本地音乐"));
      }
      if (fs::exists(root / "Skin/TT601 for 5.0.1.skn")) {
        CHECK([music selectSkin:@"TT601 for 5.0.1.skn"]);
        CHECK(render((SkinPanel *)music.window.contentView, @"TT601主面板"));
        SkinPanel *panel = playlistPanel();
        auto skinFile = root / "Skin/TT601 for 5.0.1.skn.xml";
        TestPlaylist *list = testList(skinFile);
        CHECK([playback marked:sample] && render(panel, @"TT601播放高亮"));
        list.focused = YES;
        click(list, {122, 35});
        CHECK([playback marked:sample] && render(panel, @"TT601文件选中"));
        NSRect original = panel.window.frame;
        NSRect expanded = original;
        expanded.size.width += 101;
        expanded.size.height += 93;
        expanded.origin.y -= 93;
        [panel.window setFrame:expanded display:NO];
        CHECK(NSEqualRects(list.frame, panel.listBounds));
        CHECK([playback marked:sample] && render(panel, @"TT601拉伸后选中与高亮"));
        [panel.window setFrame:original display:NO];
        click(list, {4, 35});
        CHECK([playback marked:sample] && render(panel, @"TT601列表选中"));
        click(list, {4, 65});
        CHECK([playback marked:sample] && render(panel, @"TT601目录空白"));
        [catalogueWindow orderFront:nil];
        CHECK(invoke([contextAt(list, {4, 19}) itemWithTag:32516]) && editor());
        CHECK(render(panel, @"TT601就地重命名"));
        [editor() doCommandBySelector:@selector(cancelOperation:)];
        [catalogueWindow orderOut:nil];
        auto many = playback.library.active();
        while (many.rows.size() < 145) {
          auto song = many.rows[many.rows.size() % 6];
          many.insert(many.rows.size(), {song});
        }
        CHECK([playback saveList:many]);
        expanded = original;
        expanded.size.height += 180;
        [panel.window setFrame:expanded display:NO];
        CHECK(panel.scrollThumbs.firstObject.size.height == 72);
        click(list, {124, 6});
        [list selectRange:NSMakeRange(104, 1)];
        list.focused = YES;
        CHECK(render(panel, @"TT601滚动条"));
        music.skinScalePercent = 150;
        CHECK(render(panel, @"TT601列表150"));
        SkinPanel *scaled = (SkinPanel *)music.window.contentView;
        CHECK(render(scaled, @"TT601主面板150"));
        BOOL mutedBefore = music.muted;
        click(scaled, hitPoint(scaled, @"mute"));
        CHECK(music.muted != mutedBefore);
        click(scaled, hitPoint(scaled, @"mute"));
        music.skinScalePercent = 100;
        CHECK(render(panel, @"TT601列表100"));
        NSRect two = list.numbers[@"99."].rectValue, three = list.numbers[@"100."].rectValue;
        CHECK(NSWidth(two) > 0 && NSWidth(two) == NSWidth(three) && NSMaxX(two) == NSMaxX(three));
        auto style = [[AppearanceSettings alloc] initWithFile:[NSURL fileURLWithPath:@(skinFile.c_str())]];
        CHECK([style saveValues:@{@"RowHeightMultiplier":@"1.2"} inSection:@"PlayList"]);
        [list refreshStyle];
        CHECK(render(panel, @"TT601行高1.2"));
        CHECK(NSHeight(list.numbers[@"100."].rectValue) == round(NSHeight(three) * 1.2));
        CHECK([style saveValues:@{@"RowHeightMultiplier":@"1.0"} inSection:@"PlayList"]);
        [list refreshStyle];
        [panel.window setFrame:original display:NO];
        for (int i = 0; i < 10; ++i)
          CHECK(([playback createList:[NSString stringWithFormat:@"滚动测试 %d", i]]));
        [playback selectList:0];
        CHECK(view() == list && listWindow == panel.window);
        [listWindow orderFront:nil];
        click(list, {6, 3});
        sendKey(121, NSPageDownFunctionKey);
        CHECK(playback.library.index() == size_t(list.capacity));
        sendKey(115, NSHomeFunctionKey);
        CHECK(playback.library.index() == 0);
        CGFloat gripX = NSMinX(list.dividerRect) - panel.scrollbarWidth / 2;
        sendMouse(NSEventTypeLeftMouseDown, {gripX, 15});
        sendMouse(NSEventTypeLeftMouseDragged, {gripX, NSHeight(list.bounds)});
        sendMouse(NSEventTypeLeftMouseUp, {gripX, NSHeight(list.bounds)});
        CHECK([[list valueForKey:@"listTop"] integerValue] == NSInteger(playback.library.lists().size()) - list.capacity);
        CHECK(playback.library.index() == 0);
        auto cleanup = playback.library.active();
        auto duplicate = cleanup.rows.front();
        duplicate.id = cleanup.next++;
        cleanup.rows.push_back(duplicate);
        CHECK([playback saveList:cleanup]);
        const auto withDuplicate = playback.library.active().rows.size();
        [list runMenuCommand:32533];
        CHECK(playback.library.active().rows.size() + 1 == withDuplicate);
        cleanup = playback.library.active();
        auto missing = cleanup.rows.front();
        missing.id = cleanup.next++;
        missing.path = root / "不存在的音频.mp3";
        cleanup.rows.push_back(missing);
        CHECK([playback saveList:cleanup]);
        const auto withMissing = playback.library.active().rows.size();
        [list runMenuCommand:32534];
        CHECK(playback.library.active().rows.size() + 1 == withMissing);
      auto beforeSort = playback.library.active();
      CHECK(beforeSort.rows.size() >= 2);
      auto sortable = beforeSort;
      sortable.rows[0].title = "a-sort-test";
      sortable.rows[1].title = "z-sort-test";
      CHECK([playback saveList:sortable]);
      [list runMenuCommand:32541];
      CHECK(playback.library.active().rows[0].title == "a-sort-test");
      [list runMenuCommand:32541];
      CHECK(playback.library.active().rows[0].title == "z-sort-test");
      CHECK([playback saveList:beforeSort]);
        [listWindow orderOut:nil];
      }
      [playback perform:@"stop"];
    }
    if ([playback canPerform:@"closeFile"]) {
      NSMenu *file = [music.window.contentView.menu itemWithTag:141].submenu;
      [file update];
      CHECK(invoke([file itemWithTag:57602]));
      CHECK(![playback canPerform:@"closeFile"] && !playback.currentTrack);
      CHECK(![settings playerString:@"PlayingFileName"].length);
    }
    [music.window close];

    const auto testFile = root / "Skin" / "示例.skn";
    const auto sidecar = root / "Skin" / "示例.skn.xml";
    fs::copy_file(fs::path(argv[2]) / "Skin/Default.skn", testFile);
    std::ofstream(sidecar) << "keep";
    CHECK([controller selectSkin:@"示例.skn"]);
    CHECK(![controller selectSkin:@"../示例.skn"]);
    CHECK([controller.selectedName isEqual:@"示例.skn"]);
    NSData *before = [NSData dataWithContentsOfURL:[url(root) URLByAppendingPathComponent:@"TTPlayer.xml"]];
    for (int test = 0; test < 3; ++test) {
      if (test == 0) fs::remove(testFile);
      if (test == 1) std::ofstream(testFile) << "corrupt";
      if (test == 2) fs::remove_all(root / "Skin");
      auto fallback = start();
      CHECK(fallback && !fallback.selectedName.length);
      CHECK(fallback.window.contentView.frame.size.width == 327);
      CHECK(![fallback selectSkin:@"示例.skn"] && !fallback.selectedName.length);
      if (test != 2) CHECK(fs::file_size(sidecar) == 4);
      CHECK([before isEqual:[NSData dataWithContentsOfURL:[url(root) URLByAppendingPathComponent:@"TTPlayer.xml"]]]);
      [fallback.window close];
    }
    fs::create_directory(root / "Skin");
    fs::copy_file(fs::path(argv[2]) / "Skin/Default.skn", testFile);
    auto recovered = start();
    CHECK([recovered.selectedName isEqual:@"示例.skn"]);
    CHECK([recovered selectSkin:@""]);
    auto builtin = start();
    CHECK(builtin && !builtin.selectedName.length);
    [builtin.window close];
    [recovered.window close];
    [controller.window close];
    fs::remove_all(root);
    NSLog(@"%zu 套皮肤、恢复与回退通过", count);
    return 0;
  }
}
