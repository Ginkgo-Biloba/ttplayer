#import "PanelDrag.h"
#import "SkinController.h"
#import "SkinPanel.h"
#import "AppearanceSettings.h"
#import "Playback.h"
#include <filesystem>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { NSLog(@"失败，第 %d 行：%s", __LINE__, #x); return 1; } } while (0)

static int geometry() {
  using namespace panelLayout;
  NSRect areas[] = {NSMakeRect(0, 40, 1400, 820), NSMakeRect(-1600, 100, 1400, 900)};
  NSRect left = NSMakeRect(-1200, 230, 336, 179);
  CHECK(NSEqualRects(decode(encode(left, 900), 900), left));
  for (NSString *bad in @[@"", @"0,0,0,0", @"x,0,50,50", @"0,0,1,1oops", @"0,0,99999999,1", @"1,2,3"])
    CHECK(NSIsEmptyRect(decode(bad, 900)));
  NSRect group[] = {left, NSMakeRect(-863, 286, 336, 123), NSMakeRect(-863, 150, 336, 136),
                    NSMakeRect(200, 200, 336, 173)};
  recover(group, areas, 10);
  CHECK(NSEqualRects(group[0], left));
  CHECK(NSMinX(group[1]) == NSMaxX(left) && NSMinX(group[2]) == NSMaxX(left));
  CHECK(NSMaxY(group[2]) == NSMinY(group[1]));
  NSRect independent = group[3];
  recover(group, {areas, 1}, 10);
  for (NSRect rect : group) CHECK(NSContainsRect(areas[0], rect));
  CHECK(NSMinX(group[1]) == NSMaxX(group[0]) && NSMinX(group[2]) == NSMaxX(group[0]));
  CHECK(NSMaxY(group[2]) == NSMinY(group[1]) && NSEqualRects(group[3], independent));
  NSRect separate[] = {left, NSOffsetRect(left, 337, 0)};
  recover(separate, areas, 0);
  CHECK(NSMinX(separate[1]) == NSMaxX(left) + 1);
  separate[1] = NSOffsetRect(left, 347, 0);
  recover(separate, areas, 10);
  CHECK(NSMinX(separate[1]) == NSMaxX(left) + 11);
  NSRect gap = NSMakeRect(-160, 300, 70, 70);
  recover({&gap, 1}, areas, 10);
  CHECK(NSContainsRect(areas[1], gap));
  // 独立的桌面歌词使用单矩形恢复，不参与普通或迷你窗口组。
  NSRect desktop = decode(@"1007,994,1909,1034", 900);
  recover({&desktop, 1}, {areas, 1}, 0);
  CHECK(NSMaxX(desktop) == NSMaxX(areas[0]) && NSMinY(desktop) == NSMinY(areas[0]));
  NSRect giant = NSMakeRect(-3000, 1000, 1700, 1200);
  NSSize minimum = NSMakeSize(327, 124);
  CHECK(NSEqualSizes(restoredSize(giant, minimum, {areas, 1}), areas[0].size));
  CHECK(NSEqualSizes(restoredSize(NSMakeRect(5, 50, 1, 2), minimum, areas), minimum));
  recover({&giant, 1}, {areas, 1}, 0);
  CHECK(NSMinX(giant) == NSMinX(areas[0]) && NSMaxY(giant) == NSMaxY(areas[0]));
  return 0;
}

