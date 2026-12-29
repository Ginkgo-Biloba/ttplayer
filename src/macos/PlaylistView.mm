#import "PlaylistView.h"
#import "SkinPanel.h"
#import "Playback.h"
#include <pugixml.hpp>
#include <algorithm>
#include <set>

namespace {
using playlist::Track;
NSString *str(const std::string &s) { return @(s.c_str()) ?: @""; }

NSColor *color(NSDictionary *style, NSString *name, unsigned fallback) {
  NSString *key = [@"Color_" stringByAppendingString:name];
  NSString *value = style[key];
  unsigned rgb = fallback;
  if (value.length == 7) sscanf(value.UTF8String, "#%6x", &rgb);
  return [NSColor colorWithSRGBRed:(rgb >> 16) / 255. green:((rgb >> 8) & 255) / 255.
                             blue:(rgb & 255) / 255. alpha:1];
}

NSArray *groups() { return @[@"添加", @"删除", @"列表", @"排序", @"查找", @"编辑", @"模式"]; }

NSString *prompt(NSString *title, NSString *value) {
  NSAlert *dialog = [NSAlert new];
  dialog.messageText = title;
  NSTextField *field = [[NSTextField alloc] initWithFrame:NSMakeRect(0, 0, 282, 24)];
  field.stringValue = value;
  dialog.accessoryView = field;
  [dialog addButtonWithTitle:@"确定"];
  [dialog addButtonWithTitle:@"取消"];
  dialog.window.initialFirstResponder = field;
  if (dialog.runModal != NSAlertFirstButtonReturn) return nil;
  return [field.stringValue stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
}

bool confirm(NSString *message) {
  NSAlert *dialog = [NSAlert new];
  dialog.messageText = message;
  dialog.informativeText = @"仅移除列表记录，保留原始音频文件。";
  [dialog addButtonWithTitle:@"取消"];
  [dialog addButtonWithTitle:@"移除"];
  return dialog.runModal == NSAlertSecondButtonReturn;
}
}

@interface PlaylistToolbar : NSView
@property(nonatomic, weak) PlaylistView *list;
@property NSImage *hot;
@end

@implementation PlaylistToolbar {
  NSInteger _hover;
}
- (instancetype)initWithFrame:(NSRect)frame {
  if (!(self = [super initWithFrame:frame])) return nil;
  _hover = -1;
  [self addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect
    options:NSTrackingActiveAlways | NSTrackingMouseEnteredAndExited | NSTrackingMouseMoved |
      NSTrackingInVisibleRect owner:self userInfo:nil]];
  return self;
}
- (NSInteger)button:(NSEvent *)event {
  CGFloat x = [self convertPoint:event.locationInWindow fromView:nil].x;
  return std::clamp<NSInteger>(floor(7 * x / NSWidth(self.bounds)), 0, 6);
}
- (BOOL)acceptsFirstMouse:(NSEvent *)event { return YES; }
- (void)mouseEntered:(NSEvent *)event { [self mouseMoved:event]; }
- (void)mouseMoved:(NSEvent *)event { _hover = [self button:event]; self.needsDisplay = YES; }
- (void)mouseExited:(NSEvent *)event { _hover = -1; self.needsDisplay = YES; }
- (void)drawRect:(NSRect)dirty {
  if (_hover < 0) return;
  CGFloat w = NSWidth(self.bounds) / 7;
  NSRectClip(NSMakeRect(w * _hover, 0, w, NSHeight(self.bounds)));
  [_hot drawInRect:self.bounds];
}
- (void)mouseDown:(NSEvent *)event {
  NSInteger button = [self button:event];
  NSMenu *menu = [_list.commands itemAtIndex:button].submenu;
  [menu popUpMenuPositioningItem:nil atLocation:NSMakePoint(NSWidth(self.bounds) * button / 7, 0) inView:self];
  [self mouseExited:event];
}
@end

