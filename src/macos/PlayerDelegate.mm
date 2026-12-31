#include "AudioSupport.hpp"
#import "PlayerDelegate.h"
#import "AppearanceSettings.h"
#import "SkinController.h"
#import "Playback.h"
#import "SettingsWindow.h"
#import "SkinPanel.h"
#import "StatusControls.h"
#include <stdexcept>

static std::filesystem::path userDirectory(NSSearchPathDirectory directory) {
  NSURL *url = [NSFileManager.defaultManager URLsForDirectory:directory
                                                   inDomains:NSUserDomainMask].firstObject;
  if (!url) throw std::runtime_error("Missing user directory");
  return url.fileSystemRepresentation;
}

@implementation PlayerDelegate {
  NSURL *_dataURL;
  AppearanceSettings *_settings;
  SkinController *_skins;
  SettingsWindow *_preferences;
  NSStatusItem *_statusItem;
}

- (void)showSettings:(id)sender {
  [_preferences showWindow:sender];
}

- (void)showSettingsPage:(NSNumber *)page {
  [_preferences selectPage:page.integerValue];
  [self showSettings:page];
}

- (void)showTrayIcon:(BOOL)show {
  if (!show) {
    if (_statusItem) [NSStatusBar.systemStatusBar removeStatusItem:_statusItem];
    _statusItem = nil;
    return;
  }
  if (_statusItem || !_skins) return;
  _statusItem = [NSStatusBar.systemStatusBar statusItemWithLength:NSSquareStatusItemLength];
  NSImage *image = [NSApp.applicationIconImage copy];
  image.size = NSMakeSize(18, 18);
  _statusItem.button.image = image;
  _statusItem.button.toolTip = @"千千静听";
  _statusItem.button.accessibilityLabel = @"千千静听";
  NSMenu *menu = [[NSMenu alloc] initWithTitle:@"千千静听"];
  menu.autoenablesItems = NO;
  menu.showsStateColumn = NO;
  NSMenuItem *controls = [menu addItemWithTitle:@"播放控制" action:nil keyEquivalent:@""];
  StatusControls *panel = [[StatusControls alloc] initWithPlayback:_skins.playback];
  controls.view = panel;
  menu.delegate = panel;
  _statusItem.menu = menu;
}

- (void)about:(id)sender {
  [NSApp orderFrontStandardAboutPanelWithOptions:@{NSAboutPanelOptionApplicationName:@"千千静听"}];
}

- (void)createMenu {
  NSMenu *main = [NSMenu new];
  NSMenuItem *item = [main addItemWithTitle:@"千千静听" action:nil keyEquivalent:@""];
  NSMenu *app = [[NSMenu alloc] initWithTitle:@"千千静听"];
  item.submenu = app;
  [app addItemWithTitle:@"关于千千静听" action:@selector(about:) keyEquivalent:@""].target = self;
  auto *settings = [app addItemWithTitle:@"设置…" action:@selector(showSettings:) keyEquivalent:@","];
  settings.target = self;
  if (_skins) {
    settings.image = [NSApp.applicationIconImage copy];
    settings.image.size = NSMakeSize(16, 16);
  }
  [app addItemWithTitle:@"打开数据目录" action:@selector(openDataFolder:)
          keyEquivalent:@""].target = _preferences;
  [app addItem:NSMenuItem.separatorItem];
  [app addItemWithTitle:@"隐藏千千静听" action:@selector(hide:) keyEquivalent:@"h"];
  [app addItemWithTitle:@"退出千千静听" action:@selector(terminate:) keyEquivalent:@"q"].image =
    TTMenuIcon(NSBundle.mainBundle.resourceURL, 0xe141);
  if (_skins) {
    [main addItemWithTitle:@"播放" action:nil keyEquivalent:@""].submenu = [_skins playbackMenu];
    [main addItemWithTitle:@"皮肤" action:nil keyEquivalent:@""].submenu = [_skins skinMenu];
  }
  NSMenu *window = [[NSMenu alloc] initWithTitle:@"窗口"];
  [main addItemWithTitle:@"窗口" action:nil keyEquivalent:@""].submenu = window;
  [_skins addWindowCommands:window];
  if (_skins) [window addItemWithTitle:@"全屏显示" action:nil keyEquivalent:@""].submenu = [_skins popupForResource:390];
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
  _preferences.skins = _skins;
  __weak PlayerDelegate *weakSelf = self;
  _preferences.showTrayIcon = ^(BOOL show) { [weakSelf showTrayIcon:show]; };
  [self showTrayIcon:_settings.trayIcon];
  [self createMenu];
  if (_skins) {
    [_skins show];
    [_skins.playback restoreStartupPlayback];
    if ([[_settings valuesInSection:@"General"][@"StartupMinimize"] boolValue])
      [_skins.window miniaturize:nil];
  } else {
    [_preferences showError:@"无法读取内置皮肤，请检查应用资源。"];
    [self.window makeKeyAndOrderFront:nil];
  }
}

- (void)prepareWindow:(const AppPaths &)paths {
  _dataURL = [NSURL fileURLWithFileSystemRepresentation:paths.data.c_str()
                                           isDirectory:YES relativeToURL:nil];
  _settings = [[AppearanceSettings alloc] initWithDirectory:_dataURL];
  _preferences = [[SettingsWindow alloc] initWithSettings:_settings data:_dataURL];
  _window = _preferences.window;
}

- (void)applicationWillTerminate:(NSNotification *)notification {
  [self showTrayIcon:NO];
  if (self.window.visible) [_preferences rememberPage];
  if (_skins && ![_skins saveSession]) NSLog(@"退出时无法保存播放列表或全局设置。");
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)sender {
  return YES;
}
@end
