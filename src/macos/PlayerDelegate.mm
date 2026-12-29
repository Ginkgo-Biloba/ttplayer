#include "AudioSupport.hpp"
#import "PlayerDelegate.h"
#import "AppearanceSettings.h"
#import "SkinController.h"
#import "SkinPanel.h"
#include <stdexcept>

static std::filesystem::path userDirectory(NSSearchPathDirectory directory) {
  NSURL *url = [NSFileManager.defaultManager URLsForDirectory:directory
                                                   inDomains:NSUserDomainMask].firstObject;
  if (!url) throw std::runtime_error("Missing user directory");
  return url.fileSystemRepresentation;
}

static NSTextField *label(NSString *text, CGFloat size, NSFontWeight weight) {
  auto *field = [NSTextField labelWithString:text];
  field.font = [NSFont systemFontOfSize:size weight:weight];
  [field sizeToFit];
  return field;
}

@implementation PlayerDelegate {
  NSURL *_dataURL;
  AppearanceSettings *_settings;
  SkinController *_skins;
  NSTextField *_warning;
}

- (void)applyAppearance {
  switch (_settings.mode) {
    case PlayerAppearanceLight: NSApp.appearance = [NSAppearance appearanceNamed:NSAppearanceNameAqua]; break;
    case PlayerAppearanceDark: NSApp.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua]; break;
    case PlayerAppearanceSystem: NSApp.appearance = nil; break;
  }
  _warning.stringValue = _settings.warning ?: @"";
}

- (void)changeAppearance:(NSSegmentedControl *)control {
  [_settings saveMode:static_cast<PlayerAppearance>(control.selectedSegment)];
  [self applyAppearance];
}

- (void)openDataFolder:(id)sender {
  NSError *error = nil;
  if (![NSFileManager.defaultManager createDirectoryAtURL:_dataURL
                              withIntermediateDirectories:YES attributes:nil error:&error]) {
    [self.window presentError:error];
    return;
  }
  if (![NSWorkspace.sharedWorkspace openURL:_dataURL]) {
    _warning.stringValue = @"无法在访达中打开数据目录。";
  }
}

- (void)showSettings:(id)sender {
  [self.window makeKeyAndOrderFront:nil];
}

- (void)createMenu {
  NSMenu *main = [NSMenu new];
  NSMenuItem *item = [main addItemWithTitle:@"TTPlayer" action:nil keyEquivalent:@""];
  NSMenu *app = [[NSMenu alloc] initWithTitle:@"TTPlayer"];
  item.submenu = app;
  [app addItemWithTitle:@"关于 TTPlayer" action:@selector(orderFrontStandardAboutPanel:)
          keyEquivalent:@""];
  auto *settings = [app addItemWithTitle:@"设置…" action:@selector(showSettings:) keyEquivalent:@","];
  settings.target = self;
  if (_skins) {
    settings.image = [NSApp.applicationIconImage copy];
    settings.image.size = NSMakeSize(16, 16);
  }
  [app addItemWithTitle:@"打开数据目录" action:@selector(openDataFolder:)
          keyEquivalent:@""].target = self;
  [app addItem:NSMenuItem.separatorItem];
  [app addItemWithTitle:@"隐藏 TTPlayer" action:@selector(hide:) keyEquivalent:@"h"];
  [app addItemWithTitle:@"退出 TTPlayer" action:@selector(terminate:) keyEquivalent:@"q"].image =
    TTMenuIcon(NSBundle.mainBundle.resourceURL, 0xe141);
  if (_skins) {
    [main addItemWithTitle:@"播放" action:nil keyEquivalent:@""].submenu = [_skins playbackMenu];
    [main addItemWithTitle:@"皮肤" action:nil keyEquivalent:@""].submenu = [_skins skinMenu];
  }
  NSMenu *window = [[NSMenu alloc] initWithTitle:@"窗口"];
  [main addItemWithTitle:@"窗口" action:nil keyEquivalent:@""].submenu = window;
  [_skins addWindowCommands:window];
  [window addItemWithTitle:@"最小化" action:@selector(performMiniaturize:) keyEquivalent:@"m"];
  [window addItemWithTitle:@"关闭" action:@selector(performClose:) keyEquivalent:@"w"];
  NSApp.mainMenu = main;
  NSApp.windowsMenu = window;
}