@implementation PlaylistView {
  Playback *_playback;
  NSMutableIndexSet *_selection;
  NSString *_listID, *_query;
  NSInteger _top, _listTop, _anchor, _insert, _dragRow, _dropList;
  CGFloat _height, _wheel;
  NSColor *_text, *_number, *_duration, *_highlight, *_select, *_background, *_other, *_selectedText;
  NSFont *_font;
  BOOL _hideLists, _moving;
}

- (instancetype)initWithPanel:(SkinPanel *)panel playback:(Playback *)playback layout:(NSURL *)layout {
  if (!(self = [super initWithFrame:panel.listBounds])) return nil;
  _playback = playback;
  _selection = [NSMutableIndexSet new];
  _dropList = _insert = _dragRow = -1;
  NSMutableDictionary *style = [panel.listStyle mutableCopy];
  pugi::xml_document config;
  if (config.load_file(layout.fileSystemRepresentation)) {
    for (auto a : config.child("ttplayer").child("PlayList").attributes())
      style[@(a.name())] = @(a.value());
  }
  _text = color(style, @"Text", 0xe4eaf3);
  _number = color(style, @"Number", 0xbec4d7);
  _duration = color(style, @"Duration", 0xbec4d7);
  _highlight = color(style, @"Hilight", 0xffffff);
  _select = color(style, @"Select", 0x3269c8);
  _selectedText = color(style, @"SelText", 0xffffff);
  _background = color(style, @"Bkgnd", 0x303d4b);
  _other = style[@"Color_Bkgnd2"] ? color(style, @"Bkgnd2", 0) : _background;
  NSArray<NSString *> *font = [style[@"Font"] componentsSeparatedByString:@","];
  NSInteger size = font.count ? std::clamp<NSInteger>(labs(font.firstObject.integerValue), 9, 22) : 12;
  _font = font.count ? [NSFont fontWithName:font.lastObject size:size] : nil;
  if (!_font) _font = [NSFont systemFontOfSize:size];
  _height = size + 4;
  [self registerForDraggedTypes:@[NSPasteboardTypeFileURL]];
  [panel addSubview:self];
  NSRect frame = [panel frameForControl:@"toolbar"];
  if (!NSIsEmptyRect(frame)) {
    PlaylistToolbar *toolbar = [[PlaylistToolbar alloc] initWithFrame:frame];
    toolbar.hot = panel.toolbarHot;
    toolbar.list = self;
    [panel addSubview:toolbar];
  }
  __weak PlaylistView *weakSelf = self;
  playback.changed = ^{ [weakSelf reload]; };
  playback.selected = ^(NSRange range) { [weakSelf selectRange:range]; };
  [self reload];
  return self;
}

- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent *)event { return YES; }
- (BOOL)mouseDownCanMoveWindow { return NO; }
- (NSInteger)capacity { return MAX(1, floor(NSHeight(self.bounds) / _height)); }
- (CGFloat)split { return _hideLists ? 0 : MIN(78, floor(NSWidth(self.bounds) * .27)); }

- (void)reload {
  auto &lib = _playback.library;
  auto &list = lib.active();
  if (![_listID isEqual:str(list.id)]) {
    _listID = str(list.id);
    [_selection removeAllIndexes];
    _top = _anchor = 0;
    NSInteger index = lib.index();
    _listTop = MAX(0, index - self.capacity + 1);
  }
  if (_selection.count && _selection.lastIndex >= list.rows.size()) [_selection removeAllIndexes];
  _top = MIN(_top, MAX(0, NSInteger(list.rows.size()) - self.capacity));
  _listTop = MIN(_listTop, MAX(0, NSInteger(lib.lists().size()) - self.capacity));
  self.needsDisplay = YES;
}

- (void)selectRange:(NSRange)range {
  _selection = [[NSMutableIndexSet alloc] initWithIndexesInRange:range];
  _anchor = range.location;
  if (_anchor < _top || _anchor >= _top + self.capacity) _top = _anchor;
  [self reload];
}

