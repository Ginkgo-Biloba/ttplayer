#import "PlayerMenus.h"
#import "SkinController.h"
#import "SkinPanel.h"
#import "Playback.h"
#import "PlaylistView.h"
#import "AppearanceSettings.h"
#include <algorithm>

namespace {
// 和 Sonic 的 0045FAD8 一样，父项和窗口开关复用原命令的图标。
NSInteger imageCommand(NSInteger command) {
  switch (command) {
    case 32900: case 32509: case 32751: case 31000: case 32838: return 32803;
    case 32820: case 32561: return 57634;
    case 32560: return 57635;
    case 32562: return 57637;
    case 32531: return 32530;
    case 141: case 32501: return 32000;
    case 32502: return 32103;
    case 32101: case 32300: case 32301: return 144;
    case 32100: return 143;
    case 32102: return 151;
    case 32569: return 57636;
    default: return command;
  }
}

// AppKit 悬停时会给状态标记着色。彩色位图放在普通图片列，选中底框也画在同一张图中。
NSImage *stateIcon(NSImage *source, BOOL checked) {
  NSSize size = NSMakeSize(18, 18);
  NSImage *image = [NSImage imageWithSize:size flipped:NO drawingHandler:^BOOL(NSRect rect) {
    if (checked) {
      [[NSColor.controlAccentColor colorWithAlphaComponent:.28] setFill];
      NSRectFill(rect);
      [NSColor.controlAccentColor setFill];
      NSFrameRectWithWidth(rect, 1);
    }
    [source drawInRect:NSInsetRect(rect, 1, 1)];
    return YES;
  }];
  [image setTemplate:NO];
  return image;
}

NSString *roleFor(NSInteger command) {
  switch (command) {
    case 32000: return @"play";
    case 32001: return @"pause";
    case 32002: return @"stop";
    case 32003: return @"back5";
    case 32004: return @"forward5";
    case 32005: return @"prev";
    case 32006: return @"next";
    case 32007: return @"mute";
    case 57601: return @"open";
    case 57602: return @"closeFile";
    case 32100: return @"lyric";
    case 32101: return @"equalizer";
    case 32102: return @"playlist";
    case 32212: return @"minimode";
    case 32213: return @"minimize";
    case 57664: return @"set";
    case 57665: return @"exit";
    default: return nil;
  }
}

NSInteger settingsPage(NSInteger command) {
  switch (command) {
    case 31000: return 12;
    case 32509: return 5;
    case 32803: return 7;
    case 32900: return 4;
    default: return 0;
  }
}
}

// 短列表用系统菜单。长列表在单个菜单项里滚动，保留原顺序和每首歌的稳定身份。
@interface SongRows : NSView
@property NSArray<NSMenuItem *> *songs;
@property NSInteger hover;
@end

static constexpr NSInteger songHeight = 23;

@implementation SongRows
- (BOOL)isFlipped { return YES; }

- (NSInteger)rowAt:(NSEvent *)event {
  NSPoint point = [self convertPoint:event.locationInWindow fromView:nil];
  return NSPointInRect(point, self.visibleRect) ? NSInteger(point.y / songHeight) : -1;
}

- (void)mouseMoved:(NSEvent *)event {
  NSInteger row = [self rowAt:event];
  if (_hover != row) {
    _hover = row;
    self.needsDisplay = YES;
  }
}

- (void)mouseEntered:(NSEvent *)event { [self mouseMoved:event]; }
- (void)mouseExited:(NSEvent *)event { _hover = -1; self.needsDisplay = YES; }

- (void)mouseUp:(NSEvent *)event {
  NSInteger row = [self rowAt:event];
  if (row < 0 || row >= NSInteger(_songs.count)) return;
  NSMenuItem *item = _songs[row];
  [self.enclosingScrollView.enclosingMenuItem.menu cancelTracking];
  [NSApp sendAction:item.action to:item.target from:item];
}

