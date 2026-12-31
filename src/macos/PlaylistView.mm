#import "PlaylistView.h"
#import "PlayerMenus.h"
#import "PlaylistFile.h"
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#import "SkinPanel.h"
#import "Playback.h"
#import "AppearanceSettings.h"
#import "FontResolver.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <functional>
#include <map>
#include <set>

namespace {
using playlist::Track;
enum class BarPart { none, up, down, pageUp, pageDown, thumb };

struct PlaylistBar {
  NSRect bounds{}, thumb{};
  CGFloat button{}, travel{};
  NSInteger maximum{};
  BarPart hit(NSPoint p) const {
    if (!NSPointInRect(p, bounds)) return BarPart::none;
    if (p.y < button) return BarPart::up;
    if (p.y >= NSHeight(bounds) - button) return BarPart::down;
    if (p.y < NSMinY(thumb)) return BarPart::pageUp;
    if (p.y >= NSMaxY(thumb)) return BarPart::pageDown;
    return BarPart::thumb;
  }
};

NSString *str(const std::string &s) { return @(s.c_str()) ?: @""; }

std::string trackIdentity(const Track &track) {
  return track.path.lexically_normal().generic_string() + "\x1f" + track.member +
    "\x1f" + std::to_string(track.subTrack);
}

bool validTrack(const Track &track) {
  const auto source = playlist::resolve(track);
  if (!source.bytes.empty()) return true;
  if (source.file.empty()) return false;
  std::error_code error;
  return std::filesystem::is_regular_file(source.file, error) && !error;
}

NSColor *color(NSDictionary *style, NSString *name, unsigned fallback) {
  NSString *key = [@"Color_" stringByAppendingString:name];
  NSString *value = style[key];
  unsigned rgb = fallback;
  if (value.length == 7) sscanf(value.UTF8String, "#%6x", &rgb);
  return [NSColor colorWithSRGBRed:(rgb >> 16) / 255. green:((rgb >> 8) & 255) / 255.
                             blue:(rgb & 255) / 255. alpha:1];
}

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
  self.autoresizingMask = NSViewMinXMargin | NSViewMinYMargin;
  [self addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect
    options:NSTrackingActiveAlways | NSTrackingMouseEnteredAndExited | NSTrackingMouseMoved |
      NSTrackingInVisibleRect owner:self userInfo:nil]];
  return self;
}
- (void)resizeWithOldSuperviewSize:(NSSize)oldSize {
  self.frame = [(SkinPanel *)self.superview frameForControl:@"toolbar"];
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
  if ([self.window.firstResponder isKindOfClass:NSTextView.class]) [self.window makeFirstResponder:_list];
  NSInteger button = [self button:event];
  NSMenu *menu = [_list.commands itemAtIndex:button].submenu;
  [menu popUpMenuPositioningItem:nil atLocation:NSMakePoint(NSWidth(self.bounds) * button / 7, 0) inView:self];
  [self mouseExited:event];
}
@end

@interface PlaylistView () <NSTextFieldDelegate, NSViewToolTipOwner, NSMenuDelegate>
- (void)eraseRowsMatching:(const std::function<bool(const Track &)> &)predicate;
- (void)clearSelection;
- (BOOL)hasActiveSelection;
- (void)quickFind;
- (void)applyQuickFind:(NSString *)query;
- (void)quickFindMark:(id)sender;
- (void)quickFindClose:(id)sender;
@end

@implementation PlaylistView {
  Playback *_playback;
  NSMutableIndexSet *_selection;
  NSString *_listID, *_selectionListID, *_query;
  std::map<std::string, NSInteger> _listTops;
  NSInteger _top, _listTop, _anchor, _insert, _dragRow, _dropList;
  CGFloat _height, _textHeight, _wheel;
  NSColor *_text, *_number, *_duration, *_highlight, *_select, *_background, *_other, *_selectedText;
  NSFont *_font;
  NSString *_fontFamily;
  NSString *_lastSortKey;
  BOOL _sortAscending;
  BOOL _listSortAscending;
  AppearanceSettings *_layout;
  BOOL _titleNumber, _enableDrag, _itemTips, _disableDelete;
  NSRange _visibleRows;
  NSInteger _catalogueRow;
  NSTextField *_nameField;
  NSString *_editingListID;
  BOOL _splitting, _moving, _catalogue, _finding, _explicitSelection, _confirmingTrash;
  BOOL _trackMenuOpen;
  CGFloat _listWidth, _previousWidth, _dividerOffset, _scrollbarWidth;
  BarPart _barPressed, _barHover;
  BOOL _barLeft, _hoverLeft;
  CGFloat _grabY;
  NSInteger _grabTop;
  NSMutableString *_typeAhead;
  NSTimeInterval _typeAheadTime;
  NSString *_markedText;
  NSRange _markedSelection;
  NSTextField *_quickFindField;
  NSPanel *_quickFindWindow;
  BOOL _inputDidCommit;
}

- (instancetype)initWithPanel:(SkinPanel *)panel playback:(Playback *)playback layout:(NSURL *)layout {
  if (!(self = [super initWithFrame:panel.listBounds])) return nil;
  self.clipsToBounds = YES;
  self.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
  _playback = playback;
  _listSortAscending = YES;
  NSString *width = [playback.settings history:@"SplitOnLists"];
  _listWidth = width.length ? MAX(0, width.integerValue) : 55;
  _previousWidth = _listWidth > 0 ? _listWidth : 55;
  _scrollbarWidth = panel.scrollbarWidth;
  _selection = [NSMutableIndexSet new];
  _dropList = _insert = _dragRow = -1;
  _layout = [[AppearanceSettings alloc] initWithFile:layout];
  [panel addSubview:self];
  [self addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect
    options:NSTrackingMouseMoved | NSTrackingMouseEnteredAndExited | NSTrackingActiveAlways |
      NSTrackingInVisibleRect owner:self userInfo:nil]];
  [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(applicationActivated:)
    name:NSApplicationDidBecomeActiveNotification object:NSApp];
  [self refreshStyle];
  [self registerForDraggedTypes:@[NSPasteboardTypeFileURL]];
  NSRect frame = [panel frameForControl:@"toolbar"];
  if (!NSIsEmptyRect(frame)) {
    PlaylistToolbar *toolbar = [[PlaylistToolbar alloc] initWithFrame:frame];
    toolbar.hot = panel.toolbarHot;
    toolbar.list = self;
    [panel addSubview:toolbar];
  }
  __weak PlaylistView *weakSelf = self;
  playback.changed = ^{ [weakSelf reload]; };
  playback.currentChanged = ^{ [weakSelf locatePlaying]; };
  playback.takeSelectedCursor = ^NSUInteger {
    PlaylistView *view = weakSelf;
    return view ? [view takeSelectedCursor] : NSNotFound;
  };
  playback.selected = ^(NSRange range) { [weakSelf selectRange:range]; };
  [self reload];
  return self;
}

- (void)resizeWithOldSuperviewSize:(NSSize)oldSize {
  SkinPanel *panel = (SkinPanel *)self.superview;
  self.frame = panel.listBounds;
  // 抵消外层皮肤的缩放，让列表字号、行高和行内编辑框继续使用屏幕逻辑点。
  NSSize size = [panel convertSize:self.frame.size toView:panel.superview];
  self.bounds = NSMakeRect(0, 0, size.width, size.height);
  _scrollbarWidth = MAX(1, round(panel.scrollbarWidth * panel.skinScale));
  [self reload];
}

- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent *)event { return YES; }
- (BOOL)mouseDownCanMoveWindow { return NO; }
- (NSFont *)listFont { return _font; }
- (NSString *)listFontFamily { return _fontFamily; }

- (NSDictionary<NSString *, NSColor *> *)listColors {
  return @{@"Color_Text":_text, @"Color_Hilight":_highlight, @"Color_Number":_number,
    @"Color_Duration":_duration, @"Color_Bkgnd":_background, @"Color_Bkgnd2":_other, @"Color_Select":_select};
}

