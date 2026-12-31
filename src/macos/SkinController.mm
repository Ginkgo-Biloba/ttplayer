#import "PanelDrag.h"
#import "PlayerMenus.h"
#import "VisualController.h"
#include <algorithm>
#include <vector>
#import "SkinController.h"
#import "Playback.h"
#import "PlaylistView.h"
#import "SkinPanel.h"
#import "AppearanceSettings.h"

static NSDictionary *visibilityFields() {
  return @{@"playlist":@"PlayListVisible", @"lyric":@"LyricVisible", @"equalizer":@"EqualizerVisible"};
}

static NSDictionary<NSString *, NSString *> *layoutFields(BOOL mini) {
  return mini ? @{@"player":@"PlayerWnd2", @"lyric":@"LyricWnd2"} :
    @{@"player":@"PlayerWnd", @"lyric":@"LyricWnd", @"playlist":@"PlayListWnd", @"equalizer":@"EqualizerWnd"};
}

static CGFloat primaryTop() { return NSMaxY(NSScreen.screens.firstObject.frame); }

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
  window.hasShadow = NO;
  window.backgroundColor = NSColor.clearColor;
  window.releasedWhenClosed = NO;
  window.acceptsMouseMovedEvents = YES;
  window.excludedFromWindowsMenu = !main;
  return window;
}

@interface SkinController () <SkinPanelDelegate, NSWindowDelegate>
@end

@implementation SkinController {
  Playback *_playback;
  NSURL *_directory;
  NSURL *_builtin;
  AppearanceSettings *_settings;
  AppearanceSettings *_layout;
  PlayerMenus *_menus;
  NSDictionary<NSString *, NSWindow *> *_windows;
  NSDictionary<NSString *, SkinPanel *> *_panels;
  NSMutableSet<NSString *> *_visible;
  NSInteger _mode;
  BOOL _mini, _miniLyric;
  BOOL _desktopLyrics, _desktopLyricsLocked;
  NSMutableDictionary<NSString *, NSNumber *> *_windowOptions;
  NSMutableDictionary<NSString *, NSValue *> *_frames;
  CGFloat _primaryTop;
  NSDictionary *_scaleSource, *_scaleResult;
  NSInteger _sourcePercent;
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
  _menus = [[PlayerMenus alloc] initWithResources:resources controller:self];
  _builtin = [resources URLByAppendingPathComponent:@"Skin/Default.skn"];
  _settings = settings;
  NSInteger scale = [settings playerValue:@"SkinScale" fallback:100];
  // 旧版允许任意整数。仅将显示比例归到最近档位，布局仍按原始比例换算。
  _skinScalePercent = 100;
  if (scale >= 50 && scale <= 300) {
    for (NSNumber *option in SkinController.skinScaleOptions)
      if (labs(option.integerValue - scale) < labs(_skinScalePercent - scale))
        _skinScalePercent = option.integerValue;
  }
  _volume = std::clamp<NSInteger>([settings playerValue:@"Volume" fallback:100], 0, 100);
  _muted = [settings playerValue:@"Mute" fallback:0] != 0;
  _mode = std::clamp<NSInteger>([settings playerValue:@"PlayMode" fallback:2], 0, 4);
  _mini = [settings playerValue:@"MiniMode" fallback:0] != 0;
  _miniLyric = [settings playerValue:@"LyricVisible2" fallback:0] != 0;
  _desktopLyrics = [settings playerValue:@"DesktopLyrics" fallback:0] != 0;
  _desktopLyricsLocked = [settings playerValue:@"DesktopLyricsLocked" fallback:0] != 0;
  NSDictionary *player = [settings valuesInSection:@"Player"];
  _windowOptions = [@{
    @"AlphaPercent":@(std::clamp<NSInteger>([player[@"AlphaPercent"] integerValue], 0, 90)),
    @"OpaqueWhenActive":@([player[@"OpaqueWhenActive"] boolValue]),
    @"TopMost":@([player[@"TopMost"] boolValue]),
    @"TopMost2":@([(player[@"TopMost2"] ?: @"1") boolValue]),
    @"LyricTopMost":@([player[@"LyricTopMost"] boolValue]),
    @"LyricTopMost2":@([player[@"LyricTopMost2"] boolValue])
  } mutableCopy];
  _playback = playback;
  [_playback configure:data settings:settings];
  _visual = [[VisualController alloc] initWithOwner:self];
  _playback.elapsed = [settings playerValue:@"ShowElapsedTime" fallback:1] != 0;
  __weak SkinController *weakSelf = self;
  _playback.refresh = ^{ [weakSelf updatePlayback]; };
  _visible = [NSMutableSet new];
  _window = createWindow(@"千千静听", YES);
  _window.delegate = self;
  _playback.window = _window;
  _windows = @{@"playlist":createWindow(@"播放列表", NO),
               @"lyric":createWindow(@"歌词", NO),
               @"equalizer":createWindow(@"均衡器", NO)};
  NSNotificationCenter *center = NSNotificationCenter.defaultCenter;
  for (NSWindow *window in [_windows.allValues arrayByAddingObject:_window]) {
    [center addObserver:self selector:@selector(activationChanged:) name:NSWindowDidBecomeKeyNotification object:window];
    [center addObserver:self selector:@selector(activationChanged:) name:NSWindowDidResignKeyNotification object:window];
  }
  [center addObserver:self selector:@selector(activationChanged:) name:NSApplicationDidBecomeActiveNotification object:NSApp];
  [center addObserver:self selector:@selector(activationChanged:) name:NSApplicationDidResignActiveNotification object:NSApp];
  [self applyOpacityForKeyWindow:nil];
  if (![self applySkin:settings.skin] && ![self applySkin:@""]) return nil;
  [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(screensChanged:)
    name:NSApplicationDidChangeScreenParametersNotification object:NSApp];
  return self;
}

