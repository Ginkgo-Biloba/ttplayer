#import "PlayerDelegate.h"
#import "AppearanceSettings.h"

#include <fstream>
#include <unistd.h>

#define CHECK(condition) do { if (!(condition)) { \
  fprintf(stderr, "Failed at line %d: %s\n", __LINE__, #condition); return 1; \
} } while (0)

static NSSegmentedControl *appearanceControl(NSView *view) {
  for (NSView *child in view.subviews) {
    if ([child.identifier isEqual:@"MacAppearance"]) return (NSSegmentedControl *)child;
    if (auto match = appearanceControl(child)) return match;
  }
  return nil;
}

static void selectMode(NSSegmentedControl *control, PlayerAppearance mode) {
  control.selectedSegment = mode;
  [control sendAction:control.action to:control.target];
}

int main(int argc, char **argv) {
  @autoreleasepool {
    CHECK(argc == 2);
    namespace fs = std::filesystem;
    auto pattern = (fs::path(argv[1]) / "window.XXXXXX").string();
    CHECK(mkdtemp(pattern.data()));
    const fs::path root(pattern);
    const auto portable = root / "绿色目录";
    fs::create_directories(portable);
    std::ofstream(portable / "Portable.ini") << "marker";
    auto paths = AppPaths::resolve(portable / "TTPlayer.app", root / "support", root / "caches");

    [NSApplication.sharedApplication setActivationPolicy:NSApplicationActivationPolicyProhibited];
    PlayerDelegate *delegate = [PlayerDelegate new];
    [delegate prepareWindow:paths];
    [delegate createMenu];
    CHECK(!delegate.window.visible);
    CHECK(NSApp.mainMenu.numberOfItems >= 2);
    NSSegmentedControl *control = appearanceControl(delegate.window.contentView);
    CHECK(control && control.selectedSegment == PlayerAppearanceSystem);
    CHECK(!fs::exists(portable / "TTPlayer.xml"));
    selectMode(control, PlayerAppearanceLight);
    CHECK([delegate.window.effectiveAppearance.name isEqual:NSAppearanceNameAqua]);
    selectMode(control, PlayerAppearanceDark);
    CHECK([delegate.window.effectiveAppearance.name isEqual:NSAppearanceNameDarkAqua]);
    CHECK(fs::exists(portable / "TTPlayer.xml"));
    CHECK(!fs::exists(root / "support"));

    PlayerDelegate *reopened = [PlayerDelegate new];
    [reopened prepareWindow:paths];
    control = appearanceControl(reopened.window.contentView);
    CHECK(control.selectedSegment == PlayerAppearanceDark);
    selectMode(control, PlayerAppearanceSystem);
    CHECK(NSApp.appearance == nil);
    [delegate.window close];
    [reopened.window close];

    NSURL *url = [NSURL fileURLWithFileSystemRepresentation:portable.c_str()
                                              isDirectory:YES relativeToURL:nil];
    const auto load = [&] { return [[AppearanceSettings alloc] initWithDirectory:url]; };
    NSURL *xml = [url URLByAppendingPathComponent:@"TTPlayer.xml"];
    CHECK(load().mode == PlayerAppearanceSystem);
    std::ofstream(portable / "TTPlayer.xml") << "<ttplayer><Player name='示例'/></ttplayer>";
    [load() saveMode:PlayerAppearanceLight];
    NSXMLDocument *doc = [[NSXMLDocument alloc] initWithContentsOfURL:xml options:0 error:nullptr];
    CHECK([[[doc.rootElement childAtIndex:0] name] isEqual:@"Player"]);
    CHECK([doc.rootElement.XMLString containsString:@"示例"]);
    CHECK(load().mode == PlayerAppearanceLight);

    fs::permissions(portable / "TTPlayer.xml", fs::perms::owner_read);
    AppearanceSettings *readOnlyFile = load();
    [readOnlyFile saveMode:PlayerAppearanceDark];
    CHECK(readOnlyFile.warning.length && load().mode == PlayerAppearanceLight);
    fs::permissions(portable / "TTPlayer.xml", fs::perms::owner_read | fs::perms::owner_write);
    fs::permissions(portable, fs::perms::owner_read | fs::perms::owner_exec);
    AppearanceSettings *locked = load();
    CHECK(locked.warning.length);
    [locked saveMode:PlayerAppearanceDark];
    CHECK(locked.warning.length && load().mode == PlayerAppearanceLight);
    fs::permissions(portable, fs::perms::owner_all);

    for (NSString *invalid in @[@"<ttplayer>", @"<other/>", @"", @"<!DOCTYPE ttplayer><ttplayer/>"]) {
      NSData *original = [invalid dataUsingEncoding:NSUTF8StringEncoding];
      CHECK([original writeToURL:xml atomically:YES]);
      AppearanceSettings *settings = load();
      CHECK(settings.warning.length);
      [settings saveMode:PlayerAppearanceDark];
      CHECK(settings.warning.length);
      CHECK([[NSData dataWithContentsOfURL:xml] isEqual:original]);
    }
    NSData *before = [NSData dataWithContentsOfURL:xml];
    fs::remove(portable / "Portable.ini");
    auto standard = AppPaths::resolve(portable / "TTPlayer.app", root / "support", root / "caches");
    PlayerDelegate *normal = [PlayerDelegate new];
    [normal prepareWindow:standard];
    selectMode(appearanceControl(normal.window.contentView), PlayerAppearanceDark);
    CHECK(fs::is_regular_file(root / "support" / "TTPlayer" / "TTPlayer.xml"));
    CHECK([[NSData dataWithContentsOfURL:xml] isEqual:before]);
    [normal.window close];
    fs::remove_all(root);
    return 0;
  }
}