- (void)refreshStyle {
  SkinPanel *panel = (SkinPanel *)self.superview;
  NSMutableDictionary *style = [panel.listStyle mutableCopy];
  [style addEntriesFromDictionary:[_layout valuesInSection:@"PlayList"]];
  NSDictionary *options = [_playback.settings valuesInSection:@"PlayList"];
  _itemTips = ![options[@"ItemTips"] isEqual:@"0"];
  _disableDelete = ![options[@"DisableDelFile"] isEqual:@"0"];
  _titleNumber = ![options[@"TitleNumber"] isEqual:@"0"];
  _enableDrag = ![options[@"EnableDragDrop"] isEqual:@"0"];
  _text = color(style, @"Text", 0xe4eaf3);
  _number = color(style, @"Number", 0xbec4d7);
  _duration = color(style, @"Duration", 0xbec4d7);
  _highlight = color(style, @"Hilight", 0xffffff);
  _select = color(style, @"Select", 0x3269c8);
  _selectedText = color(style, @"SelText", 0xffffff);
  _background = color(style, @"Bkgnd", 0x303d4b);
  if ([_selectedText isEqual:_select]) _selectedText = _highlight;
  _other = style[@"Color_Bkgnd2"] ? color(style, @"Bkgnd2", 0) : _background;
  NSString *fontValue = style[@"Font_Family"] ?: style[@"Font"];
  NSArray<NSString *> *font = [fontValue componentsSeparatedByString:@","];
  CGFloat size = style[@"Font_Size"] ? [style[@"Font_Size"] doubleValue] : 12;
  NSString *familyList = fontValue;
  if (font.count > 13 && fabs(font.firstObject.doubleValue) > 0) {
    size = fabs(font.firstObject.doubleValue);
    familyList = [[font subarrayWithRange:NSMakeRange(13, font.count - 13)]
      componentsJoinedByString:@","];
  }
  size = std::clamp(size, 1., 512.);
  _fontFamily = TTNormalizedFontFamilyList(familyList);
  _font = familyList.length ? TTFontFromFamilyList(familyList, size) :
    [NSFont systemFontOfSize:size];
  if (!_fontFamily.length) _fontFamily = _font.familyName ?: @"";
  CGFloat multiplier = [style[@"RowHeightMultiplier"] doubleValue];
  _rowHeightMultiplier = std::isfinite(multiplier) ? std::clamp(round(multiplier * 10) / 10., 1., 2.) : 1.;
  _height = round((ceil(size) + 4) * _rowHeightMultiplier);
  _textHeight = MIN(_height, ceil([@"国Ag" sizeWithAttributes:@{NSFontAttributeName:_font}].height));
  [self updateTrackingAreas];
  [self reload];
}

- (NSInteger)capacity { return MAX(1, floor(NSHeight(self.bounds) / _height)); }
- (CGFloat)maximumListWidth {
  CGFloat scroll = _playback.library.active().rows.size() > size_t(self.capacity) ? _scrollbarWidth : 0;
  return MAX(0, NSWidth(self.bounds) - 1 - scroll - 24);
}

- (NSRect)dividerRect {
  return NSMakeRect(MIN(_listWidth, self.maximumListWidth), 0, 1, NSHeight(self.bounds));
}

// 只画单线，两边各留两点便于抓取。左栏收起时，拖动区全部留在窗口内。
- (NSRect)dividerHitRect {
  NSRect hit = NSInsetRect(self.dividerRect, -2, 0);
  hit.origin.x = MAX(0, NSMinX(hit));
  return NSIntersectionRect(hit, self.bounds);
}

- (CGFloat)split { return NSMaxX(self.dividerRect); }

- (PlaylistBar)barForCatalogue:(BOOL)left {
  PlaylistBar bar;
  const auto &lib = _playback.library;
  NSInteger count = left ? lib.lists().size() : lib.active().rows.size();
  CGFloat edge = left ? NSMinX(self.dividerRect) : NSWidth(self.bounds);
  CGFloat h = NSHeight(self.bounds);
  if (count <= self.capacity || edge < _scrollbarWidth + 6 || h < 4) return bar;
  SkinPanel *skin = (SkinPanel *)self.superview;
  bar.maximum = count - self.capacity;
  bar.bounds = NSMakeRect(edge - _scrollbarWidth, 0, _scrollbarWidth, h);
  bar.button = skin.scrollButtons ? MIN(floor(skin.scrollButtons.firstObject.size.height * skin.skinScale / 2), floor(h / 4)) : 0;
  CGFloat track = h - 2 * bar.button;
  CGFloat grip = skin.scrollThumbs ? round(skin.scrollThumbs.firstObject.size.height * skin.skinScale) : 28;
  if (skin.stretchThumb || !skin.scrollThumbs) grip = MAX(grip, floor(track * self.capacity / count));
  // 窗口缩到皮肤最小高度时，仍给长滑块留出可拖动的行程。
  grip = MIN(grip, track - MIN(20, floor(track / 3)));
  bar.travel = track - grip;
  NSInteger top = left ? _listTop : _top;
  bar.thumb = NSMakeRect(NSMinX(bar.bounds), bar.button + round(bar.travel * top / bar.maximum),
                         _scrollbarWidth, grip);
  return bar;
}

- (void)drawBar:(PlaylistBar)bar catalogue:(BOOL)left {
  if (!bar.maximum) return;
  SkinPanel *skin = (SkinPanel *)self.superview;
  auto frame = [&](BarPart part) {
    if (_barLeft == left && _barPressed == part) return 2;
    return _hoverLeft == left && _barHover == part ? 1 : 0;
  };
  auto paint = [](NSImage *image, NSRect rect) {
    [image drawInRect:rect fromRect:NSZeroRect operation:NSCompositingOperationSourceOver
             fraction:1 respectFlipped:YES hints:nil];
  };
  if (skin.scrollTrack) {
    [NSGraphicsContext saveGraphicsState];
    NSRectClip(bar.bounds);
    NSRect tile = bar.bounds;
    tile.size.height = MAX(1, round(skin.scrollTrack.size.height * skin.skinScale));
    for (; NSMinY(tile) < NSMaxY(bar.bounds); tile.origin.y += tile.size.height)
      paint(skin.scrollTrack, tile);
    [NSGraphicsContext restoreGraphicsState];
  }
  if (bar.button) {
    for (BarPart part : {BarPart::up, BarPart::down}) {
      NSRect rect = bar.bounds;
      rect.size.height = bar.button;
      if (part == BarPart::down) rect.origin.y = NSMaxY(bar.bounds) - bar.button;
      [NSGraphicsContext saveGraphicsState];
      NSRectClip(rect);
      if (part == BarPart::down) rect.origin.y -= bar.button;
      rect.size.height *= 2;
      paint(skin.scrollButtons[frame(part)], rect);
      [NSGraphicsContext restoreGraphicsState];
    }
  }
  if (skin.scrollThumbs) paint(skin.scrollThumbs[frame(BarPart::thumb)], bar.thumb);
  else {
    [[_text colorWithAlphaComponent:frame(BarPart::thumb) ? 1 : .7] setFill];
    NSRectFillUsingOperation(NSInsetRect(bar.thumb, 2, 0), NSCompositingOperationSourceOver);
  }
}

- (void)updateBarHover:(NSPoint)point {
  BOOL left = point.x < self.split;
  BarPart part = [self barForCatalogue:left].hit(point);
  if (_barHover == part && (part == BarPart::none || _hoverLeft == left)) return;
  _barHover = part;
  _hoverLeft = left;
  self.needsDisplay = YES;
}

- (void)mouseMoved:(NSEvent *)event {
  [self updateBarHover:[self convertPoint:event.locationInWindow fromView:nil]];
}
- (void)mouseEntered:(NSEvent *)event { [self mouseMoved:event]; }
- (void)mouseExited:(NSEvent *)event { [self updateBarHover:NSMakePoint(-1, -1)]; }

- (void)resetCursorRects {
  [super resetCursorRects];
  [self addCursorRect:self.dividerHitRect cursor:NSCursor.resizeLeftRightCursor];
}

- (void)saveDivider {
  if (_listWidth > 0) _previousWidth = _listWidth;
  else if (_catalogue) [self focusCatalogue:NO];
  [_playback.settings saveValues:@{@"SplitOnLists":@(lround(_listWidth))} inSection:@"Histroy"];
  [self.window invalidateCursorRectsForView:self];
  self.needsDisplay = YES;
}

- (BOOL)hasListFocus {
  return _trackMenuOpen || (self.window.isKeyWindow && self.window.firstResponder == self);
}

// 应用在后台时，AppKit 仍可弹出右键菜单，但列表窗口可能拿不到键盘焦点。
- (void)menuWillOpen:(NSMenu *)menu {
  _trackMenuOpen = YES;
  self.needsDisplay = YES;
  [self displayIfNeeded];
}

- (void)menuDidClose:(NSMenu *)menu {
  _trackMenuOpen = NO;
  self.needsDisplay = YES;
}

