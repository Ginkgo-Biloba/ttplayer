#import "SettingsWindow.h"
#import "AppearanceSettings.h"
#import "Playback.h"
#import "PlaylistView.h"
#import "SkinController.h"
#import "SkinPanel.h"
#include <filesystem>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { NSLog(@"失败，第 %d 行：%s", __LINE__, #x); return 1; } } while (0)

static id find(NSView *root, NSString *key) {
  if ([root.identifier isEqual:key]) return root;
  for (NSView *child in root.subviews)
    if (id result = find(child, key)) return result;
  return nil;
}

static BOOL act(NSControl *control) {
  return control.enabled && [control sendAction:control.action to:control.target];
}

// 只向测试进程自己的窗口发送事件，覆盖按钮的实际鼠标跟踪和命中范围。
static void clickTab(NSControl *button, CGFloat x, CGFloat y) {
  NSWindow *window = button.window;
  NSPoint p = [button convertPoint:NSMakePoint(x * NSWidth(button.bounds), y * NSHeight(button.bounds)) toView:nil];
  auto mouse = [&](NSEventType type) {
    return [NSEvent mouseEventWithType:type location:p modifierFlags:0
      timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:window.windowNumber context:nil
      eventNumber:1 clickCount:1 pressure:1];
  };
  NSEvent *down = mouse(NSEventTypeLeftMouseDown);
  [NSApp postEvent:mouse(NSEventTypeLeftMouseUp) atStart:YES];
  [window sendEvent:down];
  [window displayIfNeeded];
}