- (NSWindow *)windowForRole:(NSString *)role { return _windows[role]; }

- (NSInteger)windowOption:(NSString *)key { return _windowOptions[key].integerValue; }

- (NSString *)activeTopMostKey { return _mini ? @"TopMost2" : @"TopMost"; }

- (NSString *)activeLyricTopMostKey { return _mini ? @"LyricTopMost2" : @"LyricTopMost"; }

- (BOOL)lyricPinned { return [self windowOption:self.activeLyricTopMostKey]; }
- (BOOL)desktopLyricsMode { return _desktopLyrics; }
- (BOOL)desktopLyricsLocked { return _desktopLyricsLocked; }

- (void)setSettingsWindow:(NSWindow *)window {
  _settingsWindow = window;
  window.level = _window.level;
}

- (void)applyWindowLevels {
  BOOL top = [self windowOption:self.activeTopMostKey];
  NSWindowLevel level = top ? NSFloatingWindowLevel : NSNormalWindowLevel;
  NSWindow *lyric = _windows[@"lyric"];
  NSMutableArray *targets = [_windows.allValues mutableCopy];
  [targets addObject:_window];
  if (_settingsWindow) [targets addObject:_settingsWindow];
  // 按原先从后到前的顺序换层，隐藏窗口也同步层级，不主动显示或激活。
  for (NSWindow *window in NSApp.orderedWindows) {
    if (![targets containsObject:window]) continue;
    [targets removeObject:window];
    [targets insertObject:window atIndex:0];
  }
  for (NSWindow *window in targets) {
    NSWindowLevel wanted = window == lyric && self.lyricPinned ? NSFloatingWindowLevel : level;
    if (window.level != wanted) window.level = wanted;
  }
  // 钉子表示歌词自己的选择。主窗带着歌词一起置顶时不改写这个选择。
  [_panels[@"lyric"] setControl:@"ontop" enabled:YES checked:[self windowOption:@"LyricTopMost"]];
}

- (void)applyOpacityForKeyWindow:(NSWindow *)key {
  BOOL active = key && (key == _window || [_windows.allValues containsObject:key]);
  CGFloat alpha = active && [self windowOption:@"OpaqueWhenActive"]
    ? 1 : (100 - [self windowOption:@"AlphaPercent"]) / 100.;
  _window.alphaValue = alpha;
  for (NSWindow *child in _windows.allValues) child.alphaValue = alpha;
}

- (void)activationChanged:(NSNotification *)note {
  if ([note.name isEqual:NSApplicationDidBecomeActiveNotification]) [self raiseVisibleWindows];
  if (![self windowOption:@"OpaqueWhenActive"] || ![self windowOption:@"AlphaPercent"]) return;
  if ([note.name isEqual:NSWindowDidBecomeKeyNotification]) [self applyOpacityForKeyWindow:note.object];
  else if ([note.name isEqual:NSApplicationDidBecomeActiveNotification]) [self applyOpacityForKeyWindow:NSApp.keyWindow];
  else [self applyOpacityForKeyWindow:nil];
}