- (void)focusChanged:(NSNotification *)notification {
  if ([notification.name isEqual:NSWindowDidResignKeyNotification]) {
    [self finishRename:YES];
    if (!_confirmingTrash) [self clearSelection];
  }
  self.needsDisplay = YES;
}

- (void)viewWillMoveToWindow:(NSWindow *)window {
  if (!window) [self finishRename:NO];
  [super viewWillMoveToWindow:window];
}

- (void)viewDidMoveToWindow {
  [super viewDidMoveToWindow];
  if (self.window) {
    self.window.initialFirstResponder = self;
    [self.window makeFirstResponder:self];
  }
  NSNotificationCenter *center = NSNotificationCenter.defaultCenter;
  for (NSString *name in @[NSWindowDidBecomeKeyNotification, NSWindowDidResignKeyNotification]) {
    [center removeObserver:self name:name object:nil];
    if (self.window) [center addObserver:self selector:@selector(focusChanged:) name:name object:self.window];
  }
}

- (BOOL)becomeFirstResponder { self.needsDisplay = YES; return YES; }
- (BOOL)resignFirstResponder { self.needsDisplay = YES; return YES; }

- (void)focusCatalogue:(BOOL)catalogue {
  BOOL wasCatalogue = _catalogue;
  _catalogue = catalogue && _listWidth > 0;
  if (_catalogue && !wasCatalogue) [self clearSelection];
  [self.window makeFirstResponder:self];
  self.needsDisplay = YES;
}

- (void)clearSelection {
  [_selection removeAllIndexes];
  _selectionListID = nil;
  _explicitSelection = NO;
  _anchor = 0;
}

- (void)resetTypeAhead {
  _typeAhead = nil;
  _typeAheadTime = 0;
}

- (BOOL)typeAheadText:(NSString *)text {
  if (_catalogue || !text.length) return NO;
  const auto &rows = _playback.library.active().rows;
  if (rows.empty()) return NO;
  NSTimeInterval now = NSDate.timeIntervalSinceReferenceDate;
  if (!_typeAhead || now - _typeAheadTime > 1.) _typeAhead = [NSMutableString string];
  BOOL first = !_typeAhead.length;
  _typeAheadTime = now;
  [_typeAhead appendString:text.lowercaseString];
  NSInteger focused = _selection.count ? _selection.firstIndex : NSNotFound;
  if (focused == NSNotFound) {
    auto caret = _playback.library.active().caret;
    focused = caret ? static_cast<NSInteger>(_playback.library.active().find(caret)) : NSNotFound;
  }
  NSInteger start = focused >= 0 ? (first ? (focused + 1) % rows.size() : focused) : 0;
  for (NSInteger offset = 0; offset < NSInteger(rows.size()); ++offset) {
    NSInteger index = (start + offset) % rows.size();
    NSString *title = [_playback displayTitle:rows[static_cast<size_t>(index)]];
    if ([title.lowercaseString containsString:_typeAhead]) {
      _selection = [NSMutableIndexSet indexSetWithIndex:index];
      _selectionListID = str(_playback.library.active().id);
      _explicitSelection = YES;
      _anchor = index;
      [_playback rememberRow:index];
      [self reveal:index];
      self.needsDisplay = YES;
      return YES;
    }
  }
  return YES;
}

- (BOOL)hasMarkedText { return _markedText.length > 0; }
- (NSRange)markedRange { return _markedText.length ? NSMakeRange(0, _markedText.length) : NSMakeRange(NSNotFound, 0); }
- (NSRange)selectedRange { return _markedText.length ? _markedSelection : NSMakeRange(NSNotFound, 0); }
- (NSArray<NSAttributedStringKey> *)validAttributesForMarkedText { return @[]; }
- (NSAttributedString *)attributedSubstringForProposedRange:(NSRange)range
    actualRange:(NSRangePointer)actualRange {
  (void)range;
  if (actualRange) *actualRange = NSMakeRange(NSNotFound, 0);
  return nil;
}
- (void)setMarkedText:(id)string selectedRange:(NSRange)selectedRange replacementRange:(NSRange)replacementRange {
  (void)replacementRange;
  _markedText = [string isKindOfClass:NSAttributedString.class] ? [string string] : [string description];
  _markedSelection = selectedRange;
}
- (void)unmarkText { _markedText = nil; _markedSelection = NSMakeRange(0, 0); }
- (void)insertText:(id)string replacementRange:(NSRange)replacementRange {
  (void)replacementRange;
  NSString *text = [string isKindOfClass:NSAttributedString.class] ? [string string] : [string description];
  [self unmarkText];
  _inputDidCommit = YES;
  if (!_catalogue) [self typeAheadText:text];
}
- (NSRect)firstRectForCharacterRange:(NSRange)range actualRange:(NSRangePointer)actualRange {
  (void)range;
  if (actualRange) *actualRange = NSMakeRange(0, 0);
  NSRect rect = [self.window convertRectToScreen:self.frame];
  rect.origin.y = NSMaxY(rect) - _height;
  rect.size.height = _height;
  return rect;
}
- (NSUInteger)characterIndexForPoint:(NSPoint)point { (void)point; return 0; }

- (BOOL)hasActiveSelection {
  return _selection.count && _selection.lastIndex < _playback.library.active().rows.size() &&
    [_selectionListID isEqual:str(_playback.library.active().id)];
}

- (void)reveal:(NSInteger)row {
  if (row < _top) _top = row;
  if (row >= _top + self.capacity) _top = row - self.capacity + 1;
}

- (void)applicationActivated:(NSNotification *)note {
  _visibleRows = NSMakeRange(NSNotFound, 0);
  self.needsDisplay = YES;
}

- (void)updateTrackingAreas {
  [super updateTrackingAreas];
  [self removeAllToolTips];
  if (!_itemTips || _height < 1) return;
  for (CGFloat y = 0; y < NSHeight(self.bounds); y += _height) {
    NSRect row = NSIntersectionRect(self.bounds, NSMakeRect(0, y, NSWidth(self.bounds), _height));
    [self addToolTipRect:row owner:self userData:nullptr];
  }
}

- (NSString *)view:(NSView *)view stringForToolTip:(NSToolTipTag)tag point:(NSPoint)p userData:(void *)data {
  if (!_itemTips || p.x < NSMaxX(self.dividerHitRect) || !NSPointInRect(p, self.bounds) ||
      NSPointInRect(p, [self barForCatalogue:NO].bounds)) return nil;
  return [_playback trackTip:_top + NSInteger(p.y / _height)];
}

- (void)reload {
  _visibleRows = NSMakeRange(NSNotFound, 0);
  [self.window invalidateCursorRectsForView:self];
  const auto &lib = _playback.library;
  const auto &list = lib.active();
  if (![_listID isEqual:str(list.id)]) {
    if (_listID.length) _listTops[_listID.UTF8String] = _top;
    _listID = str(list.id);
    _explicitSelection = NO;
    _catalogueRow = lib.index();
    [self clearSelection];
    auto savedTop = _listTops.find(list.id);
    _top = savedTop == _listTops.end() ? 0 : savedTop->second;
    _anchor = 0;
    NSInteger index = lib.index();
    if (index < _listTop || index >= _listTop + self.capacity)
      _listTop = MAX(0, index - self.capacity + 1);
    // 正在播放的列表始终定位当前曲目。其他列表恢复各自上次离开的位置，
    // 没有滚动记录时才使用列表中的文件焦点作为初始位置。
    const bool playingList = lib.playing() == lib.index() && list.current;
    const playlist::Id anchor = playingList ? list.current : list.caret;
    if (anchor) {
      size_t row = list.find(anchor);
      if (row < list.rows.size()) {
        [self reveal:row];
        if (!playingList && list.caret) {
          _anchor = row;
          [_selection addIndex:row];
        }
      }
    }
  }
  if (_selection.count && _selection.lastIndex >= list.rows.size()) [_selection removeAllIndexes];
  _top = MIN(_top, MAX(0, NSInteger(list.rows.size()) - self.capacity));
  _listTop = MIN(_listTop, MAX(0, NSInteger(lib.lists().size()) - self.capacity));
  if (_nameField) [self layoutNameField];
  self.needsDisplay = YES;
}

- (void)locatePlaying {
  if (!_playback.currentTrack) return;
  const auto &library = _playback.library;
  const size_t playingList = library.playing();
  if (playingList >= library.lists().size()) return;
  if (playingList != library.index()) {
    [_playback selectList:playingList];
  }
  const auto &list = _playback.library.active();
  const size_t row = list.find(list.current);
  if (row >= list.rows.size()) return;
  _listID = str(list.id);
  _catalogueRow = _playback.library.index();
  [self reveal:static_cast<NSInteger>(row)];
  self.needsDisplay = YES;
}

