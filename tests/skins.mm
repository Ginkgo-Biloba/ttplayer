#import "AppearanceSettings.h"
#import "SkinController.h"
#import "SkinPanel.h"
#include <filesystem>
#include <fstream>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { NSLog(@"失败，第 %d 行：%s", __LINE__, #x); return 1; } } while (0)

static NSURL *url(const std::filesystem::path &path) {
  return [NSURL fileURLWithFileSystemRepresentation:path.c_str() isDirectory:YES relativeToURL:nil];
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
      NSBitmapImageRep *bitmap = [panel bitmapImageRepForCachingDisplayInRect:panel.bounds];
      [panel cacheDisplayInRect:panel.bounds toBitmapImageRep:bitmap];
      CHECK(bitmap.bitmapData && bitmap.pixelsWide >= panel.bounds.size.width);
      NSString *output = NSProcessInfo.processInfo.environment[@"TT_SKIN_PREVIEWS"];
      if (output.length) {
        NSString *file = [output stringByAppendingPathComponent:[item.title stringByAppendingString:@".png"]];
        CHECK([[bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
               writeToFile:file atomically:YES]);
      }
      auto restored = start();
      CHECK(restored && [restored.selectedName isEqual:name]);
      [restored.window close];
    }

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