- (void)draw:(NSString *)text in:(NSRect)rect color:(NSColor *)color right:(BOOL)right {
  NSMutableParagraphStyle *style = [NSMutableParagraphStyle new];
  style.alignment = right ? NSTextAlignmentRight : NSTextAlignmentLeft;
  style.lineBreakMode = NSLineBreakByTruncatingTail;
  [text drawInRect:rect withAttributes:@{NSFontAttributeName:_font,
    NSForegroundColorAttributeName:color, NSParagraphStyleAttributeName:style}];
}

- (void)drawRect:(NSRect)dirty {
  const auto &lib = _playback.library;
  const auto &list = lib.active();
  CGFloat split = self.split, w = NSWidth(self.bounds), h = NSHeight(self.bounds);
  [_background setFill];
  NSRectFill(self.bounds);
  if (split) {
    [_other setFill];
    NSRectFill(NSMakeRect(0, 0, split, h));
    for (NSInteger i = _listTop; i < NSInteger(lib.lists().size()); ++i) {
      CGFloat y = (i - _listTop) * _height;
      if (y >= h) break;
      BOOL active = i == NSInteger(lib.index());
      if (_dropList == i) {
        [_highlight setFill];
        NSFrameRectWithWidth(NSMakeRect(0, y, split, _height), 1);
      } else if (active) {
        [_select setFill];
        NSRectFill(NSMakeRect(0, y, split, _height));
      }
      [self draw:str(lib.lists()[i].name) in:NSMakeRect(4, y, split - 7, _height)
           color:active ? _selectedText : _text right:NO];
    }
    [[_text colorWithAlphaComponent:.35] setFill];
    NSRectFill(NSMakeRect(split - 1, 0, 1, h));
  }
  if (list.damaged) {
    [self draw:@"列表无法读取，已保留原文件" in:NSMakeRect(split + 5, 1, w - split - 8, _height)
         color:_text right:NO];
    return;
  }
  NSInteger count = list.rows.size();
  for (NSInteger i = _top; i < count; ++i) {
    CGFloat y = (i - _top) * _height;
    if (y >= h) break;
    const auto &row = list.rows[i];
    BOOL selected = [_selection containsIndex:i];
    BOOL playing = [_playback marked:i];
    [(selected ? _select : i % 2 ? _other : _background) setFill];
    NSRectFill(NSMakeRect(split, y, w - split, _height));
    NSString *index = [NSString stringWithFormat:@"%ld.", i + 1];
    CGFloat numberWidth = MAX(17, 5 + [index sizeWithAttributes:@{NSFontAttributeName:_font}].width);
    NSColor *accent = playing ? _highlight : selected ? _selectedText : nil;
    [self draw:playing ? @"▶" : index in:NSMakeRect(split + 2, y, numberWidth, _height)
         color:accent ?: _number right:YES];
    NSInteger seconds = row.duration / 1000;
    NSString *time = seconds ? [NSString stringWithFormat:@"%02ld:%02ld", seconds / 60, seconds % 60] : @"";
    CGFloat timeWidth = seconds ? 41 : 0;
    [self draw:str(row.label()) in:NSMakeRect(split + numberWidth + 6, y,
      w - split - numberWidth - timeWidth - 13, _height) color:accent ?: _text right:NO];
    [self draw:time in:NSMakeRect(w - timeWidth - 6, y, timeWidth, _height)
         color:accent ?: _duration right:YES];
  }
  if (count > self.capacity) {
    [[_text colorWithAlphaComponent:.65] setFill];
    CGFloat grip = MAX(8, h * self.capacity / count);
    NSRectFill(NSMakeRect(w - 3, (h - grip) * _top / (count - self.capacity), 3, grip));
  }
  if (_insert >= 0) {
    [_highlight setFill];
    NSRectFill(NSMakeRect(split, MIN(h - 2, (_insert - _top) * _height), w - split, 2));
  }
}