- (void)applicationDidFinishLaunching:(NSNotification *)notification {
  try {
    [self prepareWindow:AppPaths::resolve(NSBundle.mainBundle.bundleURL.fileSystemRepresentation,
                                         userDirectory(NSApplicationSupportDirectory),
                                         userDirectory(NSCachesDirectory))];
  } catch (const std::exception &) {
    NSAlert *alert = [NSAlert new];
    alert.messageText = @"无法确定数据目录";
    alert.informativeText = @"请检查文件夹权限，以及 Portable.ini 是否为普通文件。";
    [alert runModal];
    [NSApp terminate:nil];
    return;
  }
  for (const auto &decoder : audio::loadDecoders(NSBundle.mainBundle.privateFrameworksURL.fileSystemRepresentation)) {
    NSLog(@"无法加载音频解码器 %s", decoder.c_str());
  }
  _skins = [[SkinController alloc] initWithData:_dataURL resources:NSBundle.mainBundle.resourceURL
                                      settings:_settings];
  [self createMenu];
  if (_skins) {
    [_skins show];
  } else {
    _warning.stringValue = @"无法读取内置皮肤，请检查应用资源。";
    [self.window makeKeyAndOrderFront:nil];
  }
}

- (void)prepareWindow:(const AppPaths &)paths {
  _dataURL = [NSURL fileURLWithFileSystemRepresentation:paths.data.c_str()
                                           isDirectory:YES relativeToURL:nil];
  _settings = [[AppearanceSettings alloc] initWithDirectory:_dataURL];
  _window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 480, 242)
    styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable
    backing:NSBackingStoreBuffered defer:NO];
  self.window.title = @"TTPlayer";
  self.window.releasedWhenClosed = NO;
  NSView *view = self.window.contentView;
  NSImageView *icon = [NSImageView imageViewWithImage:
    [NSImage imageWithSystemSymbolName:@"music.note.list" accessibilityDescription:nil]];
  icon.symbolConfiguration = [NSImageSymbolConfiguration configurationWithPointSize:26
                                                                             weight:NSFontWeightMedium];
  icon.contentTintColor = NSColor.controlAccentColor;
  icon.frame = NSMakeRect(23, 164, 40, 44);
  [view addSubview:icon];
  NSTextField *title = label(@"千千静听", 20, NSFontWeightSemibold);
  [title setFrameOrigin:NSMakePoint(72, 184)];
  [view addSubview:title];
  NSTextField *mode = label(paths.portable ? @"绿色版" : @"标准版", 12, NSFontWeightRegular);
  mode.textColor = NSColor.secondaryLabelColor;
  [mode setFrameOrigin:NSMakePoint(72, 164)];
  [view addSubview:mode];
  NSBox *line = [NSBox new];
  line.boxType = NSBoxSeparator;
  line.frame = NSMakeRect(26, 143, 428, 1);
  [view addSubview:line];
  NSTextField *appearance = label(@"外观", 13, NSFontWeightMedium);
  [appearance setFrameOrigin:NSMakePoint(26, 101)];
  [view addSubview:appearance];
  NSSegmentedControl *options = [NSSegmentedControl segmentedControlWithLabels:
    @[@"跟随系统", @"浅色", @"深色"] trackingMode:NSSegmentSwitchTrackingSelectOne
    target:self action:@selector(changeAppearance:)];
  options.selectedSegment = _settings.mode;
  [options sizeToFit];
  [options setFrameOrigin:NSMakePoint(454 - options.frame.size.width, 96)];
  [view addSubview:options];
  NSTextField *folder = label(@"数据目录", 13, NSFontWeightMedium);
  [folder setFrameOrigin:NSMakePoint(26, 60)];
  [view addSubview:folder];
  NSButton *open = [NSButton buttonWithTitle:@"在访达中显示" target:self action:@selector(openDataFolder:)];
  [open sizeToFit];
  [open setFrameOrigin:NSMakePoint(457 - open.frame.size.width, 53)];
  [view addSubview:open];
  NSTextField *path = label(_dataURL.path, 12, NSFontWeightRegular);
  path.textColor = NSColor.secondaryLabelColor;
  path.lineBreakMode = NSLineBreakByTruncatingMiddle;
  path.selectable = YES;
  path.toolTip = _dataURL.path;
  path.frame = NSMakeRect(26, 32, 428, 19);
  [view addSubview:path];
  _warning = label(@"", 12, NSFontWeightRegular);
  _warning.textColor = NSColor.systemRedColor;
  _warning.frame = NSMakeRect(26, 10, 428, 18);
  [view addSubview:_warning];
  [self applyAppearance];
  [self.window center];
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)sender {
  return YES;
}
@end
