#include <algorithm>
#import "SkinController.h"
#import "Playback.h"
#import "PlaylistView.h"
#import "SkinPanel.h"
#import "AppearanceSettings.h"

static NSDictionary *visibilityFields() {
  return @{@"playlist":@"PlayListVisible", @"lyric":@"LyricVisible", @"equalizer":@"EqualizerVisible"};
}

@interface PlayerWindow : NSWindow
@end
@implementation PlayerWindow
- (BOOL)canBecomeKeyWindow { return YES; }
- (BOOL)canBecomeMainWindow { return YES; }
@end

static PlayerWindow *createWindow(NSString *title, BOOL main) {
  NSWindowStyleMask mask = main ? NSWindowStyleMaskMiniaturizable : NSWindowStyleMaskBorderless;
  PlayerWindow *window = [[PlayerWindow alloc] initWithContentRect:NSMakeRect(0, 0, 1, 1)
    styleMask:mask backing:NSBackingStoreBuffered defer:NO];
  window.title = title;
  window.opaque = NO;
  window.backgroundColor = NSColor.clearColor;
  window.releasedWhenClosed = NO;
  window.acceptsMouseMovedEvents = YES;
  window.excludedFromWindowsMenu = !main;
  return window;
}

@interface SkinController () <SkinPanelDelegate>
@end

@implementation SkinController {
  Playback *_playback;
  NSURL *_directory;
  NSURL *_builtin;
  NSURL *_resources;
  AppearanceSettings *_settings;
  AppearanceSettings *_layout;
  NSDictionary<NSString *, NSWindow *> *_windows;
  NSDictionary<NSString *, SkinPanel *> *_panels;
  NSMutableSet<NSString *> *_visible;
  NSInteger _mode;
  BOOL _mini, _miniLyric;
}

- (instancetype)initWithData:(NSURL *)data resources:(NSURL *)resources
                    settings:(AppearanceSettings *)settings {
  return [self initWithData:data resources:resources settings:settings
                   playback:[[Playback alloc] initSilent:NO]];
}

- (instancetype)initWithData:(NSURL *)data resources:(NSURL *)resources
                    settings:(AppearanceSettings *)settings playback:(Playback *)playback {
  if (!(self = [super init])) return nil;
  _directory = [data URLByAppendingPathComponent:@"Skin" isDirectory:YES];
  _resources = resources;
  _builtin = [resources URLByAppendingPathComponent:@"Skin/Default.skn"];
  _settings = settings;
  _volume = std::clamp<NSInteger>([settings playerValue:@"Volume" fallback:100], 0, 100);
  _muted = [settings playerValue:@"Mute" fallback:0] != 0;
  _mode = std::clamp<NSInteger>([settings playerValue:@"PlayMode" fallback:2], 0, 4);
  _miniLyric = [settings playerValue:@"LyricVisible2" fallback:0] != 0;
  _playback = playback;
  [_playback configure:data settings:settings];
  _playback.elapsed = [settings playerValue:@"ShowElapsedTime" fallback:1] != 0;
  __weak SkinController *weakSelf = self;
  _playback.refresh = ^{ [weakSelf updatePlayback]; };
  _visible = [NSMutableSet new];
  _window = createWindow(@"千千静听", YES);
  _playback.window = _window;
  _windows = @{@"playlist":createWindow(@"播放列表", NO),
               @"lyric":createWindow(@"歌词", NO),
               @"equalizer":createWindow(@"均衡器", NO)};
  if (![self applySkin:settings.skin] && ![self applySkin:@""]) return nil;
  [_window center];
  [self positionWindows];
  return self;
}

- (NSWindow *)windowForRole:(NSString *)role { return _windows[role]; }

- (void)show {
  [_window makeKeyAndOrderFront:nil];
  [self updateWindows];
}

- (void)positionWindows {
  NSRect main = _window.frame;
  for (NSString *role in _windows) {
    SkinPanel *panel = _panels[role];
    if (!panel) continue;
    NSPoint offset = panel.offset;
    NSSize size = panel.frame.size;
    NSRect frame = NSMakeRect(NSMinX(main) + offset.x, NSMaxY(main) - offset.y - size.height,
                              size.width, size.height);
    [_windows[role] setFrame:frame display:NO];
  }
}