- (void)mouseDown:(NSEvent *)event {
  [self.window makeFirstResponder:self];
  NSPoint point = [self convertPoint:event.locationInWindow fromView:nil];
  NSInteger line = floor(point.y / _height);
  const auto &lib = _playback.library;
  _dragRow = -1;
  if (point.x < self.split) {
    if (_listTop + line < NSInteger(lib.lists().size())) [_playback selectList:_listTop + line];
    return;
  }
  NSInteger row = line + _top;
  if (row >= NSInteger(lib.active().rows.size())) {
    [_selection removeAllIndexes];
  } else if (event.modifierFlags & NSEventModifierFlagCommand) {
    if ([_selection containsIndex:row]) [_selection removeIndex:row];
    else [_selection addIndex:row];
    _anchor = row;
  } else if (event.modifierFlags & NSEventModifierFlagShift) {
    NSInteger first = MIN(row, _anchor);
    NSInteger anchor = _anchor;
    [self selectRange:NSMakeRange(first, labs(_anchor - row) + 1)];
    _anchor = anchor;
  } else {
    _dragRow = row;
    if (![_selection containsIndex:row] || event.clickCount == 2) [self selectRange:NSMakeRange(row, 1)];
    if (event.clickCount == 2) [_playback playRow:row];
  }
  self.needsDisplay = YES;
}

- (NSInteger)insertion:(NSPoint)point {
  NSInteger count = _playback.library.active().rows.size();
  return std::clamp<NSInteger>(_top + floor(point.y / _height), 0, count);
}

- (void)mouseDragged:(NSEvent *)event {
  if (_dragRow < 0) return;
  _moving = YES;
  _insert = [self insertion:[self convertPoint:event.locationInWindow fromView:nil]];
  self.needsDisplay = YES;
}

- (void)mouseUp:(NSEvent *)event {
  if (_moving && _insert >= 0) {
    auto list = _playback.library.active();
    std::vector<Track> moved, rest;
    size_t target = _insert;
    for (size_t i = 0; i < list.rows.size(); ++i) {
      if ([_selection containsIndex:i]) {
        moved.push_back(list.rows[i]);
        if (i < size_t(_insert)) --target;
      } else rest.push_back(list.rows[i]);
    }
    target = std::min(target, rest.size());
    rest.insert(rest.begin() + target, moved.begin(), moved.end());
    list.rows = std::move(rest);
    if ([_playback saveList:std::move(list)]) [self selectRange:NSMakeRange(target, moved.size())];
  } else if (_dragRow >= 0) [self selectRange:NSMakeRange(_dragRow, 1)];
  _moving = NO;
  _dragRow = _insert = -1;
  self.needsDisplay = YES;
}

- (void)scrollWheel:(NSEvent *)event {
  _wheel += event.hasPreciseScrollingDeltas ? event.scrollingDeltaY / _height : event.scrollingDeltaY;
  NSInteger delta = trunc(_wheel);
  _wheel -= delta;
  if ([self convertPoint:event.locationInWindow fromView:nil].x < self.split)
    _listTop = MAX(0, _listTop - delta);
  else _top = MAX(0, _top - delta);
  [self reload];
}

- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)sender { return [self draggingUpdated:sender]; }
- (NSDragOperation)draggingUpdated:(id<NSDraggingInfo>)sender {
  NSPoint point = [self convertPoint:sender.draggingLocation fromView:nil];
  _dropList = point.x < self.split ? _listTop + floor(point.y / _height) : -1;
  _insert = point.x < self.split ? -1 : [self insertion:point];
  self.needsDisplay = YES;
  return NSDragOperationCopy;
}
- (void)draggingExited:(id<NSDraggingInfo>)sender { _dropList = _insert = -1; self.needsDisplay = YES; }
- (BOOL)performDragOperation:(id<NSDraggingInfo>)sender {
  [self draggingExited:sender];
  NSArray *files = [sender.draggingPasteboard readObjectsForClasses:@[NSURL.class]
    options:@{NSPasteboardURLReadingFileURLsOnlyKey:@YES}];
  return files.count && [self drop:files point:[self convertPoint:sender.draggingLocation fromView:nil]];
}