- (void)setWindowOption:(NSString *)key value:(NSInteger)value {
  if (!_windowOptions[key]) return;
  BOOL alpha = [key isEqual:@"AlphaPercent"];
  value = alpha ? std::clamp<NSInteger>(value, 0, 90) : value != 0;
  if (value == [self windowOption:key]) return;
  if ([_settings savePlayerValues:@{key:@(value)}]) {
    _windowOptions[key] = @(value);
    if (alpha || [key isEqual:@"OpaqueWhenActive"]) {
      [self applyOpacityForKeyWindow:NSApp.isActive ? NSApp.keyWindow : nil];
    } else {
      [self applyWindowLevels];
      if (_window.miniaturized) [self updateWindows];
    }
  } else [self warnIfNeeded:_settings];
}

- (void)show {
  [_window makeKeyAndOrderFront:nil];
  [self updateWindows];
}

- (void)captureFrames {
  NSDictionary *fields = layoutFields(_mini);
  _frames[fields[@"player"]] = [NSValue valueWithRect:_window.frame];
  for (NSString *role in self.panelRoles)
    if (_panels[role]) _frames[fields[role]] = [NSValue valueWithRect:_windows[role].frame];
}

- (NSMutableDictionary *)layoutValues {
  [self captureFrames];
  CGFloat top = _primaryTop;
  NSMutableDictionary *values = [@{@"LayoutScale":@(_skinScalePercent)} mutableCopy];
  for (BOOL mini : {NO, YES}) {
    for (NSString *key in layoutFields(mini).allValues)
      values[key] = panelLayout::encode(_frames[key].rectValue, top);
  }
  for (NSString *role in visibilityFields()) values[visibilityFields()[role]] = @([_visible containsObject:role]);
  return values;
}

- (void)finishPanelDrag {
  NSMutableDictionary *values = [self layoutValues];
  if (![_layout savePlayerValues:values]) [self warnIfNeeded:_layout];
  // 启动回退只更新实际使用的内置皮肤，不把外置皮肤的全局坐标覆盖掉。
  if ([_settings.skin isEqual:_selectedName]) {
    values[@"MiniMode"] = @(_mini);
  } else {
    values = [NSMutableDictionary new];
  }
  values[@"SkinScale"] = @(_skinScalePercent);
  if (![_settings savePlayerValues:values]) [self warnIfNeeded:_settings];
}

- (BOOL)saveSession {
  NSMutableDictionary *layout = [self layoutValues];
  BOOL saved = [_layout savePlayerValues:layout];
  NSMutableDictionary *values = [@{@"Volume":@(_volume), @"Mute":@(_muted),
    @"LyricVisible2":@(_miniLyric), @"SkinScale":@(_skinScalePercent)} mutableCopy];
  if ([_settings.skin isEqual:_selectedName]) {
    [values addEntriesFromDictionary:layout];
    values[@"MiniMode"] = @(_mini);
  }
  return [_playback saveSession:values] && saved;
}

- (NSArray<NSString *> *)panelRoles {
  return _mini ? @[@"lyric"] : @[@"lyric", @"playlist", @"equalizer"];
}

- (PanelDrag *)beginDrag:(SkinPanel *)panel at:(NSPoint)point edges:(unsigned)edges {
  NSMutableArray *windows = [NSMutableArray arrayWithObject:_window];
  for (NSString *role in self.panelRoles)
    if (_panels[role]) [windows addObject:_windows[role]];
  NSInteger option = _settings.snapOption;
  return [[PanelDrag alloc] initWithSource:panel.window anchor:point windows:windows
                                 distance:(option & 0x10000) ? option & 0xffff : 0
                                    edges:edges minimum:panel.scaledMinimumSize];
}

