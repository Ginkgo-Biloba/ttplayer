#import "SkinController.h"
#import "SkinPanel.h"
#import "AppearanceSettings.h"

@interface PlayerWindow : NSWindow
@end
@implementation PlayerWindow
- (BOOL)canBecomeKeyWindow { return YES; }
- (BOOL)canBecomeMainWindow { return YES; }
@end

@implementation SkinController {
  NSURL *_directory;
  NSURL *_builtin;
  AppearanceSettings *_settings;
}

- (instancetype)initWithData:(NSURL *)data resources:(NSURL *)resources
                    settings:(AppearanceSettings *)settings {
  if (!(self = [super init])) return nil;
  _directory = [data URLByAppendingPathComponent:@"Skin" isDirectory:YES];
  _builtin = [resources URLByAppendingPathComponent:@"Skin/Default.skn"];
  _settings = settings;
  _window = [[PlayerWindow alloc] initWithContentRect:NSMakeRect(0, 0, 1, 1)
    styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskMiniaturizable
    backing:NSBackingStoreBuffered defer:NO];
  _window.title = @"千千静听";
  _window.opaque = NO;
  _window.backgroundColor = NSColor.clearColor;
  _window.releasedWhenClosed = NO;

  // 启动时先验证实际包，禁止把旧皮肤的配置写回默认皮肤。
  if (![self applySkin:settings.skin] && ![self applySkin:@""]) return nil;
  [_window center];
  return self;
}

- (BOOL)applySkin:(NSString *)name {
  NSURL *url = _builtin;
  if (name.length) {
    if (![name.lastPathComponent isEqual:name] || ![name.pathExtension.lowercaseString isEqual:@"skn"])
      return NO;
    url = [_directory URLByAppendingPathComponent:name];
  }
  if (![NSFileManager.defaultManager isReadableFileAtPath:url.path]) return NO;
  SkinPanel *panel = [SkinPanel panelWithPackage:url];
  if (!panel) return NO;
  _selectedName = [name copy];
  NSRect old = _window.frame;
  NSSize size = panel.frame.size;
  [_window setFrame:NSMakeRect(old.origin.x, NSMaxY(old) - size.height, size.width, size.height)
            display:NO];
  _window.contentView = panel;
  panel.menu = [self skinMenu];
  [_window invalidateShadow];
  return YES;
}

- (BOOL)selectSkin:(NSString *)name {
  if (![self applySkin:name]) return NO;
  [_settings saveSkin:name];
  return YES;
}

- (void)choose:(NSMenuItem *)item {
  BOOL ok = [self selectSkin:item.representedObject];
  if (ok && !_settings.warning) return;
  NSAlert *alert = [NSAlert new];
  alert.messageText = ok ? _settings.warning : @"皮肤加载失败，已保留当前皮肤。";
  [alert beginSheetModalForWindow:_window completionHandler:nil];
}

- (NSMenu *)skinMenu {
  NSMenu *menu = [[NSMenu alloc] initWithTitle:@"皮肤"];
  menu.delegate = self;
  [self menuNeedsUpdate:menu];
  return menu;
}

- (void)menuNeedsUpdate:(NSMenu *)menu {
  [menu removeAllItems];
  NSArray<NSString *> *files = [NSFileManager.defaultManager
    contentsOfDirectoryAtPath:_directory.path error:nullptr];
  NSMutableArray *names = [NSMutableArray arrayWithObject:@""];
  for (NSString *file in [files sortedArrayUsingSelector:@selector(localizedStandardCompare:)]) {
    if ([file.pathExtension.lowercaseString isEqual:@"skn"] && ![file hasPrefix:@"."])
      [names addObject:file];
  }
  for (NSString *name in names) {
    NSString *title = name.length ? name.stringByDeletingPathExtension : @"内置默认皮肤";
    NSMenuItem *item = [menu addItemWithTitle:title action:@selector(choose:) keyEquivalent:@""];
    item.representedObject = name;
    item.target = self;
    item.state = [name isEqual:_selectedName] ? NSControlStateValueOn : NSControlStateValueOff;
  }
}
@end
