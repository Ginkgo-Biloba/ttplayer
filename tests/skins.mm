#import "PlaylistView.h"
#import "AppearanceSettings.h"
#import "Playback.h"
#include "SilentWav.hpp"
#import "SkinController.h"
#import "SkinPanel.h"
#include <filesystem>
#include <fstream>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { NSLog(@"失败，第 %d 行：%s", __LINE__, #x); return 1; } } while (0)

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

static void click(SkinPanel *panel, NSPoint point) {
  mouse(panel, NSEventTypeLeftMouseDown, point);
  mouse(panel, NSEventTypeLeftMouseUp, point);
}

static bool render(SkinPanel *panel, NSString *name) {
  if (!panel) return false;
  NSBitmapImageRep *bitmap = [panel bitmapImageRepForCachingDisplayInRect:panel.bounds];
  [panel cacheDisplayInRect:panel.bounds toBitmapImageRep:bitmap];
  if (!bitmap.bitmapData || bitmap.pixelsWide < panel.bounds.size.width) return false;
  NSString *output = NSProcessInfo.processInfo.environment[@"TT_SKIN_PREVIEWS"];
  if (!output.length) return true;
  NSString *file = [output stringByAppendingPathComponent:[name stringByAppendingString:@".png"]];
  return [[bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
           writeToFile:file atomically:YES];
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
      return [[SkinController alloc] initWithData:url(root) resources:resources settings:settings];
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
        if ([item.title isEqual:@"Classic"] && ![role isEqual:@"equalizer"]) {
          CHECK(NSEqualRects([child frameForControl:@"title"], NSMakeRect(106, 8, 55, 13)));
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
    // 不激活应用，不生成系统鼠标事件。透明窗口只检查 AppKit 实际挂接和收起。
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
      CHECK(child.visible && child.parentWindow == host);
      SkinPanel *panel = (SkinPanel *)child.contentView;
      click(panel, hitPoint(panel, @"close"));
      CHECK(!child.visible && !child.parentWindow);
    }
    CHECK([main.menu itemWithTitle:@"皮肤"].submenu.numberOfItems == NSInteger(count));
    CHECK([main.menu itemWithTitle:@"播放"].submenu);
    CHECK(hitPoint(main, @"icon").x >= 0);
    click(main, hitPoint(main, @"playlist"));
    click(main, hitPoint(main, @"lyric"));
    click(main, hitPoint(main, @"equalizer"));
    CHECK(host.childWindows.count == 3);
    click(main, hitPoint(main, @"minimode"));
    CHECK(!host.childWindows.count);
    SkinPanel *miniPanel = (SkinPanel *)host.contentView;
    click(miniPanel, hitPoint(miniPanel, @"lyric"));
    CHECK(host.childWindows.count == 1);
    click(miniPanel, hitPoint(miniPanel, @"lyric"));
    click(miniPanel, hitPoint(miniPanel, @"minimode"));
    CHECK(host.childWindows.count == 3);
    for (NSString *role in @[@"playlist", @"equalizer", @"lyric"]) {
      click(main, hitPoint(main, role));
    }
    CHECK(!host.childWindows.count);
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
    CHECK([playback openFiles:tracks]);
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
    CHECK(!playback.elapsed);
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
    CHECK([view() isKindOfClass:PlaylistView.class] && view().commands.numberOfItems == 7);
    mouse(view(), NSEventTypeLeftMouseDown, {126, 18}, 2);
    mouse(view(), NSEventTypeLeftMouseUp, {126, 18}, 2);
    CHECK([playback marked:1]);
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
    [playback selectList:0];
    CHECK([playback marked:1]);
    CHECK([playback playRow:5]);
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
    CHECK([playback createList:@"后台测试"]);
    NSArray *bulk = @[tracks[0], tracks[1], tracks[0], tracks[1], tracks[0], tracks[1]];
    CHECK([playback openFiles:bulk]);
    CHECK([playback openFiles:@[tracks[0]]]);
    [playback perform:@"stop"];
    [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.12]];
    CHECK(playback.library.active().rows.size() == 1 && playback.library.active().rows[0].id == 7);
    [playback removeList];
    CHECK([playback createList:@"本地音乐"]);
    [settings saveHistory:@"测试记录" folder:YES recursive:NO];
    CHECK(!settings.recursive && [[settings history:@"Folder"] isEqual:@"测试记录"]);
    NSString *samplePath = NSProcessInfo.processInfo.environment[@"TT_TEST_MUSIC"];
    if (samplePath.length) {
      NSURL *samples = [NSURL fileURLWithPath:samplePath isDirectory:YES];
      CHECK([view() drop:@[samples] point:NSMakePoint(128, 1)]);
      limit = [NSDate dateWithTimeIntervalSinceNow:4];
      while (!playback.library.active().rows.front().duration && limit.timeIntervalSinceNow > 0)
        [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.025]];
      const auto &rows = playback.library.active().rows;
      CHECK(rows.size() == 6);
      for (const auto &track : rows) CHECK(track.duration > 0 && track.path.is_absolute());
      CHECK([playback playRow:1]);
      [view() selectRange:NSMakeRange(2, 1)];
      CHECK(render(playlistPanel(), @"本地音乐"));
      if (fs::exists(root / "Skin/Classic.skn")) {
        CHECK([music selectSkin:@"Classic.skn"]);
        CHECK(render(playlistPanel(), @"Classic本地音乐"));
      }
      [playback perform:@"stop"];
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