- (BOOL)drop:(NSArray<NSURL *> *)files point:(NSPoint)point {
  const auto &lib = _playback.library;
  if (point.x < self.split) {
    NSUInteger index = _listTop + floor(point.y / _height);
    return [_playback importFiles:files list:index < lib.lists().size() ? index : NSNotFound
                               at:NSNotFound replace:NO];
  }
  return [_playback importFiles:files list:lib.index() at:[self insertion:point] replace:NO];
}

- (void)erase:(BOOL)all {
  auto list = _playback.library.active();
  if (all) {
    if (!confirm(@"清空当前播放列表？")) return;
    list.rows.clear();
  } else {
    if (!_selection.count) return;
    for (NSUInteger i = _selection.lastIndex; i != NSNotFound; i = [_selection indexLessThanIndex:i])
      if (i < list.rows.size()) list.rows.erase(list.rows.begin() + i);
  }
  if ([_playback saveList:std::move(list)]) [self selectRange:NSMakeRange(0, 0)];
}

- (void)sort:(NSString *)key {
  auto list = _playback.library.active();
  std::set<playlist::Id> selected;
  for (size_t i = 0; i < list.rows.size(); ++i)
    if ([_selection containsIndex:i]) selected.insert(list.rows[i].id);
  auto field = [&](const Track &t) -> NSString * {
    if ([key isEqual:@"按艺术家"]) return str(t.artist);
    if ([key isEqual:@"按专辑"]) return str(t.album);
    if ([key isEqual:@"按路径"]) return str(t.path.string());
    if ([key isEqual:@"按文件名"]) return str(t.path.filename().string());
    return str(t.title.empty() ? t.path.stem().string() : t.title);
  };
  if ([key isEqual:@"反转顺序"]) std::reverse(list.rows.begin(), list.rows.end());
  else std::stable_sort(list.rows.begin(), list.rows.end(), [&](const Track &a, const Track &b) {
    if ([key isEqual:@"按时长"]) return a.duration < b.duration;
    return [field(a) localizedStandardCompare:field(b)] == NSOrderedAscending;
  });
  if ([_playback saveList:std::move(list)]) {
    [_selection removeAllIndexes];
    const auto &rows = _playback.library.active().rows;
    for (size_t i = 0; i < rows.size(); ++i)
      if (selected.contains(rows[i].id)) [_selection addIndex:i];
    self.needsDisplay = YES;
  }
}

- (void)find:(BOOL)again {
  if (!again || !_query.length) _query = prompt(@"查找歌曲、艺术家或专辑", _query ?: @"");
  if (!_query.length) return;
  const auto &rows = _playback.library.active().rows;
  size_t start = _selection.count ? _selection.lastIndex + 1 : 0;
  for (size_t i = 0; i < rows.size(); ++i) {
    auto index = (i + start) % rows.size();
    const auto &row = rows[index];
    if ([str(row.label() + " " + row.album + " " + row.path.string()) localizedCaseInsensitiveContainsString:_query]) {
      [self selectRange:NSMakeRange(index, 1)];
      return;
    }
  }
  NSAlert *alert = [NSAlert new];
  alert.messageText = @"未找到匹配的歌曲。";
  [alert runModal];
}