- (void)drawRect:(NSRect)dirty {
  NSFont *font = [NSFont menuFontOfSize:0];
  NSMutableParagraphStyle *style = [NSMutableParagraphStyle new];
  style.lineBreakMode = NSLineBreakByTruncatingTail;
  NSInteger end = MIN(NSInteger(_songs.count), NSInteger(ceil(NSMaxY(dirty) / songHeight)));
  for (NSInteger i = MAX(0, NSInteger(NSMinY(dirty) / songHeight)); i < end; ++i) {
    NSMenuItem *item = _songs[i];
    NSRect line = NSMakeRect(0, i * songHeight, NSWidth(self.bounds), songHeight);
    if (_hover == i) {
      [NSColor.selectedContentBackgroundColor setFill];
      NSRectFill(line);
    }
    NSDictionary *attrs = @{NSFontAttributeName:font, NSParagraphStyleAttributeName:style,
      NSForegroundColorAttributeName:_hover == i ? NSColor.selectedMenuItemTextColor : NSColor.labelColor};
    if (item.state) [@"✓" drawAtPoint:NSMakePoint(6, NSMinY(line) + 3) withAttributes:attrs];
    [item.title drawInRect:NSMakeRect(24, NSMinY(line) + 3, NSWidth(line) - 42, songHeight - 3)
             withAttributes:attrs];
  }
}
@end

static void addSongs(NSMenu *menu, NSArray<NSMenuItem *> *songs, NSInteger current) {
  NSScreen *screen = NSScreen.mainScreen;
  for (NSScreen *candidate in NSScreen.screens)
    if (NSPointInRect(NSEvent.mouseLocation, candidate.frame)) screen = candidate;
  NSInteger capacity = std::clamp<NSInteger>((NSHeight(screen.visibleFrame) - 80) / songHeight, 3, 21);
  if (capacity % 2 == 0) --capacity;
  if (NSInteger(songs.count) <= capacity) {
    for (NSMenuItem *song in songs) [menu addItem:song];
    return;
  }
  NSScrollView *scroll = [[NSScrollView alloc] initWithFrame:
    NSMakeRect(0, 0, MIN(420, NSWidth(screen.visibleFrame) * .55), capacity * songHeight)];
  scroll.drawsBackground = NO;
  scroll.hasVerticalScroller = YES;
  scroll.automaticallyAdjustsContentInsets = NO;
  SongRows *rows = [[SongRows alloc] initWithFrame:
    NSMakeRect(0, 0, scroll.contentSize.width, songs.count * songHeight)];
  rows.autoresizingMask = NSViewWidthSizable;
  rows.songs = songs;
  rows.hover = -1;
  [rows addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect
    options:NSTrackingActiveAlways | NSTrackingInVisibleRect | NSTrackingMouseEnteredAndExited |
      NSTrackingMouseMoved | NSTrackingEnabledDuringMouseDrag owner:rows userInfo:nil]];
  scroll.documentView = rows;
  NSInteger top = std::clamp<NSInteger>(current - capacity / 2, 0, songs.count - capacity);
  [scroll.contentView scrollToPoint:NSMakePoint(0, top * songHeight)];
  [scroll reflectScrolledClipView:scroll.contentView];
  menu.autoenablesItems = NO;
  menu.showsStateColumn = NO;
  [menu addItemWithTitle:@"播放曲目" action:nil keyEquivalent:@""].view = scroll;
}

@implementation PlayerMenus {
  __weak SkinController *_owner;
  NSDictionary *_menus;
  NSMutableDictionary<NSNumber *, NSArray<NSImage *> *> *_icons;
  NSURL *_resources;
  NSImage *_blank;
}

- (instancetype)initWithResources:(NSURL *)resources controller:(SkinController *)controller {
  if (!(self = [super init])) return nil;
  _owner = controller;
  _resources = resources;
  _icons = [NSMutableDictionary new];
  _blank = [NSImage imageWithSize:NSMakeSize(18, 18) flipped:NO drawingHandler:^BOOL(NSRect) { return YES; }];
  NSData *data = [NSData dataWithContentsOfURL:[resources URLByAppendingPathComponent:@"Menus/Player.json"]];
  if (data) _menus = [NSJSONSerialization JSONObjectWithData:data options:0 error:nil];
  return self;
}

- (void)decorate:(NSMenuItem *)item {
  NSInteger key = imageCommand(item.tag);
  if (key <= 0) {
    item.image = _blank;
    return;
  }
  NSArray *pair = _icons[@(key)];
  if (!pair) {
    NSImage *icon = TTMenuIcon(_resources, unsigned(key));
    pair = icon ? @[stateIcon(icon, NO), stateIcon(icon, YES)] : @[];
    _icons[@(key)] = pair;
  }
  item.image = pair.count ? pair[item.state == NSControlStateValueOn] : _blank;
  if (pair.count) item.onStateImage = _blank;
}