- (void)scaleLayoutsFrom:(NSInteger)percent {
  CGFloat ratio = CGFloat(_skinScalePercent) / percent;
  for (SkinPanel *panel in _panels.allValues) panel.skinScale = _skinScalePercent / 100.;
  if (percent == _skinScalePercent) return;
  for (BOOL mini : {NO, YES}) {
    NSDictionary *fields = layoutFields(mini);
    NSMutableArray<NSString *> *keys = [NSMutableArray new];
    std::vector<NSRect> rects;
    std::vector<NSSize> sizes;
    for (NSString *role in @[@"player", @"lyric", @"playlist", @"equalizer"]) {
      NSString *key = fields[role];
      if (!key || !_frames[key]) continue;
      SkinPanel *panel = _panels[mini ? ([role isEqual:@"player"] ? @"mini" : @"miniLyric") : role];
      if (!panel) continue;
      NSRect rect = _frames[key].rectValue;
      NSSize size = panel.scaledPanelSize, minimum = panel.scaledMinimumSize;
      if (minimum.width) {
        size.width = MAX(minimum.width, round(NSWidth(rect) * ratio));
        if (!mini) size.height = MAX(minimum.height, round(NSHeight(rect) * ratio));
      }
      [keys addObject:key];
      rects.push_back(rect);
      sizes.push_back(size);
    }
    panelLayout::rescale(rects, sizes, ratio);
    for (size_t i = 0; i < rects.size(); ++i) _frames[keys[i]] = [NSValue valueWithRect:rects[i]];
  }
}

+ (NSArray<NSNumber *> *)skinScaleOptions {
  return @[@100, @125, @150, @175, @200, @250];
}

- (void)setSkinScalePercent:(NSInteger)percent {
  if (percent == _skinScalePercent || ![SkinController.skinScaleOptions containsObject:@(percent)]) return;
  [self captureFrames];
  // 连续试调从同一份布局计算，避免反复舍入改变用户拉伸过的宽高。
  if (![_scaleResult isEqual:_frames]) {
    _scaleSource = _frames.copy;
    _sourcePercent = _skinScalePercent;
  }
  _frames = _scaleSource.mutableCopy;
  _skinScalePercent = percent;
  [self scaleLayoutsFrom:_sourcePercent];
  [self recoverLayouts];
  [self positionWindows];
  [self finishPanelDrag];
  _scaleResult = _frames.copy;
}

- (void)recoverLayouts {
  std::vector<NSRect> areas;
  for (NSScreen *screen in NSScreen.screens)
    if (!NSIsEmptyRect(screen.visibleFrame)) areas.push_back(screen.visibleFrame);
  NSInteger option = _settings.snapOption;
  // 普通与迷你共用 AppKit 窗口，分别恢复两份布局。
  for (BOOL mini : {NO, YES}) {
    SkinPanel *main = _panels[mini ? @"mini" : @"player"];
    if (!main) continue;
    NSDictionary *fields = layoutFields(mini);
    NSMutableArray<NSString *> *keys = [NSMutableArray new];
    std::vector<NSRect> rects;
    for (NSString *role in @[@"player", @"lyric", @"playlist", @"equalizer"]) {
      BOOL player = [role isEqual:@"player"];
      SkinPanel *panel = player ? main : _panels[mini && [role isEqual:@"lyric"] ? @"miniLyric" : role];
      NSString *key = fields[role];
      if (!key || !panel) continue;
      NSRect saved = _frames[key].rectValue;
      NSSize size = panel.scaledPanelSize;
      NSPoint topLeft;
      if (!NSIsEmptyRect(saved)) {
        topLeft = NSMakePoint(NSMinX(saved), NSMaxY(saved));
      } else if (player) {
        NSRect base = mini ? _frames[@"PlayerWnd"].rectValue : _window.frame;
        topLeft = NSMakePoint(NSMinX(base), NSMaxY(base));
      } else {
        NSRect base = rects.front();
        NSPoint offset = mini ? NSMakePoint(NSWidth(base), 0) :
          NSMakePoint(round(panel.offset.x * panel.skinScale), round(panel.offset.y * panel.skinScale));
        topLeft = NSMakePoint(NSMinX(base) + offset.x, NSMaxY(base) - offset.y);
        for (NSRect other : rects)
          if (topLeft.x == NSMinX(other) && topLeft.y == NSMaxY(other)) topLeft.y = NSMinY(other);
      }
      NSSize minimum = panel.scaledMinimumSize;
      if (minimum.width > 0) {
        if (!NSIsEmptyRect(saved)) size = saved.size;
        if (mini) size.height = minimum.height;
        NSRect proposed = NSMakeRect(topLeft.x, topLeft.y - size.height, size.width, size.height);
        size = panelLayout::restoredSize(proposed, minimum, areas);
      }
      rects.push_back(NSMakeRect(round(topLeft.x), round(topLeft.y) - size.height, size.width, size.height));
      [keys addObject:key];
    }
    panelLayout::recover(rects, areas, (option & 0x10000) ? option & 0xffff : 0);
    for (size_t i = 0; i < rects.size(); ++i) _frames[keys[i]] = [NSValue valueWithRect:rects[i]];
  }
}