- (void)properties {
  auto list = _playback.library.active();
  if (_selection.firstIndex >= list.rows.size()) return;
  auto track = list.rows[_selection.firstIndex];
  playlist::readTags(track);
  NSAlert *dialog = [NSAlert new];
  dialog.messageText = @"文件属性";
  dialog.informativeText = str(track.path.string() + (track.member.empty() ? "" : "\n" + track.member));
  NSView *form = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 330, 96)];
  NSArray *values = @[str(track.title), str(track.artist), str(track.album)];
  NSMutableArray<NSTextField *> *fields = [NSMutableArray new];
  BOOL editable = !track.subTrack && track.member.empty();
  for (int i = 0; i < 3; ++i) {
    NSTextField *label = [NSTextField labelWithString:@[@"标题", @"艺术家", @"专辑"][i]];
    label.frame = NSMakeRect(0, 68 - 31 * i, 60, 20);
    [form addSubview:label];
    NSTextField *field = [[NSTextField alloc] initWithFrame:NSMakeRect(60, 65 - 31 * i, 270, 24)];
    field.stringValue = values[i];
    field.editable = editable;
    [fields addObject:field];
    [form addSubview:field];
  }
  dialog.accessoryView = form;
  [dialog addButtonWithTitle:@"关闭"];
  if (editable) [dialog addButtonWithTitle:@"写入音频文件"];
  if (dialog.runModal != NSAlertSecondButtonReturn) return;
  track.title = fields[0].stringValue.UTF8String;
  track.artist = fields[1].stringValue.UTF8String;
  track.album = fields[2].stringValue.UTF8String;
  if (!playlist::updateTags(track)) {
    NSAlert *error = [NSAlert new];
    error.messageText = @"无法写入标签，请检查文件格式和权限。";
    [error runModal];
    return;
  }
  list = _playback.library.active();
  for (auto &row : list.rows) {
    if (row.path != track.path) continue;
    row.title = track.title;
    row.artist = track.artist;
    row.album = track.album;
  }
  [_playback saveList:std::move(list)];
}

- (void)keyDown:(NSEvent *)event {
  NSInteger count = _playback.library.active().rows.size();
  if (event.keyCode == 51 || event.keyCode == 117) [self erase:NO];
  else if (event.keyCode == 36 && _selection.count) [_playback playRow:_selection.firstIndex];
  else if (event.keyCode == 49) [_playback perform:@"toggle"];
  else if (count && (event.keyCode == 125 || event.keyCode == 126)) {
    NSInteger row = _selection.count ? NSInteger(_selection.firstIndex) + (event.keyCode == 125 ? 1 : -1) : 0;
    [self selectRange:NSMakeRange(std::clamp<NSInteger>(row, 0, count - 1), 1)];
  } else [super keyDown:event];
}

- (BOOL)performKeyEquivalent:(NSEvent *)event {
  if (self.window.firstResponder == self && event.modifierFlags & NSEventModifierFlagCommand) {
    if ([event.charactersIgnoringModifiers isEqual:@"a"]) {
      [self selectRange:NSMakeRange(0, _playback.library.active().rows.size())];
      return YES;
    }
    if ([event.charactersIgnoringModifiers isEqual:@"f"]) {
      [self find:NO];
      return YES;
    }
  }
  return [super performKeyEquivalent:event];
}