- (void)updateWindows {
  for (NSString *role in @[@"equalizer", @"playlist", @"lyric"]) {
    NSWindow *child = _windows[role];
    BOOL visible = _mini ? _miniLyric && [role isEqual:@"lyric"] : [_visible containsObject:role];
    [_panels[_mini ? @"mini" : @"player"] setControl:role enabled:_panels[role] != nil &&
      (!_mini || [role isEqual:@"lyric"]) checked:visible];
    if (_window.visible && visible && !child.parentWindow) {
      NSRect frame = child.frame;
      NSPoint offset = _panels[role].offset;
      frame.origin.x = NSMinX(_window.frame) + offset.x;
      frame.origin.y = NSMaxY(_window.frame) - offset.y - frame.size.height;
      if (_mini) frame.origin = NSMakePoint(NSMaxX(_window.frame), NSMaxY(_window.frame) - NSHeight(frame));
      // 部分皮肤把两个窗口指定到相同起点，避免后打开的完全挡住前一个。
      for (NSWindow *other in _window.childWindows) {
        if (NSEqualPoints(NSMakePoint(NSMinX(frame), NSMaxY(frame)),
                          NSMakePoint(NSMinX(other.frame), NSMaxY(other.frame)))) {
          frame.origin.y = NSMinY(other.frame) - frame.size.height;
        }
      }
      NSRect screen = _window.screen.visibleFrame;
      if (!NSIsEmptyRect(screen)) {
        frame.origin.x = MAX(NSMinX(screen), MIN(frame.origin.x, NSMaxX(screen) - frame.size.width));
        frame.origin.y = MAX(NSMinY(screen), MIN(frame.origin.y, NSMaxY(screen) - frame.size.height));
        [child setFrame:frame display:NO];
      }
      [_window addChildWindow:child ordered:NSWindowAbove];
      [child orderFront:nil];
    } else if (!visible && child.parentWindow) {
      [_window removeChildWindow:child];
      [child orderOut:nil];
    }
  }
}

- (void)updatePlayback {
  [_playback update:_panels[_mini ? @"mini" : @"player"]];
}

- (void)refreshControls {
  [_playback setVolume:_volume muted:_muted];
  _playback.mode = _mode;
  [self updatePlayback];
  for (NSString *role in @[@"player", @"mini"]) {
    SkinPanel *panel = _panels[role];
    [panel setControl:@"mute" enabled:YES checked:_muted];
    [panel setControl:@"volume" value:_volume];
    [panel setControl:@"minimode" enabled:_panels[@"mini"] != nil checked:NO];
    [panel setPlaybackMode:_mode];
  }
}

- (void)installPanel {
  SkinPanel *panel = _panels[_mini ? @"mini" : @"player"];
  NSRect old = _window.frame;
  NSSize size = panel.frame.size;
  _window.contentView = nil;
  [_window setFrame:NSMakeRect(old.origin.x, NSMaxY(old) - size.height, size.width, size.height)
            display:NO];
  _window.contentView = panel;
  [_window makeFirstResponder:panel];
  [_window invalidateShadow];
  for (NSWindow *child in _window.childWindows) {
    if ([_windows.allValues containsObject:child]) {
      [_window removeChildWindow:child];
      [child orderOut:nil];
    }
  }
  [self positionWindows];
  [self refreshControls];
  [self updateWindows];
}

- (BOOL)applySkin:(NSString *)name {
  NSURL *url = _builtin;
  if (name.length) {
    if (![name.lastPathComponent isEqual:name] || ![name.pathExtension.lowercaseString isEqual:@"skn"])
      return NO;
    url = [_directory URLByAppendingPathComponent:name];
  }
  if (![NSFileManager.defaultManager isReadableFileAtPath:url.path]) return NO;
  auto panels = [SkinPanel panelsWithPackage:url];
  if (!panels) return NO;
  _panels = panels;
  _selectedName = [name copy];
  NSString *file = name.length ? [name stringByAppendingString:@".xml"] : @"Default.xml";
  _layout = [[AppearanceSettings alloc] initWithFile:[_directory URLByAppendingPathComponent:file]];
  _mini = _mini && panels[@"mini"];
  [_visible removeAllObjects];
  for (NSString *role in _panels) {
    SkinPanel *panel = _panels[role];
    panel.delegate = self;
    panel.menu = [self contextMenu];
    if ([role isEqual:@"playlist"]) {
      (void)[[PlaylistView alloc] initWithPanel:panel playback:_playback
                                  layout:[_directory URLByAppendingPathComponent:file]];
    }
    if ([role isEqual:@"player"] || [role isEqual:@"mini"] || [role isEqual:@"playlist"]) {
      [panel registerForDraggedTypes:@[NSPasteboardTypeFileURL]];
      __weak Playback *weakPlayer = _playback;
      BOOL replace = ![role isEqual:@"playlist"];
      panel.fileDrop = ^BOOL(NSArray<NSURL *> *files) {
        Playback *player = weakPlayer;
        if (!player) return NO;
        return [player importFiles:files list:player.library.index() at:NSNotFound replace:replace];
      };
    }
    if (_windows[role]) {
      [_windows[role] setContentSize:panel.frame.size];
      _windows[role].contentView = panel;
      [_windows[role] invalidateShadow];
      if ([_layout playerValue:visibilityFields()[role] fallback:0]) [_visible addObject:role];
    }
  }
  [_panels[@"lyric"] setControl:@"ontop" enabled:YES
                       checked:_windows[@"lyric"].level == NSFloatingWindowLevel];
  [self installPanel];
  return YES;
}