- (NSInteger)catalogueIndex:(NSString *)identity {
  const auto &lists = _playback.library.lists();
  for (size_t i = 0; i < lists.size(); ++i)
    if ([str(lists[i].id) isEqual:identity]) return i;
  return NSNotFound;
}

- (void)layoutNameField {
  NSInteger row = [self catalogueIndex:_editingListID];
  if (row == NSNotFound) return [self finishRename:NO];
  _catalogueRow = row;
  _listTop = std::clamp(_listTop, MAX(0, row - self.capacity + 1), row);
  _nameField.font = _font;
  _nameField.textColor = _highlight;
  _nameField.backgroundColor = _background;
  CGFloat height = MIN(_height, _textHeight + 4);
  _nameField.frame = NSMakeRect(2, (row - _listTop) * _height + floor((_height - height) / 2),
    MAX(1, NSMinX(self.dividerRect) - NSWidth([self barForCatalogue:YES].bounds) - 4), height);
}

- (BOOL)canRename:(NSInteger)row {
  const auto &lib = _playback.library;
  return row >= 0 && size_t(row) < lib.lists().size() && !lib.locked() && !lib.lists()[row].damaged;
}

- (void)beginRename:(NSInteger)row {
  [self finishRename:YES];
  if (![self canRename:row]) return;
  const auto &lists = _playback.library.lists();
  if (_listWidth < 20) {
    _listWidth = _previousWidth >= 20 ? _previousWidth : 55;
    [self saveDivider];
  }
  [self focusCatalogue:YES];
  _editingListID = str(lists[row].id);
  _nameField = [NSTextField textFieldWithString:str(lists[row].name)];
  _nameField.identifier = @"PlaylistName";
  _nameField.bordered = NO;
  _nameField.bezeled = NO;
  _nameField.drawsBackground = YES;
  _nameField.focusRingType = NSFocusRingTypeNone;
  _nameField.usesSingleLineMode = YES;
  _nameField.lineBreakMode = NSLineBreakByClipping;
  _nameField.cell.scrollable = YES;
  _nameField.delegate = self;
  [self addSubview:_nameField];
  [self layoutNameField];
  [self.window makeKeyWindow];
  [_nameField selectText:nil];
  ((NSTextView *)_nameField.currentEditor).insertionPointColor = _highlight;
  self.needsDisplay = YES;
}

- (void)finishRename:(BOOL)commit {
  if (!_nameField) return;
  // 右键选中与正在查看的列表可以不同。按会话身份定位，不能用当前列表或旧行号。
  NSInteger index = [self catalogueIndex:_editingListID];
  NSTextField *field = _nameField;
  NSString *name = [field.currentEditor.string copy] ?: field.stringValue;
  _nameField = nil;
  _editingListID = nil;
  field.delegate = nil;
  [field abortEditing];
  [field removeFromSuperview];
  if (commit && name.length && index != NSNotFound &&
      ![str(_playback.library.lists()[index].name) isEqual:name])
    [_playback renameList:index to:name];
  self.needsDisplay = YES;
}

- (BOOL)control:(NSControl *)control textView:(NSTextView *)textView
    doCommandBySelector:(SEL)command {
  if (control != _nameField || textView.hasMarkedText) return NO;
  if (command != @selector(insertNewline:) && command != @selector(cancelOperation:)) return NO;
  [self finishRename:command == @selector(insertNewline:)];
  [self focusCatalogue:YES];
  return YES;
}

- (void)controlTextDidEndEditing:(NSNotification *)note {
  if (note.object == _nameField)
    [self finishRename:[note.userInfo[@"NSTextMovement"] integerValue] != NSCancelTextMovement];
}

- (NSUInteger)takeSelectedCursor {
  // 换表恢复的历史焦点不能当成本次点选。只移动光标或取消选中也不切歌。
  if (!_explicitSelection || !_selection.count) return NSNotFound;
  const auto &list = _playback.library.active();
  NSUInteger row = list.find(list.caret);
  if (row >= list.rows.size() || ![_selection containsIndex:row]) return NSNotFound;
  [self clearSelection];
  self.needsDisplay = YES;
  return row;
}

- (void)selectRange:(NSRange)range {
  _explicitSelection = range.length > 0;
  _selection = [[NSMutableIndexSet alloc] initWithIndexesInRange:range];
  _selectionListID = range.length ? str(_playback.library.active().id) : nil;
  _anchor = range.length ? range.location : 0;
  [_playback rememberRow:_selection.firstIndex];
  if (range.length) [self reveal:_anchor];
  [self reload];
}

- (void)extendSelectionTo:(NSInteger)row {
  if (_anchor >= NSInteger(_playback.library.active().rows.size())) _anchor = row;
  _explicitSelection = YES;
  _selectionListID = str(_playback.library.active().id);
  _selection = [NSMutableIndexSet indexSetWithIndexesInRange:
    NSMakeRange(MIN(_anchor, row), labs(_anchor - row) + 1)];
  [_playback rememberRow:row];
  [self reveal:row];
  self.needsDisplay = YES;
}

- (void)chooseList:(NSInteger)index activate:(BOOL)activate {
  _catalogueRow = index >= 0 && index < NSInteger(_playback.library.lists().size()) ? index : NSNotFound;
  if (_catalogueRow != NSNotFound) {
    _listTop = std::clamp(_listTop, MAX(0, index - self.capacity + 1), index);
    [_playback selectList:index];
    const auto &list = _playback.library.active();
    if (activate && list.caret) [_playback playRow:list.find(list.caret)];
  }
  self.needsDisplay = YES;
}

- (void)paintRow:(NSRect)rect index:(NSInteger)index selected:(BOOL)selected {
  if (selected || index % 2) {
    [(selected ? _select : _other) setFill];
    NSRectFill(rect);
  }
}

- (void)draw:(NSString *)text in:(NSRect)rect color:(NSColor *)color right:(BOOL)right {
  if (NSIsEmptyRect(rect)) return;
  rect.origin.y += floor((rect.size.height - _textHeight) / 2);
  rect.size.height = _textHeight;
  NSMutableParagraphStyle *style = [NSMutableParagraphStyle new];
  style.alignment = right ? NSTextAlignmentRight : NSTextAlignmentLeft;
  style.lineBreakMode = NSLineBreakByTruncatingTail;
  [text drawInRect:rect withAttributes:@{NSFontAttributeName:_font,
    NSForegroundColorAttributeName:color, NSParagraphStyleAttributeName:style}];
}