- (void)positionWindows {
  NSDictionary *fields = layoutFields(_mini);
  [_window setFrame:_frames[fields[@"player"]].rectValue display:NO];
  for (NSString *role in self.panelRoles) {
    if (!_panels[role]) continue;
    NSWindow *window = _windows[role];
    SkinPanel *panel = _panels[_mini ? @"miniLyric" : role];
    BOOL switching = window.contentView != panel;
    if (switching) window.contentView = nil;
    NSRect target = _frames[fields[role]].rectValue;
    BOOL sameSize = NSEqualSizes(panel.frame.size, target.size);
    [window setFrame:target display:NO];
    if (switching) window.contentView = panel;
    // 窗口已占满屏幕时，比例变了但外框可能不变，AppKit 不会触发尺寸回调。
    if (sameSize && panel.minimumPanelSize.width) [panel setFrameSize:target.size];
  }
}

- (void)screensChanged:(NSNotification *)note {
  if (!NSScreen.screens.count) return;
  // 系统可能已经逐窗搬动过。按主屏左上角还原最近一次完整布局。
  CGFloat top = primaryTop();
  if (top != _primaryTop) {
    for (NSString *key in _frames.allKeys)
      _frames[key] = [NSValue valueWithRect:NSOffsetRect(_frames[key].rectValue, 0, top - _primaryTop)];
    _primaryTop = top;
  }
  [self recoverLayouts];
  [self positionWindows];
}

- (void)raiseVisibleWindows {
  // 仅在应用重新激活时整组前置。按原顺序从后往前移动，不抢被点击窗口的键盘焦点。
  if (NSApp.modalWindow) return;
  NSArray *panels = _windows.allValues;
  NSWindow *settings = self.settingsWindow;
  NSWindow *key = NSApp.keyWindow;
  if (key && key != _window && key != settings && ![panels containsObject:key]) return;
  for (NSWindow *window in NSApp.orderedWindows.reverseObjectEnumerator) {
    if (window != _window && window != settings && ![panels containsObject:window]) continue;
    if (window.visible && !window.miniaturized) [window orderFront:nil];
  }
}

- (void)panelMouseDown:(SkinPanel *)panel {
  if (panel.window != _window || !_window.visible || _window.miniaturized) return;
  // 前后顺序与几何吸附独立。先把面板按主面板的原有规则排列，
  // 再把设置窗口放到所有同层面板下面，避免拖动主面板后面板被设置窗口盖住。
  NSWindow *settings = self.settingsWindow;
  NSWindow *bottomPanel = nil;
  [_window orderFront:nil];
  for (NSString *role in self.panelRoles) {
    NSWindow *child = _windows[role];
    if (!child.visible || child.miniaturized) continue;
    if (child.level == _window.level) {
      [child orderWindow:NSWindowBelow relativeTo:_window.windowNumber];
      if (!bottomPanel) bottomPanel = child;
    } else {
      [child orderFront:nil];
    }
  }
  if (settings.visible && !settings.miniaturized && bottomPanel &&
      settings.level == _window.level)
    [settings orderWindow:NSWindowBelow relativeTo:bottomPanel.windowNumber];
}

- (void)hidePanels {
  for (NSWindow *child in _windows.allValues) [child orderOut:nil];
}

- (void)windowWillMiniaturize:(NSNotification *)note {
  for (NSString *role in _windows) {
    if ([role isEqual:@"lyric"] && self.lyricPinned) continue;
    [_windows[role] orderOut:nil];
  }
}
- (void)windowDidDeminiaturize:(NSNotification *)note { [self updateWindows]; }
- (void)windowWillClose:(NSNotification *)note { [self hidePanels]; }

- (BOOL)wantsWindow:(NSString *)role {
  // 桌面歌词独立于皮肤窗口，锁定和鼠标穿透只属于桌面歌词。
  if ([role isEqual:@"lyric"] && _desktopLyrics) return NO;
  return _mini ? _miniLyric && [role isEqual:@"lyric"] : [_visible containsObject:role];
}