- (void)execute:(NSMenuItem *)item {
  NSString *key = item.title;
  if (item.representedObject) {
    [_playback selectList:[item.representedObject unsignedIntegerValue]];
    return;
  }
  if ([key isEqual:@"添加文件…"]) [_playback perform:@"add"];
  else if ([key isEqual:@"添加文件夹…"]) [_playback perform:@"folder"];
  else if ([key isEqual:@"移除选中歌曲"]) [self erase:NO];
  else if ([key isEqual:@"清空列表…"]) [self erase:YES];
  else if ([key isEqual:@"新建列表…"]) {
    NSString *name = prompt(@"新建播放列表", @"新建列表");
    if (name.length) [_playback createList:name];
  } else if ([key isEqual:@"重命名…"]) {
    NSString *name = prompt(@"重命名播放列表", str(_playback.library.active().name));
    if (name.length) [_playback renameList:name];
  } else if ([key isEqual:@"移除列表…"]) {
    if (confirm(@"从目录中移除当前列表？")) [_playback removeList];
  } else if ([key isEqual:@"显示列表目录"]) {
    _hideLists = !_hideLists;
    self.needsDisplay = YES;
  } else if ([key isEqual:@"自动切换列表"]) {
    _playback.autoSwitch = !_playback.autoSwitch;
  } else if ([key isEqual:@"查找…"] || [key isEqual:@"查找下一个"]) {
    [self find:[key isEqual:@"查找下一个"]];
  } else if ([key isEqual:@"文件属性…"]) [self properties];
  else if ([key isEqual:@"全选"]) [self selectRange:NSMakeRange(0, _playback.library.active().rows.size())];
  else if ([key isEqual:@"播放选中歌曲"]) [_playback playRow:_selection.firstIndex];
  else if ([key isEqual:@"定位当前歌曲"]) {
    const auto &lib = _playback.library;
    [_playback selectList:lib.playing()];
    auto index = lib.active().find(lib.active().current);
    if (index < lib.active().rows.size()) [self selectRange:NSMakeRange(index, 1)];
  } else [self sort:key];
}

- (NSMenu *)commands {
  NSMenu *menu = [[NSMenu alloc] initWithTitle:@"播放列表"];
  NSArray *actions = @[@[@"添加文件…", @"添加文件夹…"],
    @[@"移除选中歌曲", @"清空列表…"],
    @[@"新建列表…", @"重命名…", @"移除列表…", @"显示列表目录", @"自动切换列表"],
    @[@"按标题", @"按文件名", @"按路径", @"按艺术家", @"按专辑", @"按时长", @"反转顺序"],
    @[@"查找…", @"查找下一个", @"定位当前歌曲"],
    @[@"播放选中歌曲", @"全选", @"文件属性…"]];
  for (NSUInteger i = 0; i < actions.count; ++i) {
    NSMenu *group = [[NSMenu alloc] initWithTitle:groups()[i]];
    group.autoenablesItems = NO;
    for (NSString *title in actions[i]) {
      auto item = [group addItemWithTitle:title action:@selector(execute:) keyEquivalent:@""];
      item.target = self;
      if ([title isEqual:@"显示列表目录"]) item.state = !_hideLists;
      if ([title isEqual:@"自动切换列表"]) item.state = _playback.autoSwitch;
      if ([title isEqual:@"移除列表…"]) item.enabled = _playback.library.lists().size() > 1;
      if ([@[@"播放选中歌曲", @"文件属性…", @"移除选中歌曲"] containsObject:title])
        item.enabled = _selection.count > 0;
    }
    if (i == 2) {
      [group addItem:NSMenuItem.separatorItem];
      const auto &lib = _playback.library;
      for (size_t j = 0; j < lib.lists().size(); ++j) {
        auto item = [group addItemWithTitle:str(lib.lists()[j].name) action:@selector(execute:) keyEquivalent:@""];
        item.target = self;
        item.representedObject = @(j);
        item.state = j == lib.index();
      }
    }
    [menu addItemWithTitle:groups()[i] action:nil keyEquivalent:@""].submenu = group;
  }
  NSMenu *mode = [[self.superview.menu itemWithTitle:@"播放"].submenu copy];
  if (mode) [menu addItemWithTitle:@"模式" action:nil keyEquivalent:@""].submenu = mode;
  return menu;
}

- (NSMenu *)menuForEvent:(NSEvent *)event {
  NSPoint point = [self convertPoint:event.locationInWindow fromView:nil];
  NSInteger line = floor(point.y / _height);
  if (point.x < self.split) {
    if (_listTop + line < NSInteger(_playback.library.lists().size())) [_playback selectList:_listTop + line];
    return [self.commands itemAtIndex:2].submenu;
  }
  NSInteger row = line + _top;
  if (row < NSInteger(_playback.library.active().rows.size()) && ![_selection containsIndex:row])
    [self selectRange:NSMakeRange(row, 1)];
  return self.commands;
}
@end