- (void)drawRect:(NSRect)dirty {
  const auto &lib = _playback.library;
  const auto &list = lib.active();
  NSRect divider = self.dividerRect;
  CGFloat split = NSMaxX(divider), left = NSMinX(divider), w = NSWidth(self.bounds), h = NSHeight(self.bounds);
  PlaylistBar catalogueBar = [self barForCatalogue:YES], trackBar = [self barForCatalogue:NO];
  left -= NSWidth(catalogueBar.bounds);
  w -= NSWidth(trackBar.bounds);
  [_background setFill];
  NSRectFill(self.bounds);
  [self drawBar:catalogueBar catalogue:YES];
  [self drawBar:trackBar catalogue:NO];
  BOOL focus = self.hasListFocus;
  BOOL showTracks = (focus && !_catalogue) || _finding || _playback.playFollowCursor;
  if (left) {
    for (NSInteger i = _listTop; i < NSInteger(lib.lists().size()); ++i) {
      CGFloat y = (i - _listTop) * _height;
      if (y >= h) break;
      BOOL active = i == NSInteger(lib.index());
      BOOL selected = i == _catalogueRow && focus && _catalogue;
      NSRect rect = NSMakeRect(0, y, left, _height);
      [self paintRow:rect index:i selected:selected];
      if (_nameField && i == _catalogueRow) continue;
      NSColor *color = selected ? _selectedText : active ? _highlight : _text;
      [self draw:str(lib.lists()[i].name) in:NSMakeRect(4, y, left - 6, _height)
           color:color right:NO];
      if (_dropList == i) {
        [_highlight setFill];
        NSFrameRectWithWidth(rect, 1);
      }
    }
  }
  [[_text colorWithAlphaComponent:.35] setFill];
  NSRectFillUsingOperation(divider, NSCompositingOperationSourceOver);
  // 左栏拉到最宽时，时长和序号不能越过分隔条。
  NSRectClip(NSMakeRect(split, 0, MAX(0, w - split), h));
  if (list.damaged) {
    [self draw:@"列表无法读取，已保留原文件" in:NSMakeRect(split + 5, 1, w - split - 8, _height)
         color:_text right:NO];
    return;
  }
  NSInteger count = list.rows.size();
  NSRange visible = NSMakeRange(_top, ceil(h / _height));
  if (!NSEqualRanges(visible, _visibleRows)) {
    _visibleRows = visible;
    [_playback refreshVisibleRows:visible];
  }
  CGFloat numberWidth = 0;
  if (_titleNumber && count) {
    NSDictionary *attributes = @{NSFontAttributeName:_font};
    CGFloat digit = 0;
    for (int i = 0; i < 10; ++i) digit = MAX(digit, [@(i).stringValue sizeWithAttributes:attributes].width);
    numberWidth = ceil(digit * @(count).stringValue.length + [@"." sizeWithAttributes:attributes].width) + 2;
  }
  for (NSInteger i = _top; i < count; ++i) {
    CGFloat y = (i - _top) * _height;
    if (y >= h) break;
    const auto &row = list.rows[i];
    BOOL selected = showTracks && [_selection containsIndex:i];
    BOOL playing = [_playback marked:i];
    NSRect rect = NSMakeRect(split, y, w - split, _height);
    [self paintRow:rect index:i selected:selected];
    NSString *index = [NSString stringWithFormat:@"%ld.", i + 1];
    NSColor *accent = selected ? _selectedText : playing ? _highlight : nil;
    if (_titleNumber) [self draw:index in:NSMakeRect(split + 2, y, numberWidth, _height)
         color:accent ?: _number right:YES];
    NSInteger seconds = row.duration / 1000;
    NSString *time = seconds ? [NSString stringWithFormat:@"%02ld:%02ld", seconds / 60, seconds % 60] : @"";
    CGFloat timeWidth = seconds ? MAX(41., ceil([time sizeWithAttributes:@{NSFontAttributeName:_font}].width) + 2) : 0;
    if (w - split <= numberWidth + timeWidth + 13) timeWidth = 0;
    [self draw:[_playback displayTitle:row] in:NSMakeRect(split + numberWidth + 6, y,
      w - split - numberWidth - timeWidth - 13, _height) color:accent ?: _text right:NO];
    if (timeWidth) [self draw:time in:NSMakeRect(w - timeWidth - 6, y, timeWidth, _height)
                       color:selected ? _selectedText : _duration right:YES];
  }
  if (_insert >= 0) {
    [_highlight setFill];
    NSRectFill(NSMakeRect(split, MIN(h - 2, (_insert - _top) * _height), w - split, 2));
  }
}

- (void)prepareListClick {
  [self finishRename:YES];
  [self resetTypeAhead];
  if (self.window.visible && !self.window.keyWindow) [self.window makeKeyWindow];
}