- (void)warnIfNeeded:(AppearanceSettings *)settings {
  if (!settings.warning || !_window.visible || _window.attachedSheet) return;
  NSAlert *alert = [NSAlert new];
  alert.messageText = settings.warning;
  [alert beginSheetModalForWindow:_window completionHandler:nil];
}

- (void)toggleWindow:(NSString *)role {
  if (!_panels[role]) return;
  if (_mini) {
    if (![role isEqual:@"lyric"]) return;
    _miniLyric = !_miniLyric;
    [self updateWindows];
    [_settings savePlayerValue:_miniLyric field:@"LyricVisible2"];
    [self warnIfNeeded:_settings];
    return;
  }
  BOOL visible = ![_visible containsObject:role];
  if (visible) [_visible addObject:role];
  else [_visible removeObject:role];
  [self updateWindows];
  [_layout savePlayerValue:visible field:visibilityFields()[role]];
  [self warnIfNeeded:_layout];
}

- (void)panel:(SkinPanel *)panel changed:(NSString *)control value:(NSInteger)value final:(BOOL)final {
  if ([control isEqual:@"volume"]) {
    _volume = value;
    [_playback setVolume:_volume muted:_muted];
    if (final) {
      [_settings savePlayerValue:_volume field:@"Volume"];
      [self warnIfNeeded:_settings];
    }
  } else if ([control isEqual:@"progress"]) {
    [_playback seek:value final:final];
  }
}

- (void)panel:(SkinPanel *)panel activate:(NSString *)control {
  if (_windows[control]) {
    [self toggleWindow:control];
  } else if ([control isEqual:@"close"]) {
    for (NSString *role in _windows) {
      if (panel == _panels[role]) [self toggleWindow:role];
    }
  } else if ([control isEqual:@"ontop"]) {
    NSWindow *window = _windows[@"lyric"];
    BOOL top = window.level != NSFloatingWindowLevel;
    window.level = top ? NSFloatingWindowLevel : NSNormalWindowLevel;
    [panel setControl:control enabled:YES checked:top];
  } else if ([control isEqual:@"icon"]) {
    NSRect rect = [panel frameForControl:control];
    [panel.menu popUpMenuPositioningItem:nil atLocation:NSMakePoint(NSMinX(rect), NSMaxY(rect))
                                 inView:panel];
  } else if ([control isEqual:@"exit"]) {
    [NSApp terminate:nil];
  } else if ([control isEqual:@"minimize"]) {
    [_window miniaturize:nil];
  } else if ([control isEqual:@"minimode"] && _panels[@"mini"]) {
    _mini = !_mini;
    [self installPanel];
  } else if ([control isEqual:@"set"]) {
    [NSApp sendAction:NSSelectorFromString(@"showSettings:") to:NSApp.delegate from:panel];
  } else if ([control isEqual:@"mute"]) {
    _muted = !_muted;
    [self refreshControls];
    [_settings savePlayerValue:_muted field:@"Mute"];
    [self warnIfNeeded:_settings];
  } else if ([control isEqual:@"led"]) {
    _playback.elapsed = !_playback.elapsed;
    [_settings savePlayerValue:_playback.elapsed field:@"ShowElapsedTime"];
    [self updatePlayback];
  } else if ([control hasPrefix:@"mode_"]) {
    [self selectMode:(_mode + 1) % 5];
  } else {
    [_playback perform:control];
  }
}