static BOOL render(NSView *view, NSString *name) {
  [view layoutSubtreeIfNeeded];
  NSBitmapImageRep *image = [view bitmapImageRepForCachingDisplayInRect:view.bounds];
  [view cacheDisplayInRect:view.bounds toBitmapImageRep:image];
  if (!image.bitmapData) return NO;
  for (NSInteger x : {NSInteger(0), image.pixelsWide - 1}) {
    for (NSInteger y : {NSInteger(0), image.pixelsHigh - 1}) {
      NSColor *corner = [image colorAtX:x y:y];
      NSColor *inside = [image colorAtX:x ? x - 4 : 4 y:y ? y - 4 : 4];
      if (corner.alphaComponent != 1 || ![corner isEqual:inside]) return NO;
    }
  }
  NSString *folder = NSProcessInfo.processInfo.environment[@"TT_SETTINGS_PREVIEWS"];
  if (!folder.length) return YES;
  NSString *path = [folder stringByAppendingPathComponent:[name stringByAppendingString:@".png"]];
  return [[image representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:path atomically:YES];
}

int main(int argc, char **argv) {
  @autoreleasepool {
    CHECK(argc == 4);
    [NSApplication.sharedApplication setActivationPolicy:NSApplicationActivationPolicyProhibited];
    namespace fs = std::filesystem;
    NSApp.applicationIconImage = [[NSImage alloc] initWithContentsOfFile:@((fs::path(argv[2]) / "TTPlayer.icns").c_str())];
    auto pattern = (fs::path(argv[1]) / "settings.XXXXXX").string();
    CHECK(mkdtemp(pattern.data()));
    fs::path root(pattern);
    fs::create_directory(root / "Skin");
    auto source = fs::path(argv[3]) / "TT601 for 5.0.1.skn";
    if (fs::exists(source)) fs::copy_file(source, root / "Skin" / source.filename());
    else fs::copy_file(fs::path(argv[2]) / "Skin/Default.skn", root / "Skin/测试.skn");
    NSURL *data = [NSURL fileURLWithPath:@(pattern.c_str()) isDirectory:YES];
    AppearanceSettings *settings = [[AppearanceSettings alloc] initWithDirectory:data];
    Playback *player = [[Playback alloc] initSilent:YES];
    SkinController *skins = [[SkinController alloc] initWithData:data
      resources:[NSURL fileURLWithPath:@(argv[2]) isDirectory:YES] settings:settings playback:player];
    SettingsWindow *controller = [[SettingsWindow alloc] initWithSettings:settings data:data portable:YES];
    controller.skins = skins;
    controller.window.appearance = [NSAppearance appearanceNamed:NSAppearanceNameAqua];
    NSView *view = controller.window.contentView;
    CHECK(skins && controller.page == 1 && !controller.window.visible);
    NSWindow *window = controller.window;
    window.alphaValue = 0;
    window.ignoresMouseEvents = YES;
    [window orderFront:nil];
    [window displayIfNeeded];
    NSTabView *book = find(view, @"subpages");
    NSButton *tabs[] = {find(view, @"subpage.通用"), find(view, @"subpage.窗口")};
    double total = 0, worst = 0;
    NSControl *fields[] = {find(view, @"StartupMinimize"), nil};
    for (int i = 1; i <= 100; ++i) @autoreleasepool {
      int index = i % 2;
      double start = CFAbsoluteTimeGetCurrent();
      clickTab(tabs[index], .1 + .2 * (i % 5), .25 + .25 * (i % 3));
      double elapsed = (CFAbsoluteTimeGetCurrent() - start) * 1000;
      total += elapsed;
      worst = MAX(worst, elapsed);
      CHECK(tabs[index].state && !tabs[1 - index].state);
      CHECK(book.selectedTabViewItem == [book tabViewItemAtIndex:index]);
      NSControl *field = find(view, index ? @"SnapDistance" : @"StartupMinimize");
      if (i == 1) fields[1] = field;
      CHECK(field && field == fields[index]);
    }
    NSLog(@"切换 100 次，平均 %.2f 毫秒，最慢 %.2f 毫秒", total / 100, worst);
    if (getenv("TT_DRAG_TIMING")) {
      NSPoint origin = window.frame.origin;
      double elapsed = 0, peak = 0;
      for (int i = 0; i < 480; ++i) @autoreleasepool {
        CGFloat shift = abs(i % 80 - 40);
        double start = CFAbsoluteTimeGetCurrent();
        [window setFrameOrigin:NSMakePoint(origin.x + shift, origin.y - shift)];
        [window update];
        [window displayIfNeeded];
        double cost = (CFAbsoluteTimeGetCurrent() - start) * 1000;
        elapsed += cost;
        peak = MAX(peak, cost);
      }
      [window setFrameOrigin:origin];
      CHECK(find(view, @"StartupMinimize") == fields[0]);
      NSLog(@"设置窗口 480 次移窗和刷新平均 %.3f 毫秒，最慢 %.3f 毫秒", elapsed / 480, peak);
    }
    int views = 0;
    for (int page : {1, 2, 3, 4, 5, 7, 8, 11, 12, 13}) {
      NSButton *tab = find(view, [NSString stringWithFormat:@"page.%d", page]);
      CHECK(tab && [view hitTest:[tab.superview convertPoint:NSMakePoint(NSMidX(tab.frame), NSMidY(tab.frame)) toView:view.superview]] == tab);
      clickTab(tab, .94, .8);
      CHECK(controller.page == page && tab.state);
      if (page == 3) {
        NSTableView *table = find(view, @"ShortcutTable");
        CHECK(table.numberOfColumns == 3 && table.numberOfRows >= 14);
        CHECK([table.tableColumns[0].title isEqual:@"命令"]);
        CHECK([table.tableColumns[1].title isEqual:@"应用内快捷键"]);
        CHECK([table.tableColumns[2].title isEqual:@"全局快捷键"]);
        [table scrollRowToVisible:table.numberOfRows - 1];
        CHECK(NSMinY(table.visibleRect) > 0);
        NSTextField *key = [table viewAtColumn:1 row:10 makeIfNecessary:YES];
        CHECK([key.stringValue isEqual:@"Page Up / Page Down"]);
        [table scrollRowToVisible:0];
      }
      NSTabView *segments = find(view, @"subpages");
      for (int i = 0; i < MAX(1, segments.numberOfTabViewItems); ++i) {
        if (i) {
          NSString *key = [@"subpage." stringByAppendingString:[segments tabViewItemAtIndex:i].label];
          NSButton *button = find(view, key);
          CHECK(button && !button.state);
          clickTab(button, .95, .8);
          CHECK(button.state);
          CHECK(segments.selectedTabViewItem == [segments tabViewItemAtIndex:i]);
        }
        ++views;
        CHECK(render(view, [NSString stringWithFormat:@"%02d-%d", page, i]));
      }
    }
    CHECK(views == 19 && !fs::exists(root / "TTPlayer.xml"));
    [controller selectPage:6];
    CHECK(controller.page == 1);
    NSSegmentedControl *theme = find(view, @"MacAppearance");
    NSPopUpButton *scale = find(view, @"SkinScale");
    CHECK([theme.accessibilityLabel isEqual:@"系统主题"] && scale.selectedTag == 100);
    CHECK(NSMinY(theme.frame) == NSMinY(scale.frame) && NSMaxX(theme.frame) < NSMinX(scale.frame));
    CHECK(NSMaxX(scale.frame) <= NSWidth(scale.superview.bounds));
    CHECK(!find(view, @"ScaleUp") && !find(view, @"ScaleDown"));
    CHECK(([scale.itemTitles isEqual:@[@"100％", @"125％", @"150％", @"175％", @"200％", @"250％"]]));
    for (NSInteger mode : {1, 2, 0}) {
      clickTab(theme, (mode + .5) / 3., .5);
      CHECK(settings.mode == mode);
    }
    NSSize normalSize = skins.window.frame.size;
    for (NSInteger percent : {125, 150, 175, 200, 250, 100}) {
      CHECK([scale selectItemWithTag:percent] && act(scale));
      CHECK(skins.skinScalePercent == percent && [settings playerValue:@"SkinScale" fallback:0] == percent);
      CHECK(NSWidth(skins.window.frame) == round(normalSize.width * percent / 100.));
    }
    CHECK(NSEqualSizes(normalSize, skins.window.frame.size));
    NSButton *tray = find(view, @"TrayIcon");
    NSButton *slide = find(view, @"TitleSlideEnabled");
    NSPopUpButton *interval = find(view, @"TitleSlideInterval");
    CHECK(settings.trayIcon && tray.enabled && tray.state && slide.state && interval.enabled);
    CHECK(interval.numberOfItems == 100 && interval.indexOfSelectedItem == 4 && player.titleSlideOption == 65541);
    __block BOOL visible = YES;
    controller.showTrayIcon = ^(BOOL show) { visible = show; };
    [tray performClick:nil];
    CHECK(!visible && !settings.trayIcon);
    [interval selectItemAtIndex:99];
    CHECK(act(interval) && player.titleSlideOption == 65636);
    [slide performClick:nil];
    CHECK(!interval.enabled && player.titleSlideOption == 100);
    AppearanceSettings *saved = [[AppearanceSettings alloc] initWithDirectory:data];
    CHECK(!saved.trayIcon && saved.titleSlideOption == 100);
    [tray performClick:nil];
    [slide performClick:nil];
    CHECK(visible && saved.trayIcon && interval.enabled && saved.titleSlideOption == 65636);
    [interval selectItemAtIndex:0];
    CHECK(act(interval) && player.titleSlideOption == 65537);
    CHECK(![settings valuesInSection:@"General"][@"TipsOnOpen"]);
    NSButton *minimize = find(view, @"StartupMinimize");
    minimize.state = YES;
    CHECK(act(minimize) && [[settings valuesInSection:@"General"][@"StartupMinimize"] isEqual:@"1"]);
    NSTabView *general = find(view, @"subpages");
    [general selectTabViewItemAtIndex:1];
    NSTextField *alpha = find(view, @"AlphaPercent");
    NSButton *opaque = find(view, @"OpaqueWhenActive");
    NSButton *normalPin = find(view, @"TopMost");
    NSButton *miniPin = find(view, @"TopMost2");
    NSButton *lyricPin = find(view, @"LyricTopMost");
    NSButton *miniLyricPin = find(view, @"LyricTopMost2");
    CHECK(miniLyricPin.enabled && !miniLyricPin.state);
    CHECK(alpha.enabled && alpha.editable && alpha.integerValue == 0 && opaque.enabled && !opaque.state);
    CHECK(ABS(NSMidY(alpha.frame) - NSMidY(opaque.frame)) < 1 && NSMaxX(alpha.frame) < NSMinX(opaque.frame));
    CHECK(normalPin.enabled && miniPin.enabled && lyricPin.enabled);
    CHECK(!normalPin.state && miniPin.state && !lyricPin.state && !find(view, @"WindowShadow"));
    NSMenu *context = skins.window.contentView.menu;
    NSMenu *transparency = [context itemWithTag:147].submenu;
    NSMenu *windows = [context itemWithTag:146].submenu;
    NSMenu *lyrics = [context itemWithTag:143].submenu;
    auto run = [](NSMenu *menu, NSInteger tag) {
      [menu update];
      NSMenuItem *item = [menu itemWithTag:tag];
      return item.enabled && [NSApp sendAction:item.action to:item.target from:item];
    };
    auto allAlpha = [&](CGFloat expected) {
      for (NSWindow *w in @[skins.window, [skins windowForRole:@"playlist"], [skins windowForRole:@"lyric"],
                           [skins windowForRole:@"equalizer"]])
        if (fabs(w.alphaValue - expected) > .001 || w.hasShadow) return false;
      return window.alphaValue == 0;
    };
    CHECK(allAlpha(1) && [transparency itemWithTag:32200].state);
    alpha.stringValue = @"99";
    CHECK(act(alpha) && alpha.integerValue == 90 && allAlpha(.1));
    alpha.stringValue = @"-7";
    CHECK(act(alpha) && alpha.integerValue == 0 && allAlpha(1));
    [alpha selectText:nil];
    CHECK(alpha.currentEditor);
    alpha.currentEditor.string = @"37";
    CHECK([window makeFirstResponder:nil]);
    CHECK([settings playerValue:@"AlphaPercent" fallback:-1] == 37 && allAlpha(.63));
    alpha.stringValue = @"非法";
    CHECK(act(alpha) && alpha.integerValue == 37);
    [transparency update];
    for (int i = 0; i < 10; ++i) CHECK(![transparency itemWithTag:32200 + i].state);
    for (int i = 0; i < 10; ++i) {
      CHECK(run(transparency, 32200 + i) && alpha.integerValue == i * 10 && allAlpha(1 - i / 10.));
      [transparency update];
      CHECK([transparency itemWithTag:32200 + i].state);
    }
    CHECK(run(transparency, 32210) && opaque.state);
    auto notify = [](NSNotificationName name, id sender) {
      [NSNotificationCenter.defaultCenter postNotificationName:name object:sender];
    };
    notify(NSWindowDidBecomeKeyNotification, skins.window);
    CHECK(allAlpha(1) && [settings playerValue:@"AlphaPercent" fallback:0] == 90);
    notify(NSWindowDidResignKeyNotification, skins.window);
    CHECK(allAlpha(.1));
    notify(NSWindowDidBecomeKeyNotification, [skins windowForRole:@"playlist"]);
    CHECK(allAlpha(1));
    notify(NSWindowDidResignKeyNotification, [skins windowForRole:@"playlist"]);
    CHECK(allAlpha(.1));
    [opaque performClick:nil];
    [transparency update];
    CHECK(![transparency itemWithTag:32210].state);
    notify(NSWindowDidBecomeKeyNotification, skins.window);
    CHECK(allAlpha(.1));
    NSWindow *lyricWindow = [skins windowForRole:@"lyric"];
    SkinPanel *lyricPanel = (SkinPanel *)lyricWindow.contentView;
    CHECK(run(windows, 32215) && normalPin.state && miniPin.state && !lyricPin.state);
    CHECK([settings playerValue:@"TopMost" fallback:0] == 1);
    CHECK(skins.window.level == NSFloatingWindowLevel && window.level == NSFloatingWindowLevel);
    CHECK([skins windowForRole:@"playlist"].level == NSFloatingWindowLevel);
    CHECK([skins windowForRole:@"equalizer"].level == NSFloatingWindowLevel);
    CHECK(lyricWindow.level == NSFloatingWindowLevel && [lyricPanel stateForControl:@"ontop"] == 0);
    CHECK(run(lyrics, 32819) && lyricPin.state && [lyricPanel stateForControl:@"ontop"] == 2);
    [normalPin performClick:nil];
    [windows update];
    CHECK(![windows itemWithTag:32215].state && skins.window.level == NSNormalWindowLevel);
    CHECK(window.level == NSNormalWindowLevel && lyricWindow.level == NSFloatingWindowLevel);
    CHECK(run(windows, 32212) && skins.mini && skins.window.level == NSFloatingWindowLevel);
    [windows update];
    [lyrics update];
    CHECK([windows itemWithTag:32215].state && [lyrics itemWithTag:32819].enabled);
    CHECK(![lyrics itemWithTag:32819].state && lyricWindow.level == NSFloatingWindowLevel);
    CHECK(run(windows, 32215) && !miniPin.state && !normalPin.state && lyricPin.state);
    CHECK(lyricWindow.level == NSNormalWindowLevel && allAlpha(.1));
    CHECK([settings playerValue:@"TopMost2" fallback:1] == 0);
    CHECK([settings playerValue:@"LyricTopMost" fallback:0] == 1);
    CHECK(run(lyrics, 32819) && miniLyricPin.state && lyricPin.state);
    CHECK(lyricWindow.level == NSFloatingWindowLevel && skins.window.level == NSNormalWindowLevel);
    [miniLyricPin performClick:nil];
    [lyrics update];
    CHECK(![lyrics itemWithTag:32819].state && lyricWindow.level == NSNormalWindowLevel);
    CHECK([settings playerValue:@"LyricTopMost2" fallback:-1] == 0);
    CHECK(run(windows, 32212) && !skins.mini && lyricWindow.level == NSFloatingWindowLevel);
    [lyrics update];
    CHECK([lyrics itemWithTag:32819].state && lyricPin.state && !miniLyricPin.state);
    [miniLyricPin performClick:nil];
    CHECK([settings playerValue:@"LyricTopMost2" fallback:0] == 1);
    CHECK([lyricPanel stateForControl:@"ontop"] == 2);
    [lyricPin performClick:nil];
    CHECK(lyricWindow.level == NSNormalWindowLevel && miniLyricPin.state);
    CHECK(run(windows, 32212) && skins.mini && lyricWindow.level == NSFloatingWindowLevel);
    CHECK(run(windows, 32212) && !skins.mini && lyricWindow.level == NSNormalWindowLevel);
    [lyricPin performClick:nil];
    CHECK(![settings valuesInSection:@"Player"][@"WindowShadow"]);
    [miniPin performClick:nil];
    CHECK(skins.window.level == NSNormalWindowLevel && miniPin.state);
    NSButton *snap = find(view, @"SnapEnabled");
    NSPopUpButton *distance = find(view, @"SnapDistance");
    CHECK(snap.state && distance.indexOfSelectedItem == 9);
    [distance selectItemAtIndex:6];
    CHECK(act(distance) && settings.snapOption == 65543);
    [snap performClick:nil];
    CHECK(!distance.enabled && settings.snapOption == 7);
    [snap performClick:nil];
    CHECK(distance.enabled && settings.snapOption == 65543);
    clickTab(find(view, @"subpage.通用"), .02, .15);
    CHECK(find(view, @"StartupMinimize") == minimize && minimize.state);
    clickTab(find(view, @"subpage.窗口"), .97, .96);
    CHECK(find(view, @"SnapDistance") == distance && distance.indexOfSelectedItem == 6);
    [controller selectPage:2];
    NSPopUpButton *mode = find(view, @"PlayMode");
    [mode selectItemAtIndex:4];
    CHECK(act(mode) && player.mode == 4);
    NSButton *automatic = find(view, @"AutoSwitchList");
    automatic.state = YES;
    CHECK(act(automatic) && player.autoSwitch);
    NSButton *follow = find(view, @"PlayFollowCursor");
    CHECK(follow && follow.enabled && !follow.state);
    follow.state = YES;
    CHECK(act(follow) && player.playFollowCursor && [settings playerValue:@"PlayFollowCursor" fallback:0]);
    player.playFollowCursor = NO;
    [window update];
    CHECK(!follow.state);
    NSPopUpButton *clock = find(view, @"ShowElapsedTime");
    [clock selectItemAtIndex:1];
    CHECK(act(clock) && !player.elapsed);
    clickTab(find(view, @"subpage.声音"), .5, .5);
    [skins selectMode:2];
    clickTab(find(view, @"subpage.播放行为"), .5, .5);
    [window update];
    CHECK(find(view, @"PlayMode") == mode && mode.indexOfSelectedItem == 2);
    [skins selectMode:4];
    [controller selectPage:12];
    NSPopUpButton *picker = find(view, @"PackageName");
    [picker selectItemAtIndex:1];
    CHECK(act(picker) && !skins.selectedName.length);
    CHECK(render(view, @"TT601"));
    CHECK(act(find(view, @"applySkin")) && skins.selectedName.length);
    CHECK(lyricWindow.level == NSFloatingWindowLevel && allAlpha(.1));
    CHECK([(SkinPanel *)lyricWindow.contentView stateForControl:@"ontop"] == 2);
    [controller selectPage:5];
    NSButton *drag = find(view, @"EnableDragDrop");
    drag.state = NO;
    CHECK(act(drag) && [[settings valuesInSection:@"PlayList"][@"EnableDragDrop"] isEqual:@"0"]);
    NSButton *numbers = find(view, @"TitleNumber");
    numbers.state = NO;
    CHECK(act(numbers) && [[settings valuesInSection:@"PlayList"][@"TitleNumber"] isEqual:@"0"]);
    NSTabView *segments = find(view, @"subpages");
    [segments selectTabViewItemAtIndex:1];
    NSPopUpButton *size = find(view, @"FontSize");
    [size selectItemWithTitle:@"15"];
    CHECK(act(size) && skins.playlistView.listFont.pointSize == 15);
    NSPopUpButton *family = find(view, @"FontFamily");
    [family selectItemWithTitle:@"Helvetica Neue"];
    CHECK(act(family) && [skins.playlistView.listFont.familyName isEqual:@"Helvetica Neue"]);
    NSColorWell *highlight = find(view, @"Color_Hilight");
    NSArray *colorFields = @[@"Color_Text", @"Color_Number", @"Color_Hilight", @"Color_Duration",
                        @"Color_Bkgnd", @"Color_Bkgnd2", @"Color_Select"];
    NSMutableDictionary *expectedColors = [NSMutableDictionary new];
    for (NSUInteger i = 0; i < colorFields.count; ++i) {
      NSString *field = colorFields[i];
      NSColorWell *well = find(view, field);
      CHECK(well && well.enabled);
      NSUInteger rgb = i + 1;
      NSColor *color = [NSColor colorWithSRGBRed:rgb & 1 green:(rgb >> 1) & 1 blue:rgb >> 2 alpha:1];
      expectedColors[field] = color;
      well.color = color;
      CHECK(act(well) && [skins.playlistView.listColors[field] isEqual:color]);
      CHECK(![settings valuesInSection:@"PlayList"][field]);
    }
    CHECK(act(find(view, @"saveAll")));
    CHECK([[settings history:@"LastActivePage"] isEqual:@"5"]);
    CHECK([settings playerValue:@"ShowElapsedTime" fallback:-1] == 0);
    CHECK([settings playerValue:@"PlayMode" fallback:-1] == 4);
    CHECK(![settings valuesInSection:@"Playback"].count);
    CHECK(![settings valuesInSection:@"Lyric"].count);
    CHECK([settings playerValue:@"AutoSwitchList" fallback:-1] == 1);
    NSString *external = skins.selectedName;
    [segments selectTabViewItemAtIndex:0];
    CHECK([skins selectSkin:@""] && ![skins.playlistView.listColors[@"Color_Hilight"] isEqual:highlight.color]);
    [window update];
    [segments selectTabViewItemAtIndex:1];
    NSColorWell *current = find(view, @"Color_Hilight");
    CHECK(current && current != highlight && [current.color isEqual:skins.playlistView.listColors[@"Color_Hilight"]]);
    CHECK([skins selectSkin:external] && [skins.playlistView.listColors isEqual:expectedColors]);
    CHECK(skins.playlistView.listFont.pointSize == 15 && [skins.playlistView.listFont.familyName isEqual:@"Helvetica Neue"]);
    [controller selectPage:5];
    CHECK(!((NSButton *)find(view, @"TitleNumber")).state);
    CHECK(!((NSButton *)find(view, @"EnableDragDrop")).state);
    [controller selectPage:13];
    CHECK(!(controller.window.styleMask & NSWindowStyleMaskTitled));
    CHECK(!(controller.window.styleMask & NSWindowStyleMaskMiniaturizable));
    NSButton *close = find(view, @"titleClose");
    CHECK(close.superview.subviews.count == 1);
    NSPoint center = [close convertPoint:NSMakePoint(NSMidX(close.bounds), NSMidY(close.bounds)) toView:view.superview];
    CHECK([view hitTest:center] == close && act(close));
    CHECK(controller.window.contentView == view);
    SettingsWindow *again = [[SettingsWindow alloc] initWithSettings:settings data:data portable:YES];
    CHECK(again.page == 13);
    SkinController *restored = [[SkinController alloc] initWithData:data
      resources:[NSURL fileURLWithPath:@(argv[2]) isDirectory:YES] settings:saved
      playback:[[Playback alloc] initSilent:YES]];
    again.skins = restored;
    CHECK(restored.window.level == NSNormalWindowLevel && fabs(restored.window.alphaValue - .1) < .001);
    CHECK([restored windowForRole:@"lyric"].level == NSFloatingWindowLevel);
    CHECK([restored windowOption:@"TopMost2"] && ![restored windowOption:@"OpaqueWhenActive"]);
    CHECK([restored windowOption:@"LyricTopMost2"]);
    again.window.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
    [again selectPage:1];
    CHECK(render(again.window.contentView, @"深色"));
    [((NSTabView *)find(again.window.contentView, @"subpages")) selectTabViewItemAtIndex:1];
    CHECK(render(again.window.contentView, @"深色窗口"));
    [again selectPage:3];
    CHECK(render(again.window.contentView, @"深色快捷键"));
    [again.window close];
    [skins.window close];
    fs::remove_all(root);
  }
}