- (void)mouseDown:(NSEvent *)event {
  [self prepareListClick];
  NSPoint point = [self convertPoint:event.locationInWindow fromView:nil];
  NSInteger line = floor(point.y / _height);
  const auto &lib = _playback.library;
  _dragRow = _insert = -1;
  _moving = NO;
  _barLeft = point.x < self.split;
  PlaylistBar bar = [self barForCatalogue:_barLeft];
  _barPressed = bar.hit(point);
  _splitting = NSPointInRect(point, self.dividerHitRect);
  if (_splitting) _barPressed = BarPart::none;
  if (_barPressed != BarPart::none) {
    NSInteger &top = _barLeft ? _listTop : _top;
    if (_barPressed == BarPart::thumb) {
      _grabY = point.y;
      _grabTop = top;
    } else {
      NSInteger step = _barPressed == BarPart::up || _barPressed == BarPart::down ? 1 : self.capacity;
      if (_barPressed == BarPart::up || _barPressed == BarPart::pageUp) step = -step;
      top = std::clamp<NSInteger>(top + step, 0, bar.maximum);
    }
    self.needsDisplay = YES;
    return;
  }
  if (_splitting) {
    _dividerOffset = point.x - NSMinX(self.dividerRect);
    return;
  }
  [self focusCatalogue:point.x < self.split];
  if (_catalogue) {
    [self chooseList:_listTop + line activate:event.clickCount == 2];
    return;
  }
  NSInteger row = line + _top;
  if (row < 0 || row >= NSInteger(lib.active().rows.size())) {
    [self selectRange:NSMakeRange(0, 0)];
  } else if (event.modifierFlags & NSEventModifierFlagCommand) {
    if ([_selection containsIndex:row]) [_selection removeIndex:row];
    else [_selection addIndex:row];
    _selectionListID = _selection.count ? str(lib.active().id) : nil;
    _anchor = row;
    _explicitSelection = YES;
    [_playback rememberRow:row];
  } else if (event.modifierFlags & NSEventModifierFlagShift) {
    [self extendSelectionTo:row];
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
  if (_barPressed != BarPart::none) {
    PlaylistBar bar = [self barForCatalogue:_barLeft];
    if (_barPressed == BarPart::thumb && bar.travel > 0) {
      CGFloat dy = [self convertPoint:event.locationInWindow fromView:nil].y - _grabY;
      NSInteger &top = _barLeft ? _listTop : _top;
      top = std::clamp<NSInteger>(_grabTop + lround(dy * bar.maximum / bar.travel), 0, bar.maximum);
      self.needsDisplay = YES;
    }
    return;
  }
  if (_splitting) {
    CGFloat x = [self convertPoint:event.locationInWindow fromView:nil].x;
    _listWidth = std::clamp<CGFloat>(round(x - _dividerOffset), 0, self.maximumListWidth);
    self.needsDisplay = YES;
    return;
  }
  if (_dragRow < 0 || !_enableDrag) return;
  _moving = YES;
  _insert = [self insertion:[self convertPoint:event.locationInWindow fromView:nil]];
  self.needsDisplay = YES;
}

- (void)mouseUp:(NSEvent *)event {
  if (_barPressed != BarPart::none) {
    [self mouseDragged:event];
    _barPressed = BarPart::none;
    [self mouseMoved:event];
    self.needsDisplay = YES;
    return;
  }
  if (_splitting) {
    _splitting = NO;
    [self saveDivider];
    return;
  }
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
  [self finishRename:YES];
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
  if (NSPointInRect(point, self.dividerHitRect)) {
    [self draggingExited:sender];
    return NSDragOperationNone;
  }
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
  if (NSPointInRect(point, self.dividerHitRect)) return NO;
  const auto &lib = _playback.library;
  if (point.x < self.split) {
    NSUInteger index = _listTop + floor(point.y / _height);
    return [_playback importFiles:files list:index < lib.lists().size() ? index : NSNotFound
                               at:NSNotFound replace:NO];
  }
  return [_playback importFiles:files list:lib.index() at:[self insertion:point] replace:NO];
}

// CUE 子曲目和压缩包成员共享外层文件，不能把成员操作扩大为删除整个文件。
- (BOOL)canTrashSelection {
  const auto &rows = _playback.library.active().rows;
  if (_disableDelete || _playback.library.locked() || ![self hasActiveSelection] || _selection.lastIndex >= rows.size()) return NO;
  for (NSUInteger i = _selection.firstIndex; i != NSNotFound; i = [_selection indexGreaterThanIndex:i]) {
    const auto &row = rows[i];
    if (row.subTrack || !row.member.empty() || !playlist::audioFile(row.path)) return NO;
  }
  return YES;
}

- (void)trashSelected {
  if (![self canTrashSelection]) return;
  const auto &list = _playback.library.active();
  auto identity = list.id;
  NSMutableOrderedSet<NSString *> *paths = [NSMutableOrderedSet orderedSet];
  for (NSUInteger i = _selection.firstIndex; i != NSNotFound; i = [_selection indexGreaterThanIndex:i])
    [paths addObject:str(list.rows[i].path.string())];
  NSAlert *alert = [NSAlert new];
  alert.messageText = [NSString stringWithFormat:@"将 %lu 个音频文件移到废纸篓？", paths.count];
  alert.informativeText = [NSString stringWithFormat:@"%@%@\n\n当前列表中指向这些文件的记录也会移除。其他列表中的相同文件将无法播放。",
    [[paths.array subarrayWithRange:NSMakeRange(0, MIN(paths.count, 5u))] componentsJoinedByString:@"\n"],
    paths.count > 5 ? @"\n…" : @""];
  [alert addButtonWithTitle:@"取消"];
  [alert addButtonWithTitle:@"移到废纸篓"];
  // 确认框会暂时接管键盘焦点，确认后仍要复核原列表和所选路径。
  _confirmingTrash = YES;
  NSModalResponse response = alert.runModal;
  _confirmingTrash = NO;
  if (response == NSAlertSecondButtonReturn && _playback.library.active().id == identity)
    [self trashConfirmedPaths:paths.array];
  if (!self.window.keyWindow) [self clearSelection];
}

- (void)trashConfirmedPaths:(NSArray<NSString *> *)paths {
  if (![self canTrashSelection]) return;
  auto list = _playback.library.active();
  NSMutableSet *selected = [NSMutableSet set];
  for (NSUInteger i = _selection.firstIndex; i != NSNotFound; i = [_selection indexGreaterThanIndex:i])
    [selected addObject:str(list.rows[i].path.string())];
  if (![selected isEqualToSet:[NSSet setWithArray:paths]]) return;
  NSMutableSet *moved = [NSMutableSet set];
  NSMutableArray *errors = [NSMutableArray array];
  for (NSString *path in paths) {
    NSURL *url = [NSURL fileURLWithPath:path];
    NSError *error = nil;
    NSNumber *regular = nil, *link = nil;
    if (path.isAbsolutePath && [url getResourceValue:&regular forKey:NSURLIsRegularFileKey error:&error] &&
        regular.boolValue && [url getResourceValue:&link forKey:NSURLIsSymbolicLinkKey error:&error] &&
        !link.boolValue && [NSFileManager.defaultManager trashItemAtURL:url resultingItemURL:nil error:&error]) {
      [moved addObject:path];
    } else {
      [errors addObject:[NSString stringWithFormat:@"%@　%@", path.lastPathComponent,
        error.localizedDescription ?: @"仅可移动普通文件。"]];
    }
  }
  if (moved.count) {
    const auto *current = _playback.currentTrack;
    if (current && [moved containsObject:str(current->path.string())]) {
      [_playback perform:@"closeFile"];
      list = _playback.library.active();
    }
    std::erase_if(list.rows, [&](const Track &row) { return [moved containsObject:str(row.path.string())]; });
    if ([_playback saveList:std::move(list)]) [self selectRange:NSMakeRange(0, 0)];
  }
  if (errors.count) {
    NSAlert *alert = [NSAlert new];
    alert.messageText = @"部分文件未能移到废纸篓，已保留对应记录。";
    alert.informativeText = [errors componentsJoinedByString:@"\n"];
    [alert runModal];
  }
}

- (BOOL)confirmClearList {
  return confirm(@"清空当前播放列表？");
}

- (void)erase:(BOOL)all {
  if (all) {
    auto identity = _playback.library.active().id;
    if (![self confirmClearList] || identity != _playback.library.active().id) return;
  } else if (![self hasActiveSelection]) return;
  auto list = _playback.library.active();
  if (all) {
    list.rows.clear();
  } else {
    for (NSUInteger i = _selection.lastIndex; i != NSNotFound; i = [_selection indexLessThanIndex:i])
      list.rows.erase(list.rows.begin() + i);
  }
  if ([_playback saveList:std::move(list)]) [self selectRange:NSMakeRange(0, 0)];
}

- (void)eraseRowsMatching:(const std::function<bool(const Track &)> &)predicate {
  auto list = _playback.library.active();
  if (list.rows.empty()) return;
  const auto oldSize = list.rows.size();
  std::erase_if(list.rows, predicate);
  if (list.rows.size() == oldSize) return;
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
  if ([key isEqual:@"反转顺序"]) {
    std::reverse(list.rows.begin(), list.rows.end());
  } else {
    BOOL ascending = ![_lastSortKey isEqual:key];
    if (!ascending) ascending = !_sortAscending;
    _lastSortKey = [key copy];
    _sortAscending = ascending;
    std::stable_sort(list.rows.begin(), list.rows.end(), [&](const Track &a, const Track &b) {
      if ([key isEqual:@"按时长"]) return ascending ? a.duration < b.duration : a.duration > b.duration;
      const NSComparisonResult result = [field(a) localizedStandardCompare:field(b)];
      return ascending ? result == NSOrderedAscending : result == NSOrderedDescending;
    });
  }
  if ([_playback saveList:std::move(list)]) {
    [_selection removeAllIndexes];
    const auto &sorted = _playback.library.active();
    for (size_t i = 0; i < sorted.rows.size(); ++i)
      if (selected.contains(sorted.rows[i].id)) [_selection addIndex:i];
    _anchor = sorted.caret ? sorted.find(sorted.caret) : 0;
    self.needsDisplay = YES;
  }
}

- (void)find:(BOOL)again {
  [self focusCatalogue:NO];
  if (!again || !_query.length) {
    _finding = YES;
    _query = prompt(@"查找歌曲、艺术家或专辑", _query ?: @"");
    _finding = NO;
    self.needsDisplay = YES;
  }
  if (!_query.length) return;
  const auto &rows = _playback.library.active().rows;
  if (!again) {
    NSMutableIndexSet *matches = [NSMutableIndexSet indexSet];
    NSString *query = _query.lowercaseString;
    for (NSUInteger index = 0; index < rows.size(); ++index) {
      NSString *title = [_playback displayTitle:rows[index]];
      NSString *filename = str(rows[index].path.filename().string());
      if ([title.lowercaseString containsString:query] || [filename.lowercaseString containsString:query])
        [matches addIndex:index];
    }
    if (matches.count) {
      _selection = matches;
      _selectionListID = str(_playback.library.active().id);
      _explicitSelection = YES;
      _anchor = matches.firstIndex;
      [_playback rememberRow:_anchor];
      [self reveal:_anchor];
      self.needsDisplay = YES;
      return;
    }
  }
  size_t start = _selection.count ? _selection.lastIndex + 1 : 0;
  for (size_t i = 0; i < rows.size(); ++i) {
    auto index = (i + start) % rows.size();
    NSString *title = [_playback displayTitle:rows[index]];
    NSString *filename = str(rows[index].path.filename().string());
    NSString *query = _query.lowercaseString;
    if ([title.lowercaseString containsString:query] || [filename.lowercaseString containsString:query]) {
      [self selectRange:NSMakeRange(index, 1)];
      return;
    }
  }
  NSAlert *alert = [NSAlert new];
  alert.messageText = @"未找到匹配的歌曲。";
  [alert runModal];
}

- (void)properties {
  const auto &list = _playback.library.active();
  if (_selection.firstIndex >= list.rows.size()) return;
  [self showProperties:list.rows[_selection.firstIndex]];
}

- (void)showProperties:(Track)track {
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
  playlist::readTags(track);
  auto list = _playback.library.active();
  for (auto &row : list.rows) {
    if (row.path != track.path) continue;
    auto id = row.id;
    row = track;
    row.id = id;
  }
  [_playback saveList:std::move(list)];
}

- (void)keyDown:(NSEvent *)event {
  const auto &lib = _playback.library;
  const auto &list = lib.active();
  NSInteger count = _catalogue ? lib.lists().size() : list.rows.size();
  // 用系统翻译后的功能键识别紧凑键盘上的 Fn 组合键。
  NSString *characters = event.charactersIgnoringModifiers;
  unichar key = characters.length ? [characters characterAtIndex:0] : 0;
  BOOL enter = event.keyCode == 36 || event.keyCode == 76;
  NSEventModifierFlags modifiers = event.modifierFlags & NSEventModifierFlagDeviceIndependentFlagsMask;
  NSString *typed = event.characters;
  BOOL printable = typed.length && !(modifiers & (NSEventModifierFlagCommand |
                                                   NSEventModifierFlagOption |
                                                   NSEventModifierFlagControl));
  if (!_catalogue && printable) {
    for (NSUInteger index = 0; index < typed.length; ++index)
      if ([typed characterAtIndex:index] < 32 ||
          ([typed characterAtIndex:index] >= 0xF700 && [typed characterAtIndex:index] <= 0xF8FF))
        printable = NO;
    if (printable) {
      _inputDidCommit = NO;
      [self interpretKeyEvents:@[event]];
      // AppKit normally calls insertText: here.  Some keyboard layouts send
      // an ordinary Latin key straight through without doing so, while an
      // active IME leaves marked text behind.  Keep the native fast path for
      // the former and never consume the latter as type-ahead text.
      if (!_inputDidCommit && !_markedText.length)
        [self typeAheadText:typed];
      return;
    }
  }
  NSInteger step = 0;
  switch (key) {
    case NSUpArrowFunctionKey: step = -1; break;
    case NSDownArrowFunctionKey: step = 1; break;
    case NSPageUpFunctionKey: step = -self.capacity; break;
    case NSPageDownFunctionKey: step = self.capacity; break;
    case NSHomeFunctionKey: step = -count; break;
    case NSEndFunctionKey: step = count; break;
  }
  if (_catalogue && event.keyCode == 120) [self beginRename:_catalogueRow];
  else if (event.keyCode == 48 && _listWidth) [self focusCatalogue:!_catalogue];
  else if (event.keyCode == 49) [_playback perform:@"toggle"];
  else if (count && step) {
    NSInteger row = _catalogue ? _catalogueRow : list.caret ? list.find(list.caret) : NSNotFound;
    if (row >= count) row = key == NSEndFunctionKey ? count - 1 : 0;
    else row = std::clamp<NSInteger>(row + step, 0, count - 1);
    if (_catalogue) [self chooseList:row activate:NO];
    else if (event.modifierFlags & NSEventModifierFlagShift) [self extendSelectionTo:row];
    else [self selectRange:NSMakeRange(row, 1)];
  } else if (_catalogue && enter && _catalogueRow != NSNotFound) {
    [self chooseList:_catalogueRow activate:YES];
  } else if (!_catalogue && (event.keyCode == 51 || event.keyCode == 117)) [self erase:NO];
  else if (!_catalogue && enter && list.caret) [_playback playRow:list.find(list.caret)];
  else [super keyDown:event];
}

- (BOOL)performKeyEquivalent:(NSEvent *)event {
  NSText *editor = _nameField.currentEditor;
  if (editor && self.window.firstResponder == editor &&
      (event.modifierFlags & NSEventModifierFlagDeviceIndependentFlagsMask) == NSEventModifierFlagCommand) {
    NSString *key = event.charactersIgnoringModifiers;
    if ([key isEqual:@"a"]) [editor selectAll:nil];
    else if ([key isEqual:@"c"]) [editor copy:nil];
    else if ([key isEqual:@"x"]) [editor cut:nil];
    else if ([key isEqual:@"v"]) [editor paste:nil];
    else return [super performKeyEquivalent:event];
    return YES;
  }
  if (self.window.firstResponder == self && event.modifierFlags & NSEventModifierFlagCommand) {
    if (!_catalogue && [event.charactersIgnoringModifiers isEqual:@"a"]) {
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
  if (item.representedObject) {
    [self focusCatalogue:YES];
    [self chooseList:[item.representedObject integerValue] activate:NO];
    return;
  }
  [self executeTitle:item.title];
}

- (void)executeTitle:(NSString *)key {
  if ([key isEqual:@"添加文件…"]) [_playback perform:@"add"];
  else if ([key isEqual:@"添加文件夹…"]) [_playback perform:@"folder"];
  else if ([key isEqual:@"新建列表…"]) {
    NSString *name = [NSString stringWithFormat:@"新列表%zu", _playback.library.lists().size() + 1];
    if ([_playback createList:name]) [self beginRename:_playback.library.index()];
  } else if ([key isEqual:@"重命名"]) {
    [self beginRename:_catalogueRow];
  } else if ([key isEqual:@"显示列表目录"]) {
    _listWidth = _listWidth ? 0 : _previousWidth;
    [self saveDivider];
  } else if ([key isEqual:@"自动切换列表"]) {
    _playback.autoSwitch = !_playback.autoSwitch;
  } else if ([key isEqual:@"快速定位"]) [self quickFind];
  else if ([key isEqual:@"定位当前播放"] || [key isEqual:@"定位当前播放曲目"] ||
           [key isEqual:@"定位当前歌曲"]) {
    [self focusCatalogue:NO];
    [self locatePlaying];
  }
  else if ([key isEqual:@"查找…"] || [key isEqual:@"查找下一个"]) {
    [self find:[key isEqual:@"查找下一个"]];
  } else if ([key isEqual:@"全选"] || [key isEqual:@"全部选择"]) {
    [self focusCatalogue:NO];
    [self selectRange:NSMakeRange(0, _playback.library.active().rows.size())];
  } else [self sort:key];
}

- (void)applyQuickFind:(NSString *)query {
  query = [query.lowercaseString copy];
  if (!query.length) return;
  _query = [query copy];
  const auto &rows = _playback.library.active().rows;
  NSMutableIndexSet *matches = [NSMutableIndexSet indexSet];
  for (NSUInteger index = 0; index < rows.size(); ++index) {
    NSString *title = [_playback displayTitle:rows[index]];
    if ([title.lowercaseString containsString:query]) [matches addIndex:index];
  }
  if (!matches.count) {
    [self clearSelection];
    self.needsDisplay = YES;
    return;
  }
  _selection = matches;
  _selectionListID = str(_playback.library.active().id);
  _explicitSelection = YES;
  _anchor = matches.firstIndex;
  [_playback rememberRow:matches.lastIndex];
  [self reveal:matches.firstIndex];
  self.needsDisplay = YES;
}

- (void)quickFind {
  [self focusCatalogue:NO];
  if (_quickFindWindow) {
    [_quickFindWindow makeKeyAndOrderFront:nil];
    [_quickFindWindow makeFirstResponder:_quickFindField];
    return;
  }
  NSPanel *panel = [[NSPanel alloc] initWithContentRect:NSMakeRect(0, 0, 380, 155)
    styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
      backing:NSBackingStoreBuffered defer:NO];
  panel.title = @"快速定位";
  panel.releasedWhenClosed = NO;
  panel.hidesOnDeactivate = NO;
  panel.delegate = (id<NSWindowDelegate>)self;
  panel.level = NSNormalWindowLevel;
  NSView *content = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 380, 155)];
  NSTextField *info = [NSTextField wrappingLabelWithString:@"输入文本后即时标记匹配歌曲。"];
  info.frame = NSMakeRect(20, 112, 340, 22);
  NSTextField *field = [[NSTextField alloc] initWithFrame:NSMakeRect(20, 72, 340, 28)];
  field.stringValue = _query ?: @"";
  field.delegate = self;
  _quickFindField = field;
  NSButton *mark = [NSButton buttonWithTitle:@"标记全部" target:self action:@selector(quickFindMark:)];
  mark.frame = NSMakeRect(200, 20, 160, 32);
  NSButton *close = [NSButton buttonWithTitle:@"关闭" target:self action:@selector(quickFindClose:)];
  close.frame = NSMakeRect(20, 20, 160, 32);
  [content addSubview:info];
  [content addSubview:field];
  [content addSubview:close];
  [content addSubview:mark];
  panel.contentView = content;
  _quickFindWindow = panel;
  if (field.stringValue.length) [self applyQuickFind:field.stringValue];
  [panel center];
  [panel makeKeyAndOrderFront:nil];
  [panel makeFirstResponder:field];
}

- (void)controlTextDidChange:(NSNotification *)notification {
  if (notification.object == _quickFindField)
    [self applyQuickFind:_quickFindField.stringValue];
}

- (void)quickFindMark:(id)sender {
  (void)sender;
  if (_quickFindField) [self applyQuickFind:_quickFindField.stringValue];
  [_quickFindWindow close];
}

- (void)quickFindClose:(id)sender {
  (void)sender;
  [_quickFindWindow close];
}

- (void)windowWillClose:(NSNotification *)notification {
  if (notification.object != _quickFindWindow) return;
  _quickFindField.delegate = nil;
  _quickFindField = nil;
  _quickFindWindow = nil;
}

- (NSMenu *)commands {
  SkinPanel *panel = (SkinPanel *)self.superview;
  NSMenu *menu = [panel.delegate popupForResource:139];
  menu.title = @"播放列表";
  NSArray *actions = @[@[], @[], @[@"显示列表目录"], @[@"按艺术家", @"反转顺序"]];
  for (NSUInteger i = 0; i < actions.count; ++i) {
    NSMenu *group = [menu itemAtIndex:i].submenu;
    if (![actions[i] count]) continue;
    group.autoenablesItems = NO;
    [group addItem:NSMenuItem.separatorItem];
    for (NSString *title in actions[i]) {
      auto item = [group addItemWithTitle:title action:@selector(execute:) keyEquivalent:@""];
      item.target = self;
      if ([title isEqual:@"显示列表目录"]) item.state = _listWidth > 0;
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
    [PlayerMenus alignMenu:group];
  }
  return menu;
}

- (NSArray<NSURL *> *)choosePlaylistFiles {
  NSOpenPanel *panel = [NSOpenPanel openPanel];
  panel.title = @"添加列表";
  panel.allowsMultipleSelection = YES;
  panel.allowedContentTypes = @[[UTType typeWithFilenameExtension:@"m3u"],
                                [UTType typeWithFilenameExtension:@"m3u8"]];
  return panel.runModal == NSModalResponseOK ? panel.URLs : @[];
}

- (NSURL *)destinationForPlaylist:(NSString *)name {
  NSSavePanel *panel = [NSSavePanel savePanel];
  panel.title = @"保存列表";
  panel.allowedContentTypes = @[[UTType typeWithFilenameExtension:@"m3u8"]];
  panel.nameFieldStringValue = [[name stringByReplacingOccurrencesOfString:@"/" withString:@"-"]
    stringByAppendingPathExtension:@"m3u8"];
  return panel.runModal == NSModalResponseOK ? panel.URL : nil;
}

- (void)playlistError:(NSString *)message {
  NSAlert *alert = [NSAlert new];
  alert.messageText = message;
  [alert runModal];
}

- (void)addPlaylists {
  NSMutableArray *failed = [NSMutableArray array];
  for (NSURL *file in [self choosePlaylistFiles]) {
    if (![_playback importPlaylist:file]) [failed addObject:file.lastPathComponent];
    else [self chooseList:_playback.library.index() activate:NO];
  }
  if (failed.count) [self playlistError:[NSString stringWithFormat:@"未能添加以下列表，请检查文件格式及本地曲目。\n%@",
    [failed componentsJoinedByString:@"\n"]]];
}

- (BOOL)confirmRemoveList:(NSString *)name {
  return confirm([NSString stringWithFormat:@"移除「%@」并删除对应的列表文件？", name]);
}

- (void)performListCommand:(NSInteger)command identity:(NSString *)identity {
  NSInteger row = [self catalogueIndex:identity];
  if (row == NSNotFound) return;
  if (command == 32517) return [self chooseList:row activate:NO];
  if (command == 32516) return [self beginRename:row];
  NSString *name = str(_playback.library.lists()[row].name);
  // 系统面板会运行嵌套事件循环，关闭后重新查找原列表。
  if (command == 32512) {
    NSURL *file = [self destinationForPlaylist:name];
    if (!file) return;
    row = [self catalogueIndex:identity];
    if (row == NSNotFound || !playlist::writeM3U8(file, _playback.library.lists()[row]))
      [self playlistError:@"无法保存播放列表，请检查目标位置和写入权限。"];
  } else if (command == 32514 && row > 0 && !_playback.library.locked() && [self confirmRemoveList:name]) {
    row = [self catalogueIndex:identity];
    if (row != NSNotFound && row > 0) {
      [_playback removeListAtIndex:row];
      _catalogueRow = _playback.library.index();
      self.needsDisplay = YES;
    }
  }
}

- (BOOL)canRunMenuCommand:(NSInteger)command {
  switch (command) {
    case 32501: case 32502: case 32508: case 32566: return [self hasActiveSelection];
    case 32535: return [self canTrashSelection];
    case 32531: return !_playback.library.locked() && [self hasActiveSelection];
    case 32532: return !_playback.library.locked() && !_playback.library.active().rows.empty();
    case 32533: case 32534: return !_playback.library.active().rows.empty();
    case 32512: return !_playback.library.active().damaged;
    case 32514: return _playback.library.index() != 0 && !_playback.library.locked();
    case 32513: case 32515: return !_playback.library.locked();
    case 32516: return [self canRename:_playback.library.index()];
    case 32521: case 32522: return YES;
    case 32550: return _playback.library.lists().size() > 2 && !_playback.library.locked();
    case 32572: {
      const auto &lib = _playback.library;
      return _playback.currentTrack != nullptr && lib.playing() < lib.lists().size() &&
        lib.lists()[lib.playing()].current != 0;
    }
    case 32541: case 32542: case 32543: case 32544: case 32548:
    case 32565: case 32567: case 32569: case 32570: case 32571:
      return !_playback.library.active().rows.empty();
    default: return NO;
  }
}

- (void)runMenuCommand:(NSInteger)command {
  if (![self canRunMenuCommand:command]) return;
  switch (command) {
    case 32501: [_playback playRow:_selection.firstIndex]; break;
    case 32502: [self properties]; break;
    case 32531: [self erase:NO]; break;
    case 32532: [self erase:YES]; break;
    case 32533: {
      __block std::set<std::string> seen;
      [self eraseRowsMatching:^(const Track &track) {
        return !seen.insert(trackIdentity(track)).second;
      }];
      break;
    }
    case 32534:
      [self eraseRowsMatching:^(const Track &track) { return !validTrack(track); }];
      break;
    case 32535: [self trashSelected]; break;
    case 32508: {
      const auto &track = _playback.library.active().rows[_selection.firstIndex];
      [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[[NSURL fileURLWithPath:@(track.path.c_str())]]];
      break;
    }
    case 32566: [self selectRange:NSMakeRange(0, 0)]; break;
    case 32567: {
      [self focusCatalogue:NO];
      auto inverted = [NSMutableIndexSet indexSetWithIndexesInRange:NSMakeRange(0, _playback.library.active().rows.size())];
      [inverted removeIndexes:_selection];
      _selection = inverted;
      _selectionListID = _selection.count ? str(_playback.library.active().id) : nil;
      self.needsDisplay = YES;
      break;
    }
    case 32515: [self addPlaylists]; break;
    case 32512: case 32514: case 32516:
      [self performListCommand:command identity:str(_playback.library.active().id)];
      break;
    case 32550:
      if ([_playback sortListsByName:_listSortAscending]) {
        _listSortAscending = !_listSortAscending;
        _catalogueRow = _playback.library.index();
        self.needsDisplay = YES;
      }
      break;
    case 32572: [self focusCatalogue:NO]; [self locatePlaying]; break;
    default: {
      NSString *title = @{@32513:@"新建列表…",
        @32521:@"添加文件…", @32522:@"添加文件夹…", @32541:@"按标题",
        @32542:@"按文件名", @32543:@"按路径", @32544:@"按专辑", @32548:@"按时长",
        @32565:@"全部选择", @32569:@"查找…", @32570:@"查找下一个", @32571:@"快速定位",
        @32572:@"定位当前播放"}[@(command)];
      if (title) [self executeTitle:title];
    }
  }
}

// 右键只选中该行。菜单跟踪期间若目录变化，必须重新按列表身份查找。
- (void)catalogueAction:(NSMenuItem *)item {
  [self performListCommand:item.tag identity:item.representedObject];
}

- (NSMenu *)menuForEvent:(NSEvent *)event {
  NSPoint point = [self convertPoint:event.locationInWindow fromView:nil];
  NSInteger line = floor(point.y / _height);
  SkinPanel *panel = (SkinPanel *)self.superview;
  if (!NSPointInRect(point, self.bounds) || NSPointInRect(point, self.dividerHitRect)) return nil;
  // 右键不会像左键一样自动激活列表窗。选中底色同时依赖窗口和视图焦点。
  [self prepareListClick];
  [self focusCatalogue:point.x < self.split];
  if (_catalogue) {
    const auto &lib = _playback.library;
    NSInteger row = _listTop + line;
    BOOL hit = row >= 0 && row < NSInteger(lib.lists().size());
    _catalogueRow = hit ? row : NSNotFound;
    NSMenu *menu = [panel.delegate popupForResource:156];
    menu.autoenablesItems = NO;
    for (int command : {32517, 32512, 32514, 32516}) {
      NSMenuItem *item = [menu itemWithTag:command];
      item.enabled = hit && (command != 32512 || !lib.lists()[row].damaged) &&
        (command != 32514 || (row > 0 && !lib.locked())) &&
        (command != 32516 || [self canRename:row]) &&
        (command != 32517 || row != NSInteger(lib.index()));
      item.target = self;
      item.action = @selector(catalogueAction:);
      if (hit) item.representedObject = str(lib.lists()[row].id);
    }
    return menu;
  }
  NSInteger row = line + _top;
  if (row >= NSInteger(_playback.library.active().rows.size())) return self.commands;
  if (![self hasActiveSelection] || ![_selection containsIndex:row])
    [self selectRange:NSMakeRange(row, 1)];
  NSMenu *menu = [panel.delegate popupForResource:152];
  menu.delegate = self;
  return menu;
}
@end