int main(int argc, char **argv) {
  @autoreleasepool {
    CHECK(argc == 3 && geometry() == 0);
    [NSApplication.sharedApplication setActivationPolicy:NSApplicationActivationPolicyProhibited];
    namespace fs = std::filesystem;
    auto pattern = (fs::path(argv[1]) / "layout.XXXXXX").string();
    CHECK(mkdtemp(pattern.data()));
    fs::path dir(pattern);
    fs::create_directory(dir / "Skin");
    fs::copy_file(fs::path(argv[2]) / "Skin/Default.skn", dir / "Skin/另一套.skn");
    NSURL *data = [NSURL fileURLWithPath:@(dir.c_str()) isDirectory:YES];
    auto start = [&] {
      return [[SkinController alloc] initWithData:data resources:[NSURL fileURLWithPath:@(argv[2])]
        settings:[[AppearanceSettings alloc] initWithDirectory:data] playback:[[Playback alloc] initSilent:YES]];
    };
    auto first = start();
    CHECK(first && !fs::exists(dir / "TTPlayer.xml") && !fs::exists(dir / "Skin/Default.xml"));
    NSRect screen = first.window.screen.visibleFrame;
    CGFloat x = NSMinX(screen) + 42, top = NSMaxY(screen) - 60;
    NSRect main = NSMakeRect(x, top - 141, 327, 141);
    NSRect eq = NSMakeRect(x, NSMinY(main) - 99, 327, 99);
    NSRect list = NSMakeRect(x, NSMinY(eq) - 124, 327, 124);
    NSRect lyric = NSMakeRect(x + 418, top - 174, 327, 122);
    [first.window setFrameOrigin:main.origin];
    [[first windowForRole:@"equalizer"] setFrameOrigin:eq.origin];
    [[first windowForRole:@"playlist"] setFrameOrigin:list.origin];
    [[first windowForRole:@"lyric"] setFrameOrigin:lyric.origin];
    CHECK([first saveSession]);
    [first.window close];
    AppearanceSettings *settings = [[AppearanceSettings alloc] initWithDirectory:data];
    AppearanceSettings *profile = [[AppearanceSettings alloc] initWithFile:
      [data URLByAppendingPathComponent:@"Skin/Default.xml"]];
    for (NSString *key in @[@"PlayerWnd", @"LyricWnd", @"PlayerWnd2", @"LyricWnd2", @"PlayListWnd", @"EqualizerWnd"])
      CHECK([settings playerString:key].length && [[settings playerString:key] isEqual:[profile playerString:key]]);
    CHECK([profile savePlayerValues:@{@"PlayerWnd":@"101,101,428,242"}]);
    auto again = start();
    CHECK(NSEqualRects(again.window.frame, main));
    [again.window setFrameOrigin:NSMakePoint(x + 82, top - 53)];
    [NSNotificationCenter.defaultCenter postNotificationName:NSApplicationDidChangeScreenParametersNotification
                                                       object:NSApp];
    CHECK(NSEqualRects(again.window.frame, main));
    CHECK(NSEqualRects([again windowForRole:@"equalizer"].frame, eq));
    CHECK(NSEqualRects([again windowForRole:@"playlist"].frame, list));
    CHECK(NSEqualRects([again windowForRole:@"lyric"].frame, lyric));
    auto panel = (SkinPanel *)again.window.contentView;
    PanelDrag *drag = [panel.delegate beginDrag:panel at:NSZeroPoint edges:0];
    [drag moveTo:NSMakePoint(23, -17)];
    [panel.delegate finishPanelDrag];
    main = NSOffsetRect(main, 23, -17);
    CHECK(NSEqualRects([again windowForRole:@"playlist"].frame, NSOffsetRect(list, 23, -17)));
    CHECK(NSEqualRects([again windowForRole:@"lyric"].frame, lyric));
    auto afterDrag = start();
    CHECK(NSEqualRects(afterDrag.window.frame, main));
    [afterDrag.window close];
    CHECK([again selectSkin:@"另一套.skn"]);
    [again.window setFrameOrigin:NSMakePoint(x + 140, top - 200)];
    NSRect other = again.window.frame;
    CHECK([again selectSkin:@""] && NSEqualRects(again.window.frame, main));
    CHECK([again selectSkin:@"另一套.skn"] && NSEqualRects(again.window.frame, other));
    CHECK([again selectSkin:@""]);
    panel = (SkinPanel *)again.window.contentView;
    [panel.delegate panel:panel activate:@"minimode"];
    [again.window setFrameOrigin:NSMakePoint(x + 30, top - 70)];
    NSRect small = again.window.frame;
    CHECK([again saveSession]);
    [again.window close];
    auto mini = start();
    CHECK(NSEqualRects(mini.window.frame, small));
    panel = (SkinPanel *)mini.window.contentView;
    [panel.delegate panel:panel activate:@"minimode"];
    CHECK(NSEqualRects(mini.window.frame, main));
    [mini.window close];
    NSDictionary *offscreen = @{@"PlayerWnd":@"-80000,200,-79673,341",
      @"PlayListWnd":@"-80000,341,-79673,565", @"LyricWnd":@"bad", @"DesklrcWnd":@"10,20,800,80"};
    CHECK([settings savePlayerValues:offscreen]);
    auto recovered = start();
    CHECK(NSContainsRect(recovered.window.screen.visibleFrame, recovered.window.frame));
    NSRect playlist = [recovered windowForRole:@"playlist"].frame;
    CHECK(NSHeight(playlist) == 224 && NSMaxY(playlist) == NSMinY(recovered.window.frame));
    CHECK(NSEqualRects([recovered windowForRole:@"lyric"].frame, lyric));
    CHECK([recovered saveSession] && [[settings playerString:@"DesklrcWnd"] isEqual:@"10,20,800,80"]);
    CHECK(![profile playerString:@"DesklrcWnd"].length);
    [recovered.window close];
    CHECK(([settings savePlayerValues:@{@"PlayListWnd":@"0,0,16384,16384", @"LyricWnd":@"0,0,1,1"}]));
    auto smallerScreen = start();
    NSWindow *large = [smallerScreen windowForRole:@"playlist"];
    CHECK(NSEqualRects(large.frame, large.screen.visibleFrame));
    NSWindow *tiny = [smallerScreen windowForRole:@"lyric"];
    CHECK(NSEqualSizes(tiny.frame.size, [(SkinPanel *)tiny.contentView minimumPanelSize]));
    [smallerScreen.window close];
    fs::remove_all(dir);
  }
}
