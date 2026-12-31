#import "SettingsWindow.h"
#import "VisualController.h"
#import "AppearanceSettings.h"
#import "Playback.h"
#import "PlaylistView.h"
#import "SkinController.h"
#import "SkinPanel.h"
#include <filesystem>
#include <cmath>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { NSLog(@"失败，第 %d 行：%s", __LINE__, #x); return 1; } } while (0)

@interface SkinController (SettingsMenuTest)
- (NSMenu *)popupForResource:(NSInteger)resource;
@end

static id find(NSView *root, NSString *key) {
  if ([root.identifier isEqual:key]) return root;
  for (NSView *child in root.subviews)
    if (id result = find(child, key)) return result;
  return nil;
}

static BOOL act(NSControl *control) {
  return control.enabled && [control sendAction:control.action to:control.target];
}

static void escapeKey(NSWindow *window) {
  NSEvent *event = [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint
    modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:window.windowNumber
    context:nil characters:@"\033" charactersIgnoringModifiers:@"\033" isARepeat:NO keyCode:53];
  if (![window performKeyEquivalent:event]) [window sendEvent:event];
}

static void wheel(NSView *view, int lines) {
  CGEventRef event = CGEventCreateScrollWheelEvent(nullptr, kCGScrollEventUnitLine, 1, lines);
  [view scrollWheel:[NSEvent eventWithCGEvent:event]];
  CFRelease(event);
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

@interface TestFontSelection : NSObject
@end
@implementation TestFontSelection
- (NSFont *)convertFont:(NSFont *)font {
  return [NSFont fontWithName:@"HelveticaNeue-Bold" size:15];
}
@end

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
    auto arctic = fs::path(argv[3]) / "ArcticAMP.skn";
    if (fs::exists(arctic)) fs::copy_file(arctic, root / "Skin/预览测试.skn");
    NSURL *data = [NSURL fileURLWithPath:@(pattern.c_str()) isDirectory:YES];
    AppearanceSettings *settings = [[AppearanceSettings alloc] initWithDirectory:data];
    Playback *player = [[Playback alloc] initSilent:YES];
    SkinController *skins = [[SkinController alloc] initWithData:data
      resources:[NSURL fileURLWithPath:@(argv[2]) isDirectory:YES] settings:settings playback:player];
    SettingsWindow *controller = [[SettingsWindow alloc] initWithSettings:settings data:data];
    controller.skins = skins;
    controller.window.appearance = [NSAppearance appearanceNamed:NSAppearanceNameAqua];
    NSView *view = controller.window.contentView;
    CHECK(skins && controller.page == 1 && !controller.window.visible);
    NSWindow *window = controller.window;
    window.alphaValue = 0;
    window.ignoresMouseEvents = YES;
    [window orderFront:nil];
    [window displayIfNeeded];
    // 标题文字和空白处都要接受非焦点窗口的首次按下，关闭按钮独立命中。
    NSView *titleBar = [find(view, @"titleClose") superview];
    CHECK(titleBar && !window.keyWindow);
    for (CGFloat x : {20., NSMidX(titleBar.bounds)}) {
      NSPoint point = NSMakePoint(x, NSMidY(titleBar.bounds));
      NSView *hit = [view hitTest:[titleBar convertPoint:point toView:view.superview]];
      NSEvent *down = [NSEvent mouseEventWithType:NSEventTypeLeftMouseDown
        location:[titleBar convertPoint:point toView:nil] modifierFlags:0
        timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:window.windowNumber context:nil
        eventNumber:1 clickCount:1 pressure:1];
      CHECK(hit == titleBar);
      CHECK([hit acceptsFirstMouse:down]);
    }
    CHECK(!find(view, @"subpages"));
    NSTextField *path = find(view, @"DataPath");
    NSButton *reveal = find(view, @"RevealDataFolder");
    CHECK(path.selectable && !path.editable && [path.stringValue isEqual:data.path]);
    CHECK(reveal.enabled && reveal.action == @selector(openDataFolder:));
    CHECK(NSMaxX(path.frame) < NSMinX(reveal.frame) && NSMaxY(path.frame) <= NSHeight(path.superview.bounds));
    [controller selectPage:4];
    NSTabView *book = find(view, @"subpages");
    NSButton *tabs[] = {find(view, @"subpage.梦幻星空"), find(view, @"subpage.频谱分析")};
    double total = 0, worst = 0;
    NSView *fields[] = {[(NSScrollView *)book.selectedTabViewItem.view documentView], nil};
    for (int i = 1; i <= 100; ++i) @autoreleasepool {
      int index = i % 2;
      double start = CFAbsoluteTimeGetCurrent();
      clickTab(tabs[index], .1 + .2 * (i % 5), .25 + .25 * (i % 3));
      double elapsed = (CFAbsoluteTimeGetCurrent() - start) * 1000;
      total += elapsed;
      worst = MAX(worst, elapsed);
      CHECK(tabs[index].state && !tabs[1 - index].state);
      CHECK(book.selectedTabViewItem == [book tabViewItemAtIndex:index]);
      NSView *field = [(NSScrollView *)book.selectedTabViewItem.view documentView];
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
      CHECK([(NSScrollView *)book.selectedTabViewItem.view documentView] == fields[0]);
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
    CHECK(views == 14 && !fs::exists(root / "TTPlayer.xml"));
    [controller selectPage:6];
    CHECK(controller.page == 1);
    NSSegmentedControl *theme = find(view, @"MacAppearance");
    NSPopUpButton *scale = find(view, @"SkinScale");
    CHECK([theme.accessibilityLabel isEqual:@"主题"] && scale.selectedTag == 100);
    CHECK([[theme labelForSegment:0] isEqual:@"系统"]);
    CHECK(NSMinY(theme.frame) == NSMinY(scale.frame) && NSMaxX(theme.frame) < NSMinX(scale.frame));
    CHECK(NSMaxX(scale.frame) <= NSWidth(scale.superview.bounds));
    CHECK(NSWidth(scale.frame) == 80);
    CHECK(!find(view, @"ScaleUp") && !find(view, @"ScaleDown"));
    CHECK(([scale.itemTitles isEqual:@[@"100%", @"125%", @"150%", @"175%", @"200%", @"250%"]]));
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
    NSTextField *scaleLabel = nil;
    for (NSView *item in scale.superview.subviews)
      if ([item isKindOfClass:NSTextField.class] && [((NSTextField *)item).stringValue isEqual:@"皮肤缩放"])
        scaleLabel = (NSTextField *)item;
    CHECK(scaleLabel && NSMinX(scaleLabel.frame) == NSMinX(tray.frame));
    CHECK(NSMaxX(theme.frame) < NSMinX(scaleLabel.frame));
    CHECK(NSMinY(tray.frame) - NSMaxY(scale.frame) == 7);
    NSButton *slide = find(view, @"TitleSlideEnabled");
    NSTextField *interval = find(view, @"TitleSlideInterval");
    NSStepper *slideStep = find(view, @"TitleSlideIntervalStep");
    CHECK(settings.trayIcon && tray.enabled && tray.state && slide.state && interval.enabled);
    CHECK(interval.editable && interval.integerValue == 5 && player.titleSlideOption == 65541);
    CHECK(NSMidY(slide.frame) == NSMidY(interval.frame) && NSMaxX(slide.frame) + 2 == NSMinX(interval.frame));
    CHECK(slideStep.enabled && slideStep.minValue == 1 && slideStep.maxValue == 100);
    clickTab(slideStep, .5, slideStep.isFlipped ? .25 : .75);
    CHECK(interval.integerValue == 6 && player.titleSlideOption == 65542);
    clickTab(slideStep, .5, slideStep.isFlipped ? .75 : .25);
    CHECK(interval.integerValue == 5 && player.titleSlideOption == 65541);
    __block BOOL visible = YES;
    controller.showTrayIcon = ^(BOOL show) { visible = show; };
    [tray performClick:nil];
    CHECK(!visible && !settings.trayIcon);
    interval.stringValue = @"200";
    CHECK(act(interval) && player.titleSlideOption == 65636);
    [slide performClick:nil];
    CHECK(!interval.enabled && !slideStep.enabled && player.titleSlideOption == 100);
    AppearanceSettings *saved = [[AppearanceSettings alloc] initWithDirectory:data];
    CHECK(!saved.trayIcon && saved.titleSlideOption == 100);
    [tray performClick:nil];
    [slide performClick:nil];
    CHECK(visible && saved.trayIcon && interval.enabled && saved.titleSlideOption == 65636);
    CHECK(slideStep.enabled);
    interval.stringValue = @"非法";
    CHECK(act(interval) && interval.integerValue == 100);
    interval.stringValue = @"0";
    CHECK(act(interval) && player.titleSlideOption == 65537);
    CHECK(![settings valuesInSection:@"General"][@"TipsOnOpen"]);
    NSButton *minimize = find(view, @"StartupMinimize");
    minimize.state = YES;
    CHECK(act(minimize) && [[settings valuesInSection:@"General"][@"StartupMinimize"] isEqual:@"1"]);
    for (NSString *key in @[@"AlphaPercent", @"OpaqueWhenActive", @"TopMost", @"TopMost2",
                             @"LyricTopMost", @"LyricTopMost2", @"WindowShadow"])
      CHECK(!find(view, key));
    CHECK(![skins windowOption:@"TopMost"] && [skins windowOption:@"TopMost2"]);
    CHECK(![skins windowOption:@"LyricTopMost"] && ![skins windowOption:@"LyricTopMost2"]);
    NSMenu *context = skins.window.contentView.menu;
    NSMenu *transparency = [context itemWithTag:147].submenu;
    NSMenu *windows = [context itemWithTag:146].submenu;
    NSMenu *lyrics = [skins popupForResource:143];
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
    [skins setWindowOption:@"AlphaPercent" value:99];
    CHECK(allAlpha(.1));
    [skins setWindowOption:@"AlphaPercent" value:-7];
    CHECK(allAlpha(1));
    [skins setWindowOption:@"AlphaPercent" value:37];
    CHECK([settings playerValue:@"AlphaPercent" fallback:-1] == 37 && allAlpha(.63));
    [transparency update];
    for (int i = 0; i < 10; ++i) CHECK(![transparency itemWithTag:32200 + i].state);
    for (int i = 0; i < 10; ++i) {
      CHECK(run(transparency, 32200 + i) && [skins windowOption:@"AlphaPercent"] == i * 10 && allAlpha(1 - i / 10.));
      [transparency update];
      CHECK([transparency itemWithTag:32200 + i].state);
    }
    CHECK(run(transparency, 32210) && [skins windowOption:@"OpaqueWhenActive"]);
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
    CHECK(run(transparency, 32210));
    [transparency update];
    CHECK(![transparency itemWithTag:32210].state);
    notify(NSWindowDidBecomeKeyNotification, skins.window);
    CHECK(allAlpha(.1));
    NSWindow *lyricWindow = [skins windowForRole:@"lyric"];
    SkinPanel *lyricPanel = (SkinPanel *)lyricWindow.contentView;
    CHECK(run(windows, 32215) && [skins windowOption:@"TopMost"] && [skins windowOption:@"TopMost2"] && ![skins windowOption:@"LyricTopMost"]);
    CHECK([settings playerValue:@"TopMost" fallback:0] == 1);
    CHECK(skins.window.level == NSFloatingWindowLevel && window.level == NSFloatingWindowLevel);
    CHECK([skins windowForRole:@"playlist"].level == NSFloatingWindowLevel);
    CHECK([skins windowForRole:@"equalizer"].level == NSFloatingWindowLevel);
    CHECK(lyricWindow.level == NSFloatingWindowLevel && [lyricPanel stateForControl:@"ontop"] == 0);
    CHECK(run(lyrics, 32819) && [skins windowOption:@"LyricTopMost"] && [lyricPanel stateForControl:@"ontop"] == 2);
    CHECK(run(windows, 32215));
    [windows update];
    CHECK(![windows itemWithTag:32215].state && skins.window.level == NSNormalWindowLevel);
    CHECK(window.level == NSNormalWindowLevel && lyricWindow.level == NSFloatingWindowLevel);
    CHECK(run(windows, 32212) && skins.mini && skins.window.level == NSFloatingWindowLevel);
    [windows update];
    [lyrics update];
    CHECK([windows itemWithTag:32215].state && [lyrics itemWithTag:32819].enabled);
    CHECK(![lyrics itemWithTag:32819].state && lyricWindow.level == NSFloatingWindowLevel);
    CHECK(run(windows, 32215) && ![skins windowOption:@"TopMost2"] && ![skins windowOption:@"TopMost"] && [skins windowOption:@"LyricTopMost"]);
    CHECK(lyricWindow.level == NSNormalWindowLevel && allAlpha(.1));
    CHECK([settings playerValue:@"TopMost2" fallback:1] == 0);
    CHECK([settings playerValue:@"LyricTopMost" fallback:0] == 1);
    CHECK(run(lyrics, 32819) && [skins windowOption:@"LyricTopMost2"] && [skins windowOption:@"LyricTopMost"]);
    CHECK(lyricWindow.level == NSFloatingWindowLevel && skins.window.level == NSNormalWindowLevel);
    CHECK(run(lyrics, 32819));
    [lyrics update];
    CHECK(![lyrics itemWithTag:32819].state && lyricWindow.level == NSNormalWindowLevel);
    CHECK([settings playerValue:@"LyricTopMost2" fallback:-1] == 0);
    CHECK(run(windows, 32212) && !skins.mini && lyricWindow.level == NSFloatingWindowLevel);
    [lyrics update];
    CHECK([lyrics itemWithTag:32819].state && [skins windowOption:@"LyricTopMost"]);
    CHECK(![skins windowOption:@"LyricTopMost2"]);
    CHECK(run(lyrics, 32819) && lyricWindow.level == NSNormalWindowLevel);
    CHECK(run(windows, 32212) && skins.mini);
    CHECK(run(lyrics, 32819) && [settings playerValue:@"LyricTopMost2" fallback:0] == 1);
    CHECK(lyricWindow.level == NSFloatingWindowLevel);
    CHECK(run(windows, 32215) && [skins windowOption:@"TopMost2"]);
    CHECK(run(windows, 32212) && !skins.mini && lyricWindow.level == NSNormalWindowLevel);
    CHECK(run(lyrics, 32819) && [lyricPanel stateForControl:@"ontop"] == 2);
    CHECK(![settings valuesInSection:@"Player"][@"WindowShadow"]);
    CHECK(skins.window.level == NSNormalWindowLevel && [skins windowOption:@"TopMost2"]);
    NSButton *snap = find(view, @"SnapEnabled");
    NSTextField *distance = find(view, @"SnapDistance");
    NSStepper *snapStep = find(view, @"SnapDistanceStep");
    CHECK(snap.state && distance.editable && distance.integerValue == 10 && snapStep.enabled);
    CHECK(snap.superview == minimize.superview && NSMidY(snap.frame) == NSMidY(distance.frame));
    CHECK(NSMaxX(snap.frame) + 2 == NSMinX(distance.frame) && NSMaxX(distance.frame) == NSMinX(snapStep.frame));
    clickTab(snapStep, .5, snapStep.isFlipped ? .25 : .75);
    CHECK(distance.integerValue == 11 && settings.snapOption == 65547);
    wheel(distance, -1);
    CHECK(distance.integerValue == 10 && settings.snapOption == 65546);
    CHECK(player.titleSlideOption == 65537 && interval.integerValue == 1);
    distance.stringValue = @"-3";
    CHECK(act(distance) && distance.integerValue == 1);
    distance.stringValue = @"105";
    CHECK(act(distance) && distance.integerValue == 100);
    [distance selectText:nil];
    distance.currentEditor.string = @"7";
    [snap performClick:nil];
    CHECK(!distance.enabled && !snapStep.enabled && settings.snapOption == 7);
    CHECK(interval.enabled && slideStep.enabled && settings.titleSlideOption == 65537);
    [snap performClick:nil];
    CHECK(distance.enabled && snapStep.enabled && settings.snapOption == 65543);
    [controller selectPage:2];
    NSButton *startup = find(view, @"AutoPlay"), *resume = find(view, @"ContinuePlay");
    NSButton *stopOnError = find(view, @"StopWhenFail");
    NSTextField *spacing = find(view, @"TracksInterval");
    NSStepper *spacingStep = find(view, @"TracksIntervalStep");
    CHECK(startup.enabled && !startup.state && resume && !resume.enabled && !resume.state);
    CHECK(stopOnError.enabled && !stopOnError.state);
    CHECK(spacing.enabled && spacing.editable && spacing.integerValue == 0);
    CHECK(spacingStep.enabled && spacingStep.minValue == 0 && spacingStep.maxValue == 10);
    wheel(spacingStep, 1);
    CHECK(spacing.integerValue == 1);
    wheel(spacing, -1);
    CHECK(spacing.integerValue == 0);
    CHECK(NSMinX(spacing.frame) > 150 &&
          NSMidY(spacing.frame) == NSMidY(stopOnError.frame) &&
          NSMaxX(spacing.frame) == NSMinX(spacingStep.frame));
    [startup performClick:nil];
    CHECK(resume.enabled);
    [resume performClick:nil];
    [startup performClick:nil];
    CHECK(!resume.enabled && resume.state);
    [startup performClick:nil];
    [stopOnError performClick:nil];
    spacingStep.doubleValue = spacing.integerValue + 1;
    CHECK(act(spacingStep));
    CHECK(spacing.integerValue == 1 && [[saved valuesInSection:@"Playback"][@"TracksInterval"] integerValue] == 1);
    [spacing selectText:nil];
    CHECK(spacing.currentEditor);
    [spacing.currentEditor doCommandBySelector:@selector(moveUp:)];
    CHECK(spacing.integerValue == 2 && [[saved valuesInSection:@"Playback"][@"TracksInterval"] integerValue] == 2);
    [spacing.currentEditor doCommandBySelector:@selector(moveDown:)];
    CHECK(spacing.integerValue == 1);
    spacing.currentEditor.string = @"15";
    CHECK([window makeFirstResponder:nil] && spacing.integerValue == 10);
    NSPopUpButton *speedMenu = find(view, @"PlaybackSpeed");
    NSTextField *speedCustom = find(view, @"SpeedCustom");
    CHECK(speedMenu && speedCustom && !speedCustom.enabled);
    [speedMenu selectItemWithTag:0];
    CHECK(act(speedMenu) && speedCustom.enabled);
    speedCustom.stringValue = @"1.35";
    CHECK(act(speedCustom));
    CHECK([[saved valuesInSection:@"Playback"][ @"Speed"] doubleValue] > 1.349 &&
          [[saved valuesInSection:@"Playback"][ @"SpeedCustom"] doubleValue] > 1.349);
    [speedMenu selectItemWithTag:7];
    CHECK(act(speedMenu) && !speedCustom.enabled && [speedCustom.stringValue isEqual:@"1.35"]);
    CHECK([[saved valuesInSection:@"Playback"][ @"Speed"] doubleValue] == 2.0 &&
          [[saved valuesInSection:@"Playback"][ @"SpeedCustom"] doubleValue] > 1.349);
    CHECK(!find(view, @"PlayMode") && !find(view, @"AutoSwitchList") && !find(view, @"PlayFollowCursor"));
    NSMenu *modes = [skins.window.contentView.menu itemWithTag:150].submenu;
    CHECK(run(modes, 32585) && player.mode == 4);
    CHECK(run(modes, 32586) && player.autoSwitch);
    CHECK(run(modes, 32587) && player.playFollowCursor && [settings playerValue:@"PlayFollowCursor" fallback:0]);
    CHECK(run(modes, 32587) && !player.playFollowCursor);
    CHECK(!find(view, @"subpages") && !find(view, @"ShowElapsedTime"));
    CHECK(player.elapsed);
    NSButton *gain = find(view, @"ReplayGainEnabled");
    CHECK(gain.enabled && !gain.state);
    NSScrollView *page = gain.enclosingScrollView;
    CHECK(page && startup.enclosingScrollView == page);
    CHECK(NSHeight(page.documentView.frame) <= page.contentSize.height);
    CHECK(![[page.documentView valueForKey:@"pending"] boolValue]);
    [gain performClick:nil];
    CHECK([skins.visual.options[@"render_scale_percent"] integerValue] == 100);
    CHECK([skins.visual save:@{@"render_scale_percent":@70} section:@"fullscreen"]);
    [controller selectPage:4];
    NSPopUpButton *effect = find(view, @"visual_mode");
    CHECK(effect && effect.selectedTag == 2 && effect.numberOfItems == 5);
    [effect selectItemWithTag:3];
    CHECK(act(effect) && skins.visual.mode == 3);
    NSSlider *fps = find(view, @"visual_fps");
    CHECK(fps.minValue == 10 && fps.maxValue == 60 && fps.continuous);
    fps.integerValue = 47;
    CHECK(act(fps) && [[saved valuesInSection:@"visual"][@"visual_fps"] integerValue] == 47);
    NSTextField *renderScale = find(view, @"render_scale_percent");
    NSStepper *renderStep = find(view, @"render_scale_percentStep");
    CHECK(renderScale.integerValue == 70 && renderStep.increment == 5);
    CHECK(renderStep.minValue == 5 && renderStep.maxValue == 100);
    CHECK(renderScale.superview == fps.superview && NSMinX(renderScale.frame) == NSMinX(fps.frame));
    CHECK(NSMinY(renderScale.frame) > NSMaxY(fps.frame));
    wheel(renderScale, 1);
    CHECK(renderScale.integerValue == 75 && [skins.visual.options[@"render_scale_percent"] integerValue] == 75);
    CHECK([[saved valuesInSection:@"visual"][@"render_scale_percent"] integerValue] == 75);
    CHECK(![saved valuesInSection:@"fullscreen"][@"render_scale_percent"]);
    CHECK(render(view, @"浅色视觉效果"));
    NSPopUpButton *logical = find(view, @"dream_logical_preset");
    CHECK(logical.numberOfItems == 7 && logical.selectedTag == 5);
    clickTab(find(view, @"subpage.示波显示"), .5, .5);
    NSPopUpButton *samples = find(view, @"scope_samples");
    [samples selectItemWithTag:1024];
    CHECK(act(samples) && [skins.visual.options[@"scope_samples"] integerValue] == 1024);
    NSColorWell *wave = find(view, @"BlurScopeColor");
    wave.color = NSColor.redColor;
    CHECK(act(wave) && [skins.visual.style[@"BlurScopeColor"] caseInsensitiveCompare:@"#ff0000"] == NSOrderedSame);
    CHECK(![saved valuesInSection:@"visual"][@"BlurScopeColor"]);
    [controller selectPage:11];
    NSPopUpButton *outputs = find(view, @"OutputDevice");
    CHECK(outputs && outputs.indexOfSelectedItem == 0);
    CHECK([player selectOutputUID:@"offline-device"]);
    CHECK(!outputs.selectedItem.enabled && outputs.indexOfSelectedItem > 0);
    CHECK([[(AudioOutput *)outputs.selectedItem.representedObject uid] isEqual:@"offline-device"]);
    [outputs selectItemAtIndex:0];
    CHECK(act(outputs) && [player.outputUID isEqual:@""]);
    CHECK([[saved valuesInSection:@"Device"][@"OutputDeviceUID"] isEqual:@""]);
    [controller selectPage:12];
    NSPopUpButton *picker = find(view, @"PackageName");
    NSTextField *skinFile = find(view, @"SkinFile"), *skinName = find(view, @"SkinName");
    NSTextField *author = find(view, @"SkinAuthor"), *homepage = find(view, @"SkinHomepage");
    NSTextField *email = find(view, @"SkinEmail");
    CHECK([skinFile.stringValue isEqual:@"Default.skn（内置）"] && [skinName.stringValue isEqual:@"TT.experience"]);
    CHECK([author.stringValue isEqual:@"TTplayer"] && [homepage.stringValue isEqual:@"http://www.ttplayer.com"]);
    CHECK([email.stringValue isEqual:@"none"]);
    for (NSTextField *field in @[skinFile, skinName, author, homepage, email])
      CHECK(field.selectable && !field.editable);
    CHECK([[find(view, @"Skin") toolTip] isEqual:[data URLByAppendingPathComponent:@"Skin"].path]);
    CHECK(NSHeight(picker.enclosingScrollView.documentView.frame) <= picker.enclosingScrollView.contentSize.height);
    if (fs::exists(arctic)) {
      [picker selectItemAtIndex:[picker indexOfItemWithRepresentedObject:@"预览测试.skn"]];
      CHECK(act(picker) && !skins.selectedName.length);
      CHECK([skinName.stringValue isEqual:@"ArcticAMP"] && [skinFile.stringValue isEqual:@"预览测试.skn"]);
      CHECK([author.stringValue isEqual:@"MagiColor"] && [homepage.stringValue isEqual:@"http://www.doggiehome.com/"]);
      CHECK([email.stringValue isEqual:@"magicolor@gmail.com"]);
      CHECK(render(view, @"皮肤信息"));
      fs::rename(root / "Skin/预览测试.skn", root / "预览测试.skn");
      CHECK(act(picker) && ![find(view, @"applySkin") isEnabled] && !skins.selectedName.length);
      CHECK([author.stringValue isEqual:@"—"] && [homepage.stringValue isEqual:@"—"] && [email.stringValue isEqual:@"—"]);
    }
    NSString *testFile = fs::exists(source) ? @"TT601 for 5.0.1.skn" : @"测试.skn";
    [picker selectItemAtIndex:[picker indexOfItemWithRepresentedObject:testFile]];
    CHECK(act(picker) && !skins.selectedName.length);
    CHECK([skinFile.stringValue isEqual:testFile]);
    if (fs::exists(source)) CHECK([author.stringValue isEqual:@"七龙帅"] && [homepage.stringValue isEqual:@"—"]);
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
    CHECK(!find(view, @"subpages") && !find(view, @"FontSize") && !find(view, @"FontFamily"));
    NSTextField *font = find(view, @"ListFont");
    CHECK(font.editable && font.enabled && font.stringValue.length);
    NSButton *relative = find(view, @"SaveRelativePath");
    CHECK(relative && !relative.enabled && !relative.state);
    NSTextField *height = find(view, @"RowHeightMultiplier");
    NSStepper *heightStep = find(view, @"RowHeightMultiplierStep");
    CHECK(height.editable && height.enabled && [height.stringValue isEqual:@"1.0"]);
    CHECK(fabs(NSMidY(height.frame) - NSMidY(font.frame)) <= 2 &&
          NSMaxX(heightStep.frame) > NSMaxX(font.frame));
    NSTextField *fontSize = find(view, @"ListFontSize");
    NSStepper *fontSizeStep = find(view, @"ListFontSizeStep");
    CHECK(fontSize.editable && fontSize.enabled && fontSizeStep.increment == 1);
    CHECK(heightStep.minValue == 1 && heightStep.maxValue == 2 && heightStep.increment == .1);
    clickTab(heightStep, .5, heightStep.isFlipped ? .25 : .75);
    CHECK([height.stringValue isEqual:@"1.1"] && skins.playlistView.rowHeightMultiplier == 1.1);
    wheel(height, 1);
    CHECK([height.stringValue isEqual:@"1.2"]);
    wheel(heightStep, -1);
    CHECK([height.stringValue isEqual:@"1.1"]);
    [height selectText:nil];
    [height.currentEditor doCommandBySelector:@selector(moveUp:)];
    CHECK([height.stringValue isEqual:@"1.2"]);
    height.currentEditor.string = @"3";
    CHECK([window makeFirstResponder:nil] && [height.stringValue isEqual:@"2.0"]);
    height.stringValue = @"0.7";
    CHECK(act(height) && [height.stringValue isEqual:@"1.0"]);
    height.stringValue = @"1.47";
    CHECK(act(height) && [height.stringValue isEqual:@"1.5"]);
    height.stringValue = @"abc";
    CHECK(act(height) && [height.stringValue isEqual:@"1.5"]);
    CHECK(![settings valuesInSection:@"PlayList"][@"RowHeightMultiplier"]);
    NSPopUpButton *mode = find(view, @"ReadInfoMode");
    CHECK(([mode.itemTitles isEqual:@[@"显示", @"添加", @"播放"]]));
    CHECK(mode.enabled && mode.indexOfSelectedItem == 0);
    for (NSInteger i : {1, 2, 0}) {
      [mode selectItemAtIndex:i];
      CHECK(act(mode) && [[settings valuesInSection:@"PlayList"][@"ReadInfoMode"] integerValue] == i);
    }
    NSButton *protect = find(view, @"DisableDelFile");
    CHECK(protect.state && protect.enabled && !find(view, @"SaveTags"));
    NSButton *ignore = find(view, @"IgnoreBadFiles");
    CHECK(ignore.enabled && !ignore.state);
    [ignore performClick:nil];
    CHECK([[settings valuesInSection:@"PlayList"][@"IgnoreBadFiles"] isEqual:@"1"]);
    NSTextField *tag = find(view, @"TagTitleFormat"), *fallback = find(view, @"DefTitleFormat");
    NSButton *useTags = find(view, @"TagFormat");
    CHECK(useTags.state && tag.enabled && fallback.enabled);
    [useTags performClick:nil];
    CHECK(!tag.enabled && fallback.enabled);
    [useTags performClick:nil];
    tag.stringValue = @"%I %(Composer)";
    CHECK(act(tag) && [[settings valuesInSection:@"PlayList"][@"TagTitleFormat"] isEqual:tag.stringValue]);
    tag.stringValue = @"%A - %T";
    CHECK(act(tag));
    CHECK(NSMidY(mode.frame) == NSMidY([find(view, @"ItemTips") frame]));
    NSButton *tips = find(view, @"ItemTips");
    CHECK(tips.state);
    [tips performClick:nil];
    CHECK([[settings valuesInSection:@"PlayList"][@"ItemTips"] isEqual:@"0"]);
    [tips performClick:nil];
    NSString *savedFamily = skins.playlistView.listFontFamily;
    font.stringValue = @" Helvetica Neue ,  DengXian,  ";
    CHECK(![skins.playlistView.listFont.familyName isEqual:@"Helvetica Neue"]);
    fontSize.stringValue = @"15";
    CHECK(act(fontSize) && skins.playlistView.listFont.pointSize == 15);
    CHECK([skins.playlistView.listFontFamily isEqual:savedFamily]);
    CHECK(skins.playlistView.rowHeightMultiplier == 1.5);
    NSColorWell *highlight = find(view, @"Color_Hilight");
    NSColorPanel *colorPanel = NSColorPanel.sharedColorPanel;
    colorPanel.alphaValue = 0;
    // 测试进程不激活应用，仍需把透明的系统面板纳入窗口层级来验证两种打开顺序。
    colorPanel.hidesOnDeactivate = NO;
    colorPanel.ignoresMouseEvents = YES;
    clickTab(highlight, .5, .5);
    CHECK(colorPanel.visible && highlight.active);
    escapeKey(colorPanel);
    CHECK(!colorPanel.visible && !highlight.active && window.visible);
    clickTab(highlight, .5, .5);
    escapeKey(window);
    CHECK(!colorPanel.visible && !highlight.active && window.visible);
    CHECK(window.visible);
    NSArray *colorFields = @[@"Color_Text", @"Color_Number", @"Color_Hilight", @"Color_Duration",
                        @"Color_Bkgnd", @"Color_Bkgnd2", @"Color_Select"];
    NSMutableDictionary *expectedColors = [NSMutableDictionary new];
    for (NSUInteger i = 0; i < colorFields.count; ++i) {
      NSString *field = colorFields[i];
      NSColorWell *well = find(view, field);
      CHECK(well && well.enabled);
      clickTab(well, .5, .5);
      CHECK(well.active && colorPanel.visible && (well == highlight || !highlight.active));
      NSUInteger rgb = i + 1;
      NSColor *color = [NSColor colorWithSRGBRed:rgb & 1 green:(rgb >> 1) & 1 blue:rgb >> 2 alpha:1];
      expectedColors[field] = color;
      colorPanel.color = color;
      CHECK([well.color isEqual:color] && [skins.playlistView.listColors[field] isEqual:color]);
      CHECK(![settings valuesInSection:@"PlayList"][field]);
    }
    CHECK(act(find(view, @"saveAll")));
    CHECK([skins.playlistView.listFontFamily isEqual:@"Helvetica Neue, DengXian"]);
    CHECK([[settings history:@"LastActivePage"] isEqual:@"5"]);
    CHECK([settings playerValue:@"ShowElapsedTime" fallback:-1] == 1);
    CHECK([settings playerValue:@"PlayMode" fallback:-1] == 4);
    CHECK(([[saved valuesInSection:@"Playback"] isEqual:@{
      @"AutoPlay":@"1", @"ContinuePlay":@"1", @"StopWhenFail":@"1",
      @"TracksInterval":@"10",
      @"Speed":@"2", @"SpeedCustom":@"1.35",
      @"ReplayGainMode":@"1", @"ReplayGainPreamp":@"0"
    }]));
    CHECK(![settings valuesInSection:@"Lyric"].count);
    CHECK([settings playerValue:@"AutoSwitchList" fallback:-1] == 1);
    NSString *external = skins.selectedName;
    CHECK([skins selectSkin:@""] && ![skins.playlistView.listColors[@"Color_Hilight"] isEqual:highlight.color]);
    [window update];
    CHECK(!colorPanel.visible && skins.playlistView.rowHeightMultiplier == 1.);
    NSColorWell *current = find(view, @"Color_Hilight");
    CHECK(current && current != highlight && [current.color isEqual:skins.playlistView.listColors[@"Color_Hilight"]]);
    CHECK([skins selectSkin:external] && [skins.playlistView.listColors isEqual:expectedColors]);
    CHECK(skins.playlistView.rowHeightMultiplier == 1.5);
    CHECK(skins.playlistView.listFont.pointSize == 15 && [skins.playlistView.listFont.familyName isEqual:@"Helvetica Neue"]);
    [controller selectPage:5];
    CHECK(!((NSButton *)find(view, @"TitleNumber")).state);
    ignore = find(view, @"IgnoreBadFiles");
    CHECK(ignore.state);
    [ignore performClick:nil];
    CHECK([[settings valuesInSection:@"PlayList"][@"IgnoreBadFiles"] isEqual:@"0"]);
    CHECK(!((NSButton *)find(view, @"EnableDragDrop")).state);
    clickTab(find(view, @"Color_Number"), .5, .5);
    CHECK(colorPanel.visible);
    [controller selectPage:13];
    CHECK(!colorPanel.visible);
    CHECK(!find(view, @"render_scale_percent") && find(view, @"display_mode"));
    CHECK(render(view, @"全屏显示"));
    NSButton *transparent = find(view, @"lyric_transparent");
    CHECK(transparent.enabled && !transparent.state && transparent.toolTip.length);
    [transparent performClick:nil];
    CHECK([[saved valuesInSection:@"fullscreen"][@"lyric_transparent"] boolValue]);
    [transparent performClick:nil];
    CHECK(![[saved valuesInSection:@"fullscreen"][@"lyric_transparent"] boolValue]);
    NSButton *unified = find(view, @"unified");
    NSPopUpButton *edit = find(view, @"edit_visual_type");
    NSPopUpButton *rel = find(view, @"rel_");
    NSPopUpButton *pct = find(view, @"pct_");
    CHECK(unified.state && !edit.enabled && pct.selectedTag == 100);
    [rel selectItemWithTag:3];
    CHECK(act(rel));
    [pct selectItemWithTag:25];
    CHECK(act(pct));
    [unified performClick:nil];
    CHECK(edit.enabled && rel.selectedTag == 0 && pct.selectedTag == 100);
    [edit selectItemWithTag:3];
    CHECK(act(edit));
    [rel selectItemWithTag:4];
    CHECK(act(rel));
    [pct selectItemWithTag:60];
    CHECK(act(pct));
    [unified performClick:nil];
    CHECK(!edit.enabled && rel.selectedTag == 3 && pct.selectedTag == 25);
    NSDictionary *layout = [saved valuesInSection:@"fullscreen"];
    CHECK([layout[@"rel_wave"] intValue] == 4 && [layout[@"pct_wave"] intValue] == 60);
    NSTextField *fsFont = find(view, @"lyric_font_family");
    fsFont.stringValue = @" Helvetica Neue ,  , DengXian ";
    NSMenu *effects = [skins.window.contentView.menu itemWithTag:145].submenu;
    NSMenu *picture = [skins popupForResource:391];
    NSArray *flags = @[@"lyric_fade_current", @"lyric_karaoke", @"lyric_transparent", @"lyric_auto_font"];
    for (NSMenu *menu in @[effects, picture]) {
      NSInteger start = [menu indexOfItemWithTag:390] + 1;
      CHECK(start > 0 && [menu itemAtIndex:start].separatorItem);
      for (NSInteger i = 0; i < 5; ++i)
        CHECK([menu itemAtIndex:start + 1 + i].tag == 90303 + i);
      CHECK([menu itemAtIndex:start + 6].separatorItem);
    }
    for (NSUInteger i = 0; i < flags.count; ++i) {
      NSButton *box = find(view, flags[i]);
      NSInteger tag = 90303 + i;
      BOOL old = box.state;
      [effects update];
      CHECK(box && [effects itemWithTag:tag].state == old);
      CHECK(run(effects, tag));
      [window update];
      [picture update];
      CHECK(box.state == !old && [picture itemWithTag:tag].state == !old);
      CHECK([[saved valuesInSection:@"fullscreen"][flags[i]] boolValue] == !old);
      [box performClick:nil];
      [effects update];
      CHECK([effects itemWithTag:tag].state == old);
    }
    NSPopUpButton *displayMode = find(view, @"display_mode");
    CHECK([[effects itemWithTag:90307].title isEqual:@"返回窗口模式"]);
    CHECK(run(picture, 90307));
    [window update];
    [effects update];
    CHECK(displayMode.selectedTag == 1 && [[effects itemWithTag:90307].title isEqual:@"切换全屏模式"]);
    CHECK(run(effects, 90307));
    [window update];
    CHECK(displayMode.selectedTag == 0 && [fsFont.stringValue isEqual:@" Helvetica Neue ,  , DengXian "]);
    CHECK(![saved valuesInSection:@"fullscreen"][@"lyric_font_family"]);
    CHECK(act(find(view, @"saveAll")));
    CHECK([[saved valuesInSection:@"fullscreen"][@"lyric_font_family"] isEqual:@"Helvetica Neue, DengXian"]);
    escapeKey(window);
    CHECK(window.visible);
    CHECK(!(controller.window.styleMask & NSWindowStyleMaskTitled));
    CHECK(!(controller.window.styleMask & NSWindowStyleMaskMiniaturizable));
    NSButton *close = find(view, @"titleClose");
    CHECK(close.superview.subviews.count == 1);
    NSPoint center = [close convertPoint:NSMakePoint(NSMidX(close.bounds), NSMidY(close.bounds)) toView:view.superview];
    CHECK([view hitTest:center] == close && act(close));
    CHECK(controller.window.contentView == view);
    SettingsWindow *again = [[SettingsWindow alloc] initWithSettings:settings data:data];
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
    CHECK([find(again.window.contentView, @"SnapDistance") integerValue] == 7);
    CHECK([find(again.window.contentView, @"TitleSlideInterval") integerValue] == 1);
    [again selectPage:2];
    CHECK(render(again.window.contentView, @"深色播放"));
    [again selectPage:3];
    CHECK(render(again.window.contentView, @"深色快捷键"));
    [again selectPage:4];
    NSSlider *restoredFPS = find(again.window.contentView, @"visual_fps");
    CHECK(restoredFPS.integerValue == 47);
    CHECK([find(again.window.contentView, @"render_scale_percent") integerValue] == 75);
    CHECK(act(find(again.window.contentView, @"subpage.示波显示")));
    CHECK(find(again.window.contentView, @"scope_line_width"));
    CHECK(render(again.window.contentView, @"深色视觉效果"));
    [again selectPage:5];
    CHECK(render(again.window.contentView, @"深色播放列表"));
    [again.window close];
    NSString *component = [@"目录" stringByPaddingToLength:70 withString:@"abc" startingAtIndex:0];
    NSURL *nested = [[data URLByAppendingPathComponent:component] URLByAppendingPathComponent:component];
    SettingsWindow *longPath = [[SettingsWindow alloc] initWithSettings:settings data:nested];
    [longPath selectPage:1];
    NSView *content = longPath.window.contentView;
    NSTextField *wrapped = find(content, @"DataPath");
    NSButton *folder = find(content, @"RevealDataFolder");
    CHECK([wrapped.stringValue isEqual:nested.path] && !wrapped.editable && wrapped.selectable);
    CHECK(NSHeight(wrapped.frame) > 40 && NSMaxY(wrapped.frame) <= NSHeight(wrapped.superview.bounds));
    CHECK(NSMaxX(wrapped.frame) < NSMinX(folder.frame) && NSMaxX(folder.frame) <= NSWidth(folder.superview.bounds));
    CHECK(render(content, @"长数据目录"));
    [longPath.window close];
    [skins.window close];
    fs::remove_all(root);
  }
}