- (void)updateWindows {
  for (NSString *role in @[@"equalizer", @"playlist", @"lyric"]) {
    NSWindow *child = _windows[role];
    BOOL visible = [self wantsWindow:role];
    [_panels[_mini ? @"mini" : @"player"] setControl:role enabled:_panels[role] != nil &&
      (!_mini || [role isEqual:@"lyric"]) checked:visible];
    BOOL canShow = _window.miniaturized
      ? (self.lyricPinned && [role isEqual:@"lyric"])
      : _window.visible;
    if (visible && _panels[role] && canShow) {
      if (!child.visible) [child orderFront:nil];
    } else if (child.visible) [child orderOut:nil];
  }
}

- (void)updatePlayback {
  [_visual refresh];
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
  SkinPanel *equalizer = _panels[@"equalizer"];
  if (equalizer) {
    BOOL enabled = _playback.equalizerEnabled;
    [equalizer setControl:@"enabled" enabled:YES checked:enabled];
    [equalizer setControl:@"profile" enabled:YES checked:NO];
    [equalizer setControl:@"reset" enabled:YES checked:NO];
    [equalizer setControl:@"preamp" enabled:enabled checked:NO];
    [equalizer setControl:@"balance" enabled:YES checked:NO];
    [equalizer setControl:@"surround" enabled:YES
                  checked:_playback.equalizerSurround != 0];
    for (NSInteger i = 0; i < 10; ++i)
      [equalizer setControl:[NSString stringWithFormat:@"eqfactor%ld", i]
                    enabled:enabled checked:NO];
    [equalizer setControl:@"preamp" value:_playback.equalizerPreamp + 12];
    [equalizer setControl:@"balance" value:_playback.equalizerBalance + 10];
    [equalizer setControl:@"surround" value:_playback.equalizerSurround];
    for (NSInteger i = 0; i < 10; ++i)
      [equalizer setControl:[NSString stringWithFormat:@"eqfactor%ld", i]
                      value:[_playback equalizerBand:i] + 12];
  }
}

- (void)installPanel {
  SkinPanel *panel = _panels[_mini ? @"mini" : @"player"];
  NSRect old = _window.frame;
  NSSize size = panel.scaledPanelSize;
  _window.contentView = nil;
  [_window setFrame:NSMakeRect(old.origin.x, NSMaxY(old) - size.height, size.width, size.height)
            display:NO];
  _window.contentView = panel;
  [_visual attach:panel layout:_layout style:_panels[@"player"].visualStyle];
  [_window makeFirstResponder:panel];
  [_window invalidateShadow];
  if (!_frames[@"PlayerWnd"] && !_window.visible) [_window center];
  [self recoverLayouts];
  [self positionWindows];
  [self applyWindowLevels];
  [self refreshControls];
  [self updateWindows];
}

- (Playback *)playback { return _playback; }

- (PlaylistView *)playlistView {
  for (NSView *view in _panels[@"playlist"].subviews)
    if ([view isKindOfClass:PlaylistView.class]) return (PlaylistView *)view;
  return nil;
}

- (NSDictionary *)loadSkin:(NSString *)name {
  NSURL *url = _builtin;
  if (name.length) {
    if (![name.lastPathComponent isEqual:name] || ![name.pathExtension.lowercaseString isEqual:@"skn"])
      return nil;
    url = [_directory URLByAppendingPathComponent:name];
  }
  if (![NSFileManager.defaultManager isReadableFileAtPath:url.path]) return nil;
  return [SkinPanel panelsWithPackage:url];
}

- (SkinPanel *)previewSkin:(NSString *)name {
  return [self loadSkin:name][@"player"];
}