- (void)setItem:(NSMenuItem *)item checked:(BOOL)checked {
  if (item.state == checked) return;
  item.state = checked;
  [self decorate:item];
}

- (NSMenu *)menu:(NSInteger)resource {
  return [self build:_menus[@(resource).stringValue] resource:resource];
}

- (NSMenu *)build:(NSArray *)rows resource:(NSInteger)resource {
  NSMenu *menu = [NSMenu new];
  menu.identifier = @(resource).stringValue;
  menu.showsStateColumn = YES;
  for (NSArray *row in rows) {
    NSInteger command = [row[0] integerValue];
    if (!command) {
      [menu addItem:NSMenuItem.separatorItem];
      continue;
    }
    NSMenuItem *item = [menu addItemWithTitle:command == 32535 ? @"移到废纸篓…" : row[1] action:nil keyEquivalent:@""];
    item.tag = command;
    [self decorate:item];
    if ((resource == 138 || resource == 139) && _menus[@(command).stringValue]) {
      item.submenu = [self menu:command];
    } else if (row.count == 3) {
      item.submenu = [self build:row[2] resource:0];
    } else {
      item.target = self;
      item.action = @selector(run:);
      item.enabled = [self validateMenuItem:item];
    }
    if (item.submenu) item.submenu.title = item.title;
  }
  BOOL hasIcon = NO, hasGap = NO;
  for (NSMenuItem *item in menu.itemArray) {
    if (item.separatorItem) continue;
    if (item.image == _blank) hasGap = YES;
    else hasIcon = YES;
  }
  if (!hasIcon) {
    for (NSMenuItem *item in menu.itemArray) item.image = nil;
  } else if (!hasGap && resource != 155) {
    menu.showsStateColumn = NO;
  }
  if (resource == 141 || resource == 151 || resource == 155) menu.delegate = self;
  return menu;
}

- (void)menuNeedsUpdate:(NSMenu *)menu {
  switch (menu.identifier.integerValue) {
    case 141: {
      BOOL playing = [_owner.playback canPerform:@"pause"];
      [menu itemWithTag:32000].hidden = playing;
      [menu itemWithTag:32001].hidden = !playing;
      break;
    }
    case 151: {
      [menu removeAllItems];
      menu.showsStateColumn = YES;
      menu.autoenablesItems = YES;
      const auto &list = _owner.playback.library.active();
      if (list.rows.empty()) {
        [menu addItemWithTitle:@"空" action:nil keyEquivalent:@""].enabled = NO;
        break;
      }
      BOOL number = ![[_owner.playback.settings valuesInSection:@"PlayList"][@"TitleNumber"] isEqual:@"0"];
      NSMutableArray *songs = [NSMutableArray arrayWithCapacity:list.rows.size()];
      NSInteger current = 0;
      for (size_t i = 0; i < list.rows.size(); ++i) {
        const auto &row = list.rows[i];
        NSMutableString *title = [NSMutableString new];
        if (number) [title appendFormat:@"%zu. ", i + 1];
        [title appendString:[_owner.playback displayTitle:row]];
        NSInteger seconds = row.duration / 1000;
        if (seconds) [title appendFormat:@"　[%ld:%02ld]", seconds / 60, seconds % 60];
        NSMenuItem *item = [[NSMenuItem alloc] initWithTitle:title action:@selector(playTrack:) keyEquivalent:@""];
        item.target = self;
        item.tag = 10000 + i;
        item.representedObject = @[@(list.id.c_str()), @(row.id)];
        item.state = [_owner.playback marked:i];
        if (item.state) current = i;
        [songs addObject:item];
      }
      addSongs(menu, songs, current);
      break;
    }
    case 155: {
      while (menu.numberOfItems > 2) [menu removeItemAtIndex:menu.numberOfItems - 1];
      for (NSMenuItem *skin in _owner.skinMenu.itemArray) {
        NSMenuItem *item = [skin copy];
        item.image = _blank;
        if (![item.representedObject length]) item.title = @"<默认皮肤>";
        [menu addItem:item];
      }
      break;
    }
  }
}

- (void)playTrack:(NSMenuItem *)item {
  const auto &list = _owner.playback.library.active();
  if (![item.representedObject[0] isEqual:@(list.id.c_str())]) return;
  [_owner.playback playRow:list.find([item.representedObject[1] unsignedLongLongValue])];
}