- (void)selectMode:(NSInteger)mode {
  _mode = mode;
  [self refreshControls];
  [_settings savePlayerValue:_mode field:@"PlayMode"];
  [self warnIfNeeded:_settings];
}

- (void)command:(NSMenuItem *)item {
  if ([item.representedObject isKindOfClass:NSNumber.class])
    [self selectMode:[item.representedObject integerValue]];
  else [self panel:(SkinPanel *)_window.contentView activate:item.representedObject];
}

- (BOOL)validateMenuItem:(NSMenuItem *)item {
  if (item.action != @selector(command:)) return YES;
  id role = item.representedObject;
  if ([role isKindOfClass:NSNumber.class]) {
    item.state = [role integerValue] == _mode;
  } else if ([role isEqual:@"mute"]) {
    item.state = _muted;
  } else if ([@[@"open", @"folder", @"add", @"play", @"pause", @"stop", @"prev", @"next"] containsObject:role]) {
    return [_playback canPerform:role];
  } else if ([role isEqual:@"exit"] || [role isEqual:@"set"]) {
    return YES;
  } else if ([role isEqual:@"minimode"]) {
    item.state = _mini;
    return _panels[@"mini"] != nil;
  } else {
    BOOL enabled = _panels[role] != nil && (!_mini || [role isEqual:@"lyric"]);
    item.state = enabled && (_mini ? _miniLyric : [_visible containsObject:role]);
    return enabled;
  }
  return YES;
}

- (void)addCommand:(id)command title:(NSString *)title icon:(unsigned)icon menu:(NSMenu *)menu {
  NSMenuItem *item = [menu addItemWithTitle:title action:@selector(command:) keyEquivalent:@""];
  item.target = self;
  item.representedObject = command;
  item.image = TTMenuIcon(_resources, icon);
}

- (void)addWindowCommands:(NSMenu *)menu {
  [self addCommand:@"playlist" title:@"播放列表" icon:0x7d66 menu:menu];
  [self addCommand:@"equalizer" title:@"均衡器" icon:0x7d65 menu:menu];
  [self addCommand:@"lyric" title:@"歌词" icon:0x7d64 menu:menu];
  [self addCommand:@"minimode" title:@"迷你模式" icon:0x7dd4 menu:menu];
  [menu addItem:NSMenuItem.separatorItem];
}

- (NSMenu *)playbackMenu {
  NSMenu *menu = [[NSMenu alloc] initWithTitle:@"播放"];
  [self addCommand:@"open" title:@"打开文件…" icon:57601 menu:menu];
  [menu itemAtIndex:0].keyEquivalent = @"o";
  [self addCommand:@"folder" title:@"打开文件夹…" icon:0 menu:menu];
  [self addCommand:@"add" title:@"添加文件…" icon:0x7f09 menu:menu];
  [menu addItem:NSMenuItem.separatorItem];
  [self addCommand:@"play" title:@"播放" icon:32000 menu:menu];
  [self addCommand:@"pause" title:@"暂停" icon:32001 menu:menu];
  [self addCommand:@"stop" title:@"停止" icon:32002 menu:menu];
  [self addCommand:@"prev" title:@"上一首" icon:32005 menu:menu];
  [self addCommand:@"next" title:@"下一首" icon:32006 menu:menu];
  [menu addItem:NSMenuItem.separatorItem];
  [self addCommand:@"mute" title:@"静音" icon:32007 menu:menu];
  [menu addItem:NSMenuItem.separatorItem];
  NSArray *titles = @[@"单曲播放", @"单曲循环", @"顺序播放", @"循环播放", @"随机播放"];
  for (unsigned i = 0; i < titles.count; ++i)
    [self addCommand:@(i) title:titles[i] icon:32581+i menu:menu];
  return menu;
}

- (NSMenu *)contextMenu {
  NSMenu *menu = [[NSMenu alloc] initWithTitle:@"千千静听"];
  [menu addItemWithTitle:@"播放" action:nil keyEquivalent:@""].submenu = [self playbackMenu];
  [menu addItemWithTitle:@"皮肤" action:nil keyEquivalent:@""].submenu = [self skinMenu];
  [menu addItem:NSMenuItem.separatorItem];
  [self addWindowCommands:menu];
  [self addCommand:@"set" title:@"设置…" icon:0xe140 menu:menu];
  [self addCommand:@"exit" title:@"退出千千静听" icon:0xe141 menu:menu];
  return menu;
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