- (BOOL)applySkin:(NSString *)name {
  if (name.length && (![name.lastPathComponent isEqual:name] || ![name.pathExtension.lowercaseString isEqual:@"skn"]))
    return NO;
  NSString *file = name.length ? [name stringByAppendingString:@".xml"] : @"Default.xml";
  AppearanceSettings *layout = [[AppearanceSettings alloc] initWithFile:[_directory URLByAppendingPathComponent:file]];
  NSDictionary *profile = [layout valuesInSection:@"Player"];
  NSDictionary *global = !_panels && [name isEqual:_settings.skin] ? [_settings valuesInSection:@"Player"] : nil;
  NSMutableDictionary *frames = [NSMutableDictionary new];
  CGFloat top = primaryTop();
  for (BOOL mini : {NO, YES}) {
    NSDictionary *fields = layoutFields(mini);
    for (NSString *role in fields) {
      NSString *key = fields[role];
      NSRect rect = panelLayout::decode(global[key], top);
      if (NSIsEmptyRect(rect)) rect = panelLayout::decode(profile[key], top);
      if (NSIsEmptyRect(rect)) continue;
      frames[key] = [NSValue valueWithRect:rect];
    }
  }
  auto panels = [self loadSkin:name];
  if (!panels) return NO;
  if (_panels && ![_layout savePlayerValues:[self layoutValues]]) [self warnIfNeeded:_layout];
  _primaryTop = top;
  _frames = frames;
  _panels = panels;
  _scaleSource = _scaleResult = nil;
  NSInteger savedScale = [(global[@"LayoutScale"] ?: profile[@"LayoutScale"]) integerValue];
  [self scaleLayoutsFrom:savedScale >= 50 && savedScale <= 300 ? savedScale : 100];
  _selectedName = [name copy];
  _layout = layout;
  _mini = _mini && panels[@"mini"];
  [_visible removeAllObjects];
  NSMenu *context = [self popupForResource:138];
  for (NSString *role in _panels) {
    SkinPanel *panel = _panels[role];
    panel.delegate = self;
    if ([role isEqual:@"equalizer"])
      panel.menu = [self popupForResource:144];
    else if ([role isEqual:@"lyric"])
      panel.menu = [self popupForResource:143];
    else
      panel.menu = context;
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
      _windows[role].contentView = nil;
      [_windows[role] setContentSize:panel.scaledPanelSize];
      _windows[role].contentView = panel;
      [_windows[role] invalidateShadow];
      NSString *key = visibilityFields()[role];
      if ([(profile[key] ?: global[key]) boolValue]) [_visible addObject:role];
    }
  }
  [self installPanel];
  return YES;
}

- (void)warnIfNeeded:(AppearanceSettings *)settings {
  if (!settings.warning || !_window.visible || _window.attachedSheet) return;
  NSAlert *alert = [NSAlert new];
  alert.messageText = settings.warning;
  [alert beginSheetModalForWindow:_window completionHandler:nil];
}

- (void)setWindow:(NSString *)role visible:(BOOL)visible {
  if (!_panels[role]) return;
  if (_mini) {
    if (![role isEqual:@"lyric"]) return;
    _miniLyric = visible;
    [self updateWindows];
    [_settings savePlayerValue:_miniLyric field:@"LyricVisible2"];
    [self warnIfNeeded:_settings];
    return;
  }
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
  } else if ([control isEqual:@"preamp"] || [control isEqual:@"balance"] ||
             [control isEqual:@"surround"] || [control hasPrefix:@"eqfactor"]) {
    [_playback changeEqualizerControl:control value:value final:final];
    [self refreshControls];
  }
}

- (void)panel:(SkinPanel *)panel activate:(NSString *)control {
  if ([control isEqual:@"visual"]) return [_visual cycle];
  if (_windows[control]) {
    if ([control isEqual:@"lyric"] && _desktopLyrics) return [self toggleDesktopLyrics];
    [self setWindow:control visible:![self wantsWindow:control]];
  } else if ([control isEqual:@"close"]) {
    for (NSString *role in _windows) {
      if (panel == _panels[role]) return [self setWindow:role visible:NO];
    }
  } else if ([control isEqual:@"ontop"]) {
    if (panel == _panels[_mini ? @"miniLyric" : @"lyric"])
      [self setWindowOption:self.activeLyricTopMostKey value:!self.lyricPinned];
  } else if ([control isEqual:@"icon"] || [control hasPrefix:@"mode_"]) {
    NSMenu *menu = [control isEqual:@"icon"] ? panel.menu : [self popupForResource:150];
    NSRect rect = [panel frameForControl:control];
    [menu popUpMenuPositioningItem:nil atLocation:NSMakePoint(NSMinX(rect), NSMaxY(rect))
                           inView:panel];
  } else if ([control isEqual:@"exit"]) {
    [NSApp terminate:nil];
  } else if ([control isEqual:@"minimize"]) {
    [_window miniaturize:nil];
  } else if ([control isEqual:@"minimode"] && _panels[@"mini"]) {
    [self captureFrames];
    _mini = !_mini;
    [self installPanel];
    [self finishPanelDrag];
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
  } else if ([control isEqual:@"desklrc"]) {
    [self toggleDesktopLyrics];
  } else if ([control isEqual:@"enabled"]) {
    [_playback setEqualizerEnabled:!_playback.equalizerEnabled];
    [self refreshControls];
  } else if ([control isEqual:@"profile"]) {
    NSMenu *menu = [self popupForResource:144];
    NSRect rect = [panel frameForControl:control];
    [menu popUpMenuPositioningItem:nil atLocation:NSMakePoint(NSMinX(rect), NSMaxY(rect))
                           inView:panel];
  } else if ([control isEqual:@"reset"]) {
    [_playback resetEqualizer];
    [self refreshControls];
  } else {
    [_playback perform:control];
  }
}