- (BOOL)validateMenuItem:(NSMenuItem *)item {
  if (item.action == @selector(playTrack:)) return YES;
  NSInteger command = item.tag;
  Playback *player = _owner.playback;
  if (command >= 32581 && command <= 32585) {
    [self setItem:item checked:player.mode == command - 32581];
    return YES;
  }
  if (command >= 32200 && command <= 32209) {
    item.state = [_owner windowOption:@"AlphaPercent"] == (command - 32200) * 10;
    return YES;
  }
  if (command == 32300) {
    [self setItem:item checked:_owner.equalizerEnabled];
    return YES;
  }
  if (command == 32301) {
    [self setItem:item checked:_owner.equalizerProfile == 0];
    return YES;
  }
  if (command == 32302) {
    [self setItem:item checked:_owner.equalizerProfile == -1];
    return YES;
  }
  if (command == 32305) return YES;
  if ((command >= 32303 && command <= 32304) || (command >= 32306 && command <= 32315)) {
    NSInteger profile = command - 32302;
    [self setItem:item checked:_owner.equalizerProfile == profile];
    return YES;
  }
  if (command == 32250) {
    [self setItem:item checked:_owner.playback.equalizerSurround != 0];
    return YES;
  }
  if (settingsPage(command)) return YES;
  switch (command) {
    case 32586: [self setItem:item checked:player.autoSwitch]; return YES;
    case 32587: [self setItem:item checked:player.playFollowCursor]; return YES;
    case 32010: case 32011: case 32213: return YES;
    case 32003: case 32004: case 57602: return [player canPerform:roleFor(command)];
    case 32103: return player.currentTrack != nullptr;
    case 32819: {
      NSWindow *lyric = [_owner windowForRole:@"lyric"];
      [self setItem:item checked:_owner.lyricPinned];
      return [lyric.contentView isKindOfClass:SkinPanel.class];
    }
    case 32210: item.state = [_owner windowOption:@"OpaqueWhenActive"]; return YES;
    case 32215: [self setItem:item checked:[_owner windowOption:_owner.activeTopMostKey]]; return YES;
  }
  if (command >= 32500 && command < 32600) return [_owner.playlistView canRunMenuCommand:command];
  NSString *role = roleFor(command);
  if (!role) return NO;
  item.representedObject = role;
  return [_owner validatePlayerCommand:item];
}

- (void)run:(NSMenuItem *)item {
  NSInteger command = item.tag;
  Playback *player = _owner.playback;
  if (command >= 32581 && command <= 32585) return [_owner selectMode:command - 32581];
  if (command >= 32200 && command <= 32209)
    return [_owner setWindowOption:@"AlphaPercent" value:(command - 32200) * 10];
  if (command == 32300) return [_owner toggleEqualizer];
  if (command == 32301) return [_owner selectEqualizerProfile:0];
  if (command == 32302) return [_owner selectEqualizerCustom];
  if ((command >= 32303 && command <= 32304) || (command >= 32306 && command <= 32315))
    return [_owner selectEqualizerProfile:command - 32302];
  if (command == 32305) return [_owner resetEqualizer];
  if (command == 32250) return [_owner toggleEqualizerSurround];
  if (command == 32210 || command == 32215) {
    NSString *key = command == 32210 ? @"OpaqueWhenActive" : _owner.activeTopMostKey;
    return [_owner setWindowOption:key value:![_owner windowOption:key]];
  }
  if (NSInteger page = settingsPage(command)) {
    [NSApp sendAction:NSSelectorFromString(@"showSettingsPage:") to:NSApp.delegate from:@(page)];
    return;
  }
  switch (command) {
    case 32010: case 32011: return [_owner changeVolumeBy:command == 32010 ? 5 : -5];
    case 32586: player.autoSwitch = !player.autoSwitch; return;
    case 32587: player.playFollowCursor = !player.playFollowCursor; return;
    case 32103:
      if (const auto *track = player.currentTrack) [_owner.playlistView showProperties:*track];
      return;
    case 32819: {
      SkinPanel *panel = (SkinPanel *)[_owner windowForRole:@"lyric"].contentView;
      [panel.delegate panel:panel activate:@"ontop"];
      return;
    }
  }
  if (NSString *role = roleFor(command)) {
    SkinPanel *panel = (SkinPanel *)_owner.window.contentView;
    [panel.delegate panel:panel activate:role];
  } else [_owner.playlistView runMenuCommand:command];
}
@end