- (BOOL)equalizerEnabled { return _playback.equalizerEnabled; }
- (NSInteger)equalizerProfile { return _playback.equalizerProfile; }
- (void)toggleEqualizer { [_playback setEqualizerEnabled:!_playback.equalizerEnabled]; [self refreshControls]; }
- (void)selectEqualizerProfile:(NSInteger)profile {
  [_playback selectEqualizerProfile:profile];
  [self refreshControls];
}
- (void)selectEqualizerCustom { [_playback selectEqualizerCustom]; [self refreshControls]; }
- (void)resetEqualizer { [_playback resetEqualizer]; [self refreshControls]; }
- (void)toggleEqualizerSurround { [_playback toggleEqualizerSurround]; [self refreshControls]; }

- (void)toggleDesktopLyrics {
  BOOL desktop = !_desktopLyrics;
  if (![_settings savePlayerValues:@{@"DesktopLyrics":@(desktop)}])
    return [self warnIfNeeded:_settings];
  _desktopLyrics = desktop;
  if (desktop) [self updateWindows];
  else [self setWindow:@"lyric" visible:YES];
}

- (void)toggleDesktopLyricsLock {
  if (!_desktopLyrics) return;
  BOOL locked = !_desktopLyricsLocked;
  if (![_settings savePlayerValues:@{@"DesktopLyricsLocked":@(locked)}])
    return [self warnIfNeeded:_settings];
  _desktopLyricsLocked = locked;
}

- (void)selectMode:(NSInteger)mode {
  _mode = mode;
  [self refreshControls];
  [_settings savePlayerValue:_mode field:@"PlayMode"];
  [self warnIfNeeded:_settings];
}

- (void)changeVolumeBy:(NSInteger)change {
  _volume = std::clamp<NSInteger>(_volume + change, 0, 100);
  [self refreshControls];
  [_settings savePlayerValue:_volume field:@"Volume"];
  [self warnIfNeeded:_settings];
}

- (void)command:(NSMenuItem *)item {
  if ([item.representedObject isKindOfClass:NSNumber.class])
    [self selectMode:[item.representedObject integerValue]];
  else [self panel:(SkinPanel *)_window.contentView activate:item.representedObject];
}

- (BOOL)validateMenuItem:(NSMenuItem *)item {
  if (item.action != @selector(command:)) return YES;
  return [self validatePlayerCommand:item];
}

- (BOOL)validatePlayerCommand:(NSMenuItem *)item {
  id role = item.representedObject;
  if ([role isKindOfClass:NSNumber.class]) {
    [_menus setItem:item checked:[role integerValue] == _mode];
  } else if ([role isEqual:@"mute"]) {
    [_menus setItem:item checked:_muted];
  } else if ([@[@"open", @"folder", @"add", @"play", @"pause", @"stop", @"prev", @"next"] containsObject:role]) {
    return [_playback canPerform:role];
  } else if ([role isEqual:@"exit"] || [role isEqual:@"set"]) {
    return YES;
  } else if ([role isEqual:@"minimode"]) {
    [_menus setItem:item checked:_mini];
    return _panels[@"mini"] != nil;
  } else {
    BOOL enabled = _panels[role] != nil && (!_mini || [role isEqual:@"lyric"]);
    [_menus setItem:item checked:enabled && [self wantsWindow:role]];
    return enabled;
  }
  return YES;
}

- (void)addCommand:(id)command title:(NSString *)title icon:(unsigned)icon menu:(NSMenu *)menu {
  NSMenuItem *item = [menu addItemWithTitle:title action:@selector(command:) keyEquivalent:@""];
  item.target = self;
  item.representedObject = command;
  item.tag = icon;
  [_menus decorate:item];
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
  [PlayerMenus alignMenu:menu];
  return menu;
}

- (NSMenu *)popupForResource:(NSInteger)resource {
  return [_menus menu:resource];
}

- (BOOL)selectSkin:(NSString *)name {
  if (![self applySkin:name]) return NO;
  NSMutableDictionary *values = [self layoutValues];
  values[@"MiniMode"] = @(_mini);
  [_settings saveSkin:name playerValues:values];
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
