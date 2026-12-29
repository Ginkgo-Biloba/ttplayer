#import "SettingsControls.h"
#import "SettingsWindow.h"
#import "AppearanceSettings.h"
#import "Playback.h"
#import "PlaylistView.h"
#import "SkinController.h"
#import "SkinPanel.h"
#include <algorithm>

namespace {
constexpr CGFloat width = 646, height = 474, sidebar = 128, titleHeight = 28;
constexpr CGFloat inset = 10, formWidth = width - sidebar - 2 * inset - 16;
constexpr CGFloat rowHeight = 25;

NSScrollView *pageScroll() {
  NSScrollView *scroll = [NSScrollView new];
  scroll.hasVerticalScroller = YES;
  scroll.scrollerStyle = NSScrollerStyleOverlay;
  scroll.autohidesScrollers = YES;
  scroll.drawsBackground = NO;
  scroll.automaticallyAdjustsContentInsets = NO;
  scroll.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
  return scroll;
}

NSTextField *label(NSString *text, CGFloat size = 13, NSFontWeight weight = NSFontWeightRegular) {
  auto field = [NSTextField labelWithString:text];
  field.font = [NSFont systemFontOfSize:size weight:weight];
  field.lineBreakMode = NSLineBreakByTruncatingTail;
  [field sizeToFit];
  return field;
}

void place(NSView *parent, NSView *child, CGFloat x, CGFloat y, CGFloat w, CGFloat h) {
  child.frame = NSMakeRect(x, y, w, h);
  [parent addSubview:child];
}

void rule(NSView *parent, CGFloat x, CGFloat y, CGFloat w, CGFloat h) {
  NSBox *line = [NSBox new];
  line.boxType = NSBoxSeparator;
  place(parent, line, x, y, w, h);
}

NSPopUpButton *choices(NSArray<NSString *> *items, NSInteger selected) {
  NSPopUpButton *menu = [[SettingsPopup alloc] initWithFrame:NSZeroRect pullsDown:NO];
  [menu addItemsWithTitles:items];
  [menu selectItemAtIndex:selected];
  [menu sizeToFit];
  [menu setFrameSize:NSMakeSize(std::clamp<CGFloat>(NSWidth(menu.frame) + 12, 126, 280), 22)];
  return menu;
}

NSButton *button(NSString *title) {
  NSButton *b = [SettingsButton buttonWithTitle:title target:nil action:nil];
  [b sizeToFit];
  [b setFrameSize:NSMakeSize(NSWidth(b.frame), 22)];
  return b;
}

NSButton *toggle(BOOL on) {
  NSButton *s = [SettingsCheck checkboxWithTitle:@"" target:nil action:nil];
  s.state = on;
  return s;
}

NSColorWell *well(NSColor *color) {
  NSColorWell *w = [[SettingsColor alloc] initWithFrame:NSMakeRect(0, 0, 52, 21)];
  w.bordered = NO;
  w.color = color;
  return w;
}

NSString *hex(NSColor *color) {
  NSColor *rgb = [color colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
  return [NSString stringWithFormat:@"#%02lX%02lX%02lX", lround(rgb.redComponent * 255),
      lround(rgb.greenComponent * 255), lround(rgb.blueComponent * 255)];
}
}

@interface SettingsCanvas : NSView
@end
@implementation SettingsCanvas
- (BOOL)isFlipped { return YES; }
@end

@interface SettingsForm : SettingsCanvas
@property BOOL pending;
@end
@implementation SettingsForm
@end

@interface ShortcutTable : NSTableView <NSTableViewDataSource, NSTableViewDelegate>
@end

@implementation ShortcutTable {
  NSArray<NSArray<NSString *> *> *_keys;
}

- (instancetype)initWithFrame:(NSRect)frame {
  self = [super initWithFrame:frame];
  if (!self) return nil;
  _keys = @[
    @[@"打开设置", @"⌘，"], @[@"全部保存（设置窗口）", @"⌘S"],
    @[@"打开文件", @"⌘O"], @[@"播放或暂停", @"空格"],
    @[@"查找歌曲", @"⌘F"], @[@"全选歌曲", @"⌘A"],
    @[@"播放焦点歌曲", @"Return / Enter"], @[@"移除选中歌曲", @"Delete"],
    @[@"切换列表与文件焦点", @"Tab"], @[@"上一行、下一行", @"↑ / ↓"],
    @[@"向上、向下翻页", @"Page Up / Page Down"], @[@"首行、末行", @"Home / End"],
    @[@"扩展歌曲选区", @"Shift ＋ 导航键"], @[@"重命名播放列表", @"F2"]
  ];
  self.identifier = @"ShortcutTable";
  self.style = NSTableViewStylePlain;
  self.usesAlternatingRowBackgroundColors = YES;
  self.gridStyleMask = NSTableViewSolidVerticalGridLineMask | NSTableViewSolidHorizontalGridLineMask;
  self.allowsColumnReordering = NO;
  self.rowHeight = 22;
  self.intercellSpacing = NSMakeSize(8, 0);
  self.columnAutoresizingStyle = NSTableViewLastColumnOnlyAutoresizingStyle;
  for (NSString *title in @[@"命令", @"应用内快捷键", @"全局快捷键"]) {
    NSTableColumn *column = [[NSTableColumn alloc] initWithIdentifier:title];
    column.title = title;
    column.editable = NO;
    column.width = self.numberOfColumns == 0 ? 174 : self.numberOfColumns == 1 ? 166 : 94;
    [self addTableColumn:column];
  }
  self.delegate = self;
  self.dataSource = self;
  return self;
}

- (NSInteger)numberOfRowsInTableView:(NSTableView *)table { return _keys.count; }

- (NSView *)tableView:(NSTableView *)table viewForTableColumn:(NSTableColumn *)column row:(NSInteger)row {
  NSTextField *field = [table makeViewWithIdentifier:column.identifier owner:nil];
  if (!field) {
    field = label(@"");
    field.identifier = column.identifier;
  }
  NSInteger index = [table columnWithIdentifier:column.identifier];
  field.stringValue = index < 2 ? _keys[row][index] : @"";
  return field;
}
@end

@interface SettingsBackground : SettingsCanvas
@end
@implementation SettingsBackground
- (void)drawRect:(NSRect)dirty {
  [NSColor.windowBackgroundColor setFill];
  NSRectFill(dirty);
}
@end

// 保留单选组的键盘和辅助功能语义。自绘页签的命中区是整块矩形。
@interface SettingsTabCell : NSButtonCell
@end
@implementation SettingsTabCell
- (NSCellHitResult)hitTestForEvent:(NSEvent *)event inRect:(NSRect)frame ofView:(NSView *)view {
  NSPoint point = [view convertPoint:event.locationInWindow fromView:nil];
  if (!NSPointInRect(point, frame)) return NSCellHitNone;
  return self.enabled ? NSCellHitContentArea | NSCellHitTrackableArea : NSCellHitContentArea;
}
@end

@interface SettingsTab : NSButton
@end
@implementation SettingsTab
+ (Class)cellClass { return SettingsTabCell.class; }
- (NSView *)hitTest:(NSPoint)point { return [super hitTest:point] ? self : nil; }
- (void)drawRect:(NSRect)dirty {
  if (self.state || self.highlighted) {
    [(self.state ? NSColor.controlAccentColor : NSColor.quaternaryLabelColor) setFill];
    NSRectFillUsingOperation(self.bounds, NSCompositingOperationSourceOver);
  }
}
@end

// 子页使用 NSTabView 管理，选中的页签与下方内容共用一条边框。
@interface SettingsPageTab : NSButton
@end
@implementation SettingsPageTab
+ (Class)cellClass { return SettingsTabCell.class; }
- (void)drawRect:(NSRect)dirty {
  NSRect rect = NSInsetRect(self.bounds, .5, .5);
  NSRectClip(self.bounds);
  if (!self.state) {
    rect.origin.y += 3;
    rect.size.height -= 3;
  }
  rect.size.height += 6;
  NSBezierPath *path = [NSBezierPath bezierPathWithRect:rect];
  [(self.state ? NSColor.controlBackgroundColor : self.highlighted ?
    NSColor.quaternaryLabelColor : NSColor.windowBackgroundColor) setFill];
  [path fill];
  [NSColor.separatorColor setStroke];
  [path stroke];
  if (!self.state) {
    [NSColor.separatorColor setFill];
    NSRectFillUsingOperation(NSMakeRect(0, NSHeight(self.bounds) - 1, NSWidth(self.bounds), 1), NSCompositingOperationSourceOver);
  }
  NSFont *font = [NSFont systemFontOfSize:13 weight:self.state ? NSFontWeightSemibold : NSFontWeightRegular];
  NSDictionary *style = @{NSFontAttributeName:font, NSForegroundColorAttributeName:NSColor.labelColor};
  NSSize text = [self.title sizeWithAttributes:style];
  [self.title drawAtPoint:NSMakePoint(round((NSWidth(self.bounds) - text.width) / 2),
      round((NSHeight(self.bounds) - text.height) / 2)) withAttributes:style];
}
@end

@implementation SettingsWindow {
  AppearanceSettings *_settings;
  NSURL *_data;
  BOOL _portable;
  NSMutableArray<SettingsTab *> *_tabs;
  NSTextField *_heading, *_status;
  NSScrollView *_scroll;
  NSTabView *_subtabs;
  SettingsCanvas *_book;
  NSMutableArray<SettingsPageTab *> *_pageButtons;
  SettingsCanvas *_root;
  SettingsForm *_form;
  NSBox *_box;
  SettingsCanvas *_group;
  CGFloat _margin, _used;
  BOOL _half;
  NSButton *_snap, *_slide;
  NSTextField *_alpha;
  NSArray<NSButton *> *_windowChecks;
  NSPopUpButton *_distance, *_interval, *_scale;
  CGFloat _y;
  NSInteger _subpage;
  NSPopUpButton *_skinPicker, *_fontPicker, *_sizePicker;
  NSImageView *_preview;
  NSTextField *_author;
  NSButton *_apply;
  NSString *_displayedSkin;
  NSPopUpButton *_modePicker, *_clockPicker;
  NSButton *_automatic, *_follow;
}

- (instancetype)initWithSettings:(AppearanceSettings *)settings data:(NSURL *)data portable:(BOOL)portable {
  NSWindow *window = [[SettingsFrame alloc] initWithContentRect:NSMakeRect(0, 0, width, height + titleHeight)
    styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskClosable
      backing:NSBackingStoreBuffered defer:NO];
  if (!(self = [super initWithWindow:window])) return nil;
  _settings = settings;
  _data = data;
  _portable = portable;
  window.title = @"千千静听设置";
  window.releasedWhenClosed = NO;
  window.delegate = self;
  window.opaque = YES;
  window.hasShadow = NO;
  window.backgroundColor = NSColor.windowBackgroundColor;
  window.contentView = [[SettingsBackground alloc] initWithFrame:window.contentView.bounds];
  SettingsTitleBar *bar = [SettingsTitleBar new];
  place(window.contentView, bar, 0, 0, width, titleHeight);
  NSButton *close = button(@"×");
  close.target = window;
  close.action = @selector(performClose:);
  close.accessibilityLabel = close.toolTip = @"关闭";
  close.identifier = @"titleClose";
  place(bar, close, width - 35, 3, 29, 22);
  _root = [SettingsCanvas new];
  _root.clipsToBounds = YES;
  place(window.contentView, _root, 0, titleHeight, width, height);
  [self buildWindow];
  [self applyAppearance];
  [self selectPage:[settings history:@"LastActivePage"].integerValue];
  [window center];
  return self;
}

- (void)buildWindow {
  NSView *root = _root;
  rule(root, sidebar - 1, 0, 1, height);
  place(root, label(@"设置分类", 15), 13, 8, 106, 22);
  // 使用原逻辑页号，移除页面后历史记录仍能定位。
  NSArray *pages = @[
    @[@1, @"常规", @"gearshape"], @[@2, @"播放", @"play.circle"],
    @[@3, @"快捷键", @"keyboard"], @[@4, @"视觉效果", @"waveform"],
    @[@5, @"播放列表", @"music.note.list"], @[@7, @"歌词秀", @"quote.bubble"],
    @[@8, @"歌词搜索", @"magnifyingglass"], @[@11, @"音频设备", @"speaker.wave.2"],
    @[@12, @"皮肤", @"paintpalette"], @[@13, @"全屏显示", @"rectangle.expand.vertical"]
  ];
  _tabs = [NSMutableArray new];
  CGFloat y = 36;
  for (NSArray *page in pages) {
    SettingsTab *tab = [[SettingsTab alloc] initWithFrame:NSZeroRect];
    tab.tag = [page[0] integerValue];
    tab.identifier = [NSString stringWithFormat:@"page.%ld", tab.tag];
    [tab setButtonType:NSButtonTypeRadio];
    tab.imagePosition = NSNoImage;
    tab.bordered = NO;
    tab.title = @"";
    tab.target = self;
    tab.action = @selector(navigate:);
    tab.accessibilityLabel = page[1];
    NSImage *image = [NSImage imageWithSystemSymbolName:page[2] accessibilityDescription:nil];
    NSImageView *icon = [NSImageView imageViewWithImage:image];
    icon.imageScaling = NSImageScaleProportionallyUpOrDown;
    place(tab, icon, 8, 6, 17, 17);
    place(tab, label(page[1], 13), 32, 5, 80, 20);
    place(root, tab, 6, y, sidebar - 12, 30);
    [_tabs addObject:tab];
    y += 32;
  }
  _heading = label(@"", 15);
  place(root, _heading, sidebar + inset, 8, 185, 22);
  rule(root, sidebar, height - 42, width - sidebar, 1);
  _status = label(@"", 12);
  place(root, _status, sidebar + inset, height - 30, width - sidebar - 208, 20);
  NSButton *save = button(@"全部保存");
  save.identifier = @"saveAll";
  save.target = self;
  save.action = @selector(saveAll:);
  save.keyEquivalent = @"s";
  save.keyEquivalentModifierMask = NSEventModifierFlagCommand;
  place(root, save, width - 182, height - 33, 88, 25);
  NSButton *close = button(@"关闭");
  close.target = self.window;
  close.action = @selector(performClose:);
  close.keyEquivalent = @"\033";
  place(root, close, width - 86, height - 33, 76, 25);
}

- (void)setSkins:(SkinController *)skins {
  _skins.windowOptionsChanged = nil;
  _skins = skins;
  skins.settingsWindow = self.window;
  __weak SettingsWindow *weakSelf = self;
  skins.windowOptionsChanged = ^{ [weakSelf syncWindowControls]; };
  [_scale selectItemWithTag:skins.skinScalePercent];
  if (_page == 2 || _page == 5 || _page == 12) [self reloadCategory];
}

- (void)navigate:(NSButton *)sender {
  if (sender.tag != _page) [self selectPage:sender.tag];
}

- (void)selectPage:(NSInteger)page {
  [self finishAlphaEditing];
  SettingsTab *active = _tabs.firstObject;
  for (SettingsTab *tab in _tabs) if (tab.tag == page) active = tab;
  for (SettingsTab *tab in _tabs) {
    BOOL selected = tab == active;
    tab.state = selected;
    NSColor *text = selected ? NSColor.alternateSelectedControlTextColor : NSColor.labelColor;
    ((NSImageView *)tab.subviews[0]).contentTintColor = selected ? text : NSColor.controlAccentColor;
    ((NSTextField *)tab.subviews[1]).textColor = text;
  }
  _page = active.tag;
  _heading.stringValue = active.accessibilityLabel;
  _subpage = 0;
  _subtabs.delegate = nil;
  if (!_subtabs) [_scroll removeFromSuperview];
  [_book removeFromSuperview];
  _book = nil;
  _pageButtons = nil;
  _subtabs = nil;
  [self clearPageControls];
  NSArray *titles = @{@1:@[@"通用", @"窗口"], @2:@[@"播放行为", @"声音"],
    @4:@[@"常规", @"频谱分析", @"示波显示"], @5:@[@"列表与标题", @"字体与颜色"],
    @7:@[@"常规", @"窗口歌词", @"桌面歌词"], @13:@[@"布局", @"全屏歌词", @"梦幻星空"]}[@(_page)];
  NSRect frame = NSMakeRect(sidebar + inset, 36, width - sidebar - 2 * inset, height - 85);
  if (titles) {
    _book = [[SettingsCanvas alloc] initWithFrame:frame];
    [_root addSubview:_book];
    NSBox *body = [NSBox new];
    body.boxType = NSBoxCustom;
    body.cornerRadius = 0;
    body.borderColor = NSColor.separatorColor;
    body.fillColor = NSColor.controlBackgroundColor;
    body.titlePosition = NSNoTitle;
    place(_book, body, 0, 26, NSWidth(frame), NSHeight(frame) - 26);
    _subtabs = [NSTabView new];
    _subtabs.identifier = @"subpages";
    _subtabs.tabViewType = NSNoTabsNoBorder;
    _subtabs.drawsBackground = NO;
    place(_book, _subtabs, 2, 31, NSWidth(frame) - 4, NSHeight(frame) - 34);
    _pageButtons = [NSMutableArray new];
    CGFloat x = 0;
    for (NSString *title in titles) {
      NSTabViewItem *item = [[NSTabViewItem alloc] initWithIdentifier:title];
      item.label = title;
      item.view = pageScroll();
      [_subtabs addTabViewItem:item];
      SettingsPageTab *tab = [[SettingsPageTab alloc] initWithFrame:NSZeroRect];
      [tab setButtonType:NSButtonTypeRadio];
      tab.bordered = NO;
      tab.title = title;
      tab.identifier = [@"subpage." stringByAppendingString:title];
      tab.tag = _pageButtons.count;
      tab.target = self;
      tab.action = @selector(changeTab:);
      CGFloat w = MAX(72u, title.length * 14 + 24);
      place(_book, tab, x, 0, w, 27);
      x += w + 2;
      [_pageButtons addObject:tab];
    }
    [_subtabs selectTabViewItemAtIndex:0];
    _subtabs.delegate = self;
    [self tabView:_subtabs didSelectTabViewItem:_subtabs.selectedTabViewItem];
  } else {
    _scroll = pageScroll();
    _scroll.frame = frame;
    [_root addSubview:_scroll];
    [self reloadPage];
  }
}

- (void)changeTab:(NSButton *)tab {
  [self finishAlphaEditing];
  if (tab.tag != _subpage) [_subtabs selectTabViewItemAtIndex:tab.tag];
}

- (void)tabView:(NSTabView *)tabView didSelectTabViewItem:(NSTabViewItem *)item {
  _subpage = [tabView indexOfTabViewItem:item];
  for (NSButton *tab in _pageButtons) tab.state = tab.tag == _subpage;
  // 每个子页首次打开时构建一次，保留控件和各自的滚动位置。
  _scroll = (NSScrollView *)item.view;
  _form = (SettingsForm *)_scroll.documentView;
  if (_form) [self status];
  else [self reloadPage];
}

- (void)reloadCategory {
  [self clearPageControls];
  for (NSTabViewItem *item in _subtabs.tabViewItems)
    ((NSScrollView *)item.view).documentView = nil;
  [self reloadPage];
}

- (void)rememberPage {
  if (_page != [_settings history:@"LastActivePage"].integerValue)
    [_settings saveValues:@{@"LastActivePage":@(_page)} inSection:@"Histroy"];
}

- (void)finishAlphaEditing {
  if (_alpha.currentEditor) [self.window makeFirstResponder:nil];
}

- (void)windowDidResignKey:(NSNotification *)note { [self finishAlphaEditing]; }

- (void)windowWillClose:(NSNotification *)note {
  [self finishAlphaEditing];
  [self rememberPage];
}

- (void)windowDidUpdate:(NSNotification *)note {
  if (!self.window.visible || !_skins) return;
  // 设置窗口保持打开时，菜单和主面板也能修改这些值。
  if ((_page == 5 || _page == 12) && ![_displayedSkin isEqual:_skins.selectedName]) {
    [self reloadCategory];
  } else if (_page == 2 && !_subpage) {
    Playback *player = _skins.playback;
    if (_modePicker.indexOfSelectedItem != player.mode) [_modePicker selectItemAtIndex:player.mode];
    if (_automatic.state != player.autoSwitch) _automatic.state = player.autoSwitch;
    if (_follow.state != player.playFollowCursor) _follow.state = player.playFollowCursor;
    if (_clockPicker.indexOfSelectedItem != !player.elapsed) [_clockPicker selectItemAtIndex:!player.elapsed];
  }
}

- (void)showError:(NSString *)text {
  _status.stringValue = text ?: @"";
  _status.textColor = NSColor.systemRedColor;
  _status.toolTip = text;
}

- (void)status {
  if (_settings.warning) return [self showError:_settings.warning];
  _status.stringValue = _form.pending ? @"灰色选项待接入" : @"";
  _status.toolTip = nil;
  _status.textColor = NSColor.secondaryLabelColor;
}

- (void)saveAll:(id)sender {
  [self finishAlphaEditing];
  if (_skins && ![_skins saveSession]) {
    [self showError:_settings.warning ?: @"无法保存播放列表，请检查目录权限。"];
    return;
  }
  [_settings saveValues:@{@"LastActivePage":@(_page)} inSection:@"Histroy"];
  [self status];
  if (!_settings.warning) _status.stringValue = _form.pending ? @"已保存当前设置，灰色选项待接入" : @"已保存当前设置";
}

- (void)applyAppearance {
  switch (_settings.mode) {
    case PlayerAppearanceLight: NSApp.appearance = [NSAppearance appearanceNamed:NSAppearanceNameAqua]; break;
    case PlayerAppearanceDark: NSApp.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua]; break;
    case PlayerAppearanceSystem: NSApp.appearance = nil; break;
  }
}

- (void)changeAppearance:(NSSegmentedControl *)sender {
  [_settings saveMode:static_cast<PlayerAppearance>(sender.selectedSegment)];
  [self applyAppearance];
  [self status];
}

- (void)openDataFolder:(NSButton *)sender {
  NSURL *folder = [sender.identifier isEqual:@"Skin"] ? [_data URLByAppendingPathComponent:@"Skin"] : _data;
  NSError *error = nil;
  if (![NSFileManager.defaultManager createDirectoryAtURL:folder withIntermediateDirectories:YES
                                             attributes:nil error:&error]) {
    [self.window presentError:error];
  } else if (![NSWorkspace.sharedWorkspace openURL:folder]) {
    [self showError:@"无法在访达中打开目录。"];
  }
}

// 表单按行向下布局，超出窗口的内容保留原生滚动和键盘导航。
- (void)group:(NSString *)title {
  if (_y) _y += 5;
  _box = [NSBox new];
  _box.boxType = NSBoxCustom;
  _box.fillColor = NSColor.clearColor;
  _box.borderColor = NSColor.separatorColor;
  _box.cornerRadius = 0;
  _box.title = title;
  _box.titlePosition = NSNoTitle;
  _box.titleFont = [NSFont systemFontOfSize:13 weight:NSFontWeightSemibold];
  _box.contentViewMargins = NSZeroSize;
  _group = [SettingsCanvas new];
  _box.contentView = _group;
  place(_form, _box, _margin, _y + 10, formWidth, 19);
  NSTextField *caption = label([NSString stringWithFormat:@" %@ ", title], 13, NSFontWeightSemibold);
  caption.drawsBackground = YES;
  caption.backgroundColor = _subtabs ? NSColor.controlBackgroundColor : NSColor.windowBackgroundColor;
  place(_form, caption, _margin + 10, _y, NSWidth(caption.frame) + 2, 20);
  _y += 29;
  _used = 0;
  _half = NO;
}

- (void)row:(NSString *)title control:(NSControl *)control action:(SEL)action {
  BOOL check = [control isKindOfClass:SettingsCheck.class];
  if (check) {
    ((NSButton *)control).title = title;
    [control sizeToFit];
    [control setFrameSize:NSMakeSize(NSWidth(control.frame) + 6, 22)];
  }
  CGFloat w = NSWidth(control.frame), h = NSHeight(control.frame);
  BOOL inlineLabel = control == _alpha || control == _scale || [control isKindOfClass:SettingsModes.class];
  BOOL compact = (check && w < formWidth / 2 - 24) || [control isKindOfClass:NSColorWell.class] ||
                 inlineLabel;
  BOOL right = compact && _half;
  _half = compact && !right;
  if (!right) {
    _used += rowHeight;
    _y += rowHeight;
    [_box setFrameSize:NSMakeSize(formWidth, 19 + _used)];
  }
  CGFloat y = 10 + _used - rowHeight;
  CGFloat x = 10 + (right ? floor(formWidth / 2) : 0);
  if (control == _scale) x = 280;
  CGFloat span = (compact ? floor(formWidth / 2) : formWidth) - 22;
  NSTextField *name = nil;
  if (!check) {
    name = label(title);
    name.toolTip = title;
    CGFloat labelWidth = inlineLabel ? ceil(NSWidth(name.frame)) : span - w - 8;
    place(_group, name, x, y + 3, labelWidth, 20);
    x += labelWidth + 8;
  }
  place(_group, control, x, y + floor((rowHeight - h) / 2), w, h);
  control.accessibilityLabel = title;
  control.target = self;
  control.action = action;
  BOOL readOnly = [control isKindOfClass:NSTextField.class] && !((NSTextField *)control).editable;
  if (!action && !readOnly) {
    _form.pending = YES;
    control.enabled = NO;
    name.textColor = NSColor.secondaryLabelColor;
    NSString *help = @"尚未接入";
    if ([control isKindOfClass:NSPopUpButton.class])
      help = [help stringByAppendingFormat:@"。可选项有%@", [((NSPopUpButton *)control).itemTitles componentsJoinedByString:@"、"]];
    control.toolTip = name.toolTip = help;
  }
}

- (void)pending:(NSString *)title on:(BOOL)on {
  [self row:title control:toggle(on) action:nullptr];
}

- (void)option:(NSString *)title values:(NSArray *)values index:(NSInteger)index {
  [self row:title control:choices(values, index) action:nullptr];
}

- (void)pendingText:(NSString *)title value:(NSString *)value {
  NSTextField *text = [NSTextField textFieldWithString:value];
  [text setFrameSize:NSMakeSize(205, 23)];
  [self row:title control:text action:nullptr];
}

- (void)note:(NSString *)text {
  NSTextField *hint = label(text, 12);
  hint.textColor = NSColor.secondaryLabelColor;
  hint.toolTip = text;
  place(_form, hint, _margin + 3, _y + 4, formWidth - 6, 20);
  _y += 22;
}

- (void)general {
  if (_subpage) {
    [self group:@"吸附与外观"];
    NSInteger snap = _settings.snapOption;
    _snap = toggle((snap & 0x10000) != 0);
    _snap.identifier = @"SnapEnabled";
    [self row:@"窗口靠近时自动吸附" control:_snap action:@selector(changeSnap:)];
    NSMutableArray *distances = [NSMutableArray new];
    for (int i = 1; i <= 100; ++i) [distances addObject:@(i).stringValue];
    _distance = choices(distances, (snap & 0xffff) - 1);
    _distance.identifier = @"SnapDistance";
    _distance.enabled = _snap.state;
    [self row:@"吸附距离（逻辑点）" control:_distance action:@selector(changeSnap:)];
    _alpha = [NSTextField textFieldWithString:@""];
    _alpha.identifier = @"AlphaPercent";
    _alpha.bezeled = NO;
    _alpha.bordered = YES;
    _alpha.focusRingType = NSFocusRingTypeNone;
    _alpha.alignment = NSTextAlignmentCenter;
    _alpha.usesSingleLineMode = YES;
    _alpha.cell.sendsActionOnEndEditing = YES;
    _alpha.toolTip = @"输入 0 至 90 的整数，0 表示不透明";
    [_alpha setFrameSize:NSMakeSize(52, 22)];
    [self row:@"窗口透明度（％）" control:_alpha action:@selector(changeAlpha:)];
    NSArray *names = @[@"激活时不透明", @"主窗口", @"迷你窗口", @"歌词窗口", @"迷你歌词窗口"];
    NSArray *keys = @[@"OpaqueWhenActive", @"TopMost", @"TopMost2", @"LyricTopMost", @"LyricTopMost2"];
    NSMutableArray *checks = [NSMutableArray new];
    for (NSUInteger i = 0; i < keys.count; ++i) {
      if (i == 1) [self group:@"置顶"];
      NSButton *box = toggle(NO);
      box.identifier = keys[i];
      [self row:names[i] control:box action:@selector(changeWindowCheck:)];
      [checks addObject:box];
    }
    _windowChecks = checks;
    [self syncWindowControls];
    return;
  }
  [self group:@"外观与启动"];
  NSSegmentedControl *appearance = [SettingsModes segmentedControlWithLabels:
    @[@"跟随系统", @"浅色", @"深色"] trackingMode:NSSegmentSwitchTrackingSelectOne
    target:self action:@selector(changeAppearance:)];
  appearance.identifier = @"MacAppearance";
  appearance.selectedSegment = _settings.mode;
  for (NSInteger i = 0; i < 3; ++i) [appearance setWidth:64 forSegment:i];
  [appearance setFrameSize:NSMakeSize(192, 22)];
  [self row:@"系统主题" control:appearance action:@selector(changeAppearance:)];
  _scale = [[SettingsPopup alloc] initWithFrame:NSMakeRect(0, 0, 116, 22) pullsDown:NO];
  _scale.identifier = @"SkinScale";
  for (NSNumber *value in SkinController.skinScaleOptions) {
    [_scale addItemWithTitle:[value.stringValue stringByAppendingString:@"％"]];
    _scale.lastItem.tag = value.integerValue;
  }
  [_scale selectItemWithTag:_skins ? _skins.skinScalePercent : 100];
  [self row:@"皮肤缩放" control:_scale action:@selector(changeScale:)];
  NSButton *minimize = toggle([[_settings valuesInSection:@"General"][@"StartupMinimize"] boolValue]);
  minimize.identifier = @"StartupMinimize";
  [self row:@"启动后最小化" control:minimize action:@selector(changeOption:)];
  NSButton *tray = toggle(_settings.trayIcon);
  tray.identifier = @"TrayIcon";
  [self row:@"在菜单栏显示播放器图标" control:tray action:@selector(changeOption:)];
  [self group:@"信息与提示"];
  NSInteger slide = _settings.titleSlideOption;
  _slide = toggle((slide & 0x10000) != 0);
  _slide.identifier = @"TitleSlideEnabled";
  [self row:@"主面板自动切换歌曲信息" control:_slide action:@selector(changeSlide:)];
  NSMutableArray *seconds = [NSMutableArray new];
  for (int i = 1; i <= 100; ++i) [seconds addObject:@(i).stringValue];
  _interval = choices(seconds, (slide & 0xffff) - 1);
  _interval.identifier = @"TitleSlideInterval";
  _interval.enabled = _slide.state;
  [self row:@"切换间隔（秒）" control:_interval action:@selector(changeSlide:)];
  [self pending:@"在工具提示中显示快捷键" on:YES];
  [self pending:@"显示菜单命令提示" on:YES];
  [self group:@"数据目录"];
  [self row:_portable ? @"绿色版" : @"标准版" control:button(@"在访达中显示") action:@selector(openDataFolder:)];
  [self note:_data.path];
  NSTextField *path = (NSTextField *)_form.subviews.lastObject;
  path.lineBreakMode = NSLineBreakByTruncatingMiddle;
  path.selectable = YES;
}

- (void)playbackPage {
  if (_subpage) {
    [self group:@"文件读取"];
    [self pendingText:@"全文件缓冲（KB）" value:@"16"];
    [self group:@"回放增益"];
    [self pending:@"使用回放增益调节不同歌曲的音量" on:NO];
    [self pending:@"自动扫描缺少增益信息的文件" on:NO];
    [self pending:@"扫描时跳过已有增益信息的文件" on:NO];
    [self pendingText:@"扫描线程数" value:@"2"];
    [self group:@"均衡器"];
    [self pending:@"启用十段均衡器" on:NO];
    [self option:@"均衡器预设" values:@[@"平直", @"自定义"] index:0];
    [self pendingText:@"前置放大（dB）" value:@"0"];
    [self pendingText:@"左右声道平衡" value:@"0"];
    [self pending:@"环绕音效" on:NO];
    return;
  }
  [self group:@"启动与续播"];
  [self pending:@"启动时自动播放" on:NO];
  [self pending:@"继续上次的播放进度" on:NO];
  [self group:@"播放顺序"];
  Playback *player = _skins.playback;
  NSPopUpButton *mode = choices(@[@"单曲播放", @"单曲循环", @"顺序播放", @"循环播放", @"随机播放"],
    player ? player.mode : 2);
  _modePicker = mode;
  mode.identifier = @"PlayMode";
  [self row:@"播放模式" control:mode action:player ? @selector(changeOption:) : nullptr];
  NSButton *automatic = toggle(player.autoSwitch);
  _automatic = automatic;
  automatic.identifier = @"AutoSwitchList";
  [self row:@"自动切换列表" control:automatic action:player ? @selector(changeOption:) : nullptr];
  _follow = toggle(player.playFollowCursor);
  _follow.identifier = @"PlayFollowCursor";
  [self row:@"播放跟随光标" control:_follow action:player ? @selector(changeOption:) : nullptr];
  [self pending:@"遇到错误时停止连续播放" on:NO];
  [self pendingText:@"连续播放间隔（秒）" value:@"0"];
  [self group:@"时间显示"];
  NSPopUpButton *clock = choices(@[@"已播放时间", @"剩余时间"], player && !player.elapsed);
  _clockPicker = clock;
  clock.identifier = @"ShowElapsedTime";
  [self row:@"主面板时间" control:clock action:player ? @selector(changeOption:) : nullptr];
}

- (void)syncWindowControls {
  if (!_alpha) return;
  if (!_alpha.currentEditor) _alpha.integerValue = [_skins windowOption:@"AlphaPercent"];
  for (NSButton *box in _windowChecks) box.state = [_skins windowOption:box.identifier];
}

- (void)changeScale:(NSPopUpButton *)sender {
  _skins.skinScalePercent = sender.selectedTag;
  [self status];
}

- (void)changeAlpha:(NSTextField *)field {
  NSScanner *scanner = [NSScanner scannerWithString:
    [field.stringValue stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet]];
  NSInteger value;
  if ([scanner scanInteger:&value] && scanner.isAtEnd)
    [_skins setWindowOption:@"AlphaPercent" value:value];
  field.integerValue = [_skins windowOption:@"AlphaPercent"];
  [self status];
}

- (void)changeWindowCheck:(NSButton *)box {
  [self finishAlphaEditing];
  [_skins setWindowOption:box.identifier value:box.state];
  [self status];
}

- (void)changeSlide:(NSControl *)sender {
  NSInteger value = (_slide.state ? 0x10000 : 0) | (_interval.indexOfSelectedItem + 1);
  if (![_settings saveValues:@{@"TitleSlideInterval":@(value)} inSection:@"General"]) {
    [self reloadPage];
    return;
  }
  _interval.enabled = _slide.state;
  _skins.playback.titleSlideOption = value;
  [self status];
}

- (void)changeSnap:(NSControl *)sender {
  NSInteger value = (_snap.state ? 0x10000 : 0) | (_distance.indexOfSelectedItem + 1);
  if (![_settings saveValues:@{@"Snap_Windows":@(value)} inSection:@"General"]) {
    [self reloadPage];
    return;
  }
  _distance.enabled = _snap.state;
  [self status];
}

- (void)changeOption:(NSControl *)control {
  NSString *key = control.identifier;
  if ([key isEqual:@"PlayMode"]) {
    [_skins selectMode:((NSPopUpButton *)control).indexOfSelectedItem];
  } else if ([key isEqual:@"AutoSwitchList"]) {
    _skins.playback.autoSwitch = ((NSButton *)control).state;
  } else if ([key isEqual:@"PlayFollowCursor"]) {
    _skins.playback.playFollowCursor = ((NSButton *)control).state;
  } else if ([key isEqual:@"ShowElapsedTime"]) {
    _skins.playback.elapsed = ((NSPopUpButton *)control).indexOfSelectedItem == 0;
    [_settings savePlayerValue:_skins.playback.elapsed field:key];
    [_skins.playback update:(SkinPanel *)_skins.window.contentView];
  } else {
    NSString *section = ([key isEqual:@"StartupMinimize"] || [key isEqual:@"TrayIcon"]) ? @"General" : @"PlayList";
    if ([_settings saveValues:@{key:@(((NSButton *)control).state)} inSection:section]) {
      if ([section isEqual:@"PlayList"]) [_skins.playlistView refreshStyle];
      if ([key isEqual:@"TrayIcon"] && _showTrayIcon) _showTrayIcon(((NSButton *)control).state);
    } else [self reloadPage];
  }
  [self status];
}

- (void)shortcuts {
  NSScrollView *scroll = [NSScrollView new];
  scroll.hasVerticalScroller = YES;
  scroll.borderType = NSLineBorder;
  place(_form, scroll, _margin, 0, formWidth, 268);
  ShortcutTable *table = [[ShortcutTable alloc] initWithFrame:NSMakeRect(0, 0, scroll.contentSize.width, 0)];
  scroll.documentView = table;
  [table sizeLastColumnToFit];
  _y = NSHeight(scroll.frame);
  [self group:@"自定义按键"];
  [self pending:@"启用全局快捷键" on:NO];
  [self pending:@"响应媒体键" on:NO];
  [self row:@"应用内快捷键" control:button(@"录制按键") action:nullptr];
  [self row:@"全局快捷键" control:button(@"录制按键") action:nullptr];
}

- (void)visual {
  if (_subpage == 1) {
    [self group:@"频谱分析"];
    [self pending:@"使用较粗的频带" on:YES];
    [self row:@"配色方案" control:button(@"选择方案…") action:nullptr];
    for (NSString *name in @[@"高峰", @"顶端", @"中间", @"底端"])
      [self row:name control:well(NSColor.controlAccentColor) action:nullptr];
  } else if (_subpage == 2) {
    [self group:@"示波显示"];
    [self row:@"波形颜色" control:well(NSColor.controlAccentColor) action:nullptr];
    [self pending:@"波形逐渐消逝" on:YES];
    [self pendingText:@"消逝速度" value:@"3"];
  } else {
    [self group:@"主面板"];
    [self option:@"视觉效果" values:@[@"不显示", @"梦幻星空", @"频谱分析", @"示波显示", @"专辑封面"] index:2];
    [self pendingText:@"每秒帧数" value:@"25"];
    [self pending:@"单击切换视觉效果" on:YES];
    [self pending:@"双击进入全屏" on:NO];
    [self group:@"文字显示"];
    [self row:@"字体" control:button(@"选择字体…") action:nullptr];
    [self row:@"颜色" control:well(NSColor.labelColor) action:nullptr];
    [self row:@"配置文件" control:button(@"管理方案…") action:nullptr];
  }
}

- (void)playlist {
  if (_subpage) {
    PlaylistView *view = _skins.playlistView;
    [self group:@"当前皮肤的列表字体"];
    NSArray *families = [NSFontManager.sharedFontManager.availableFontFamilies
      sortedArrayUsingSelector:@selector(localizedStandardCompare:)];
    _fontPicker = choices([@[@"系统字体"] arrayByAddingObjectsFromArray:families], 0);
    _fontPicker.identifier = @"FontFamily";
    NSString *family = view.listFont.familyName;
    if (family && [families containsObject:family]) [_fontPicker selectItemWithTitle:family];
    [_fontPicker setFrameSize:NSMakeSize(230, 22)];
    [self row:@"字体" control:_fontPicker action:view ? @selector(changeStyle:) : nullptr];
    NSMutableArray *sizes = [NSMutableArray new];
    for (int i = 9; i <= 22; ++i) [sizes addObject:[NSString stringWithFormat:@"%d", i]];
    _sizePicker = choices(sizes, view ? lround(view.listFont.pointSize) - 9 : 3);
    _sizePicker.identifier = @"FontSize";
    [self row:@"字号" control:_sizePicker action:view ? @selector(changeStyle:) : nullptr];
    [self group:@"当前皮肤的列表颜色"];
    NSArray *names = @[@"标题", @"高亮", @"序号", @"时长", @"背景", @"交替背景", @"选中背景"];
    NSArray *keys = @[@"Text", @"Hilight", @"Number", @"Duration", @"Bkgnd", @"Bkgnd2", @"Select"];
    for (NSUInteger i = 0; i < keys.count; ++i) {
      NSString *field = [@"Color_" stringByAppendingString:keys[i]];
      NSColorWell *w = well(view.listColors[field] ?: NSColor.controlAccentColor);
      w.identifier = field;
      [self row:names[i] control:w action:view ? @selector(changeStyle:) : nullptr];
    }
    [self note:@"字体和颜色随皮肤保存。高亮用于当前列表和播放曲目，选中背景为单色。"];
    return;
  }
  NSDictionary *options = [_settings valuesInSection:@"PlayList"];
  [self group:@"列表操作"];
  NSButton *drag = toggle(![options[@"EnableDragDrop"] isEqual:@"0"]);
  drag.identifier = @"EnableDragDrop";
  [self row:@"允许在列表内拖动曲目排序" control:drag action:@selector(changeOption:)];
  [self pending:@"悬停时提示文件信息" on:YES];
  [self option:@"读取文件信息" values:@[@"显示时", @"添加时", @"播放时"] index:1];
  [self pending:@"缓存已读取的文件信息" on:YES];
  [self pending:@"加载时忽略不存在的文件" on:NO];
  [self group:@"标题格式"];
  NSButton *numbers = toggle(![options[@"TitleNumber"] isEqual:@"0"]);
  numbers.identifier = @"TitleNumber";
  [self row:@"显示歌曲序号" control:numbers action:@selector(changeOption:)];
  [self pending:@"优先使用标签格式" on:YES];
  [self pendingText:@"有标签时的格式" value:@"%A - %T"];
  [self pendingText:@"默认格式" value:@"%F"];
  [self note:@"%A 艺术家　%T 标题　%L 专辑　%F 文件名　%E 扩展名　%P 上级目录"];
}

- (void)changeStyle:(NSControl *)sender {
  if (![_displayedSkin isEqual:_skins.selectedName] || sender.window != self.window) return;
  NSString *field = @"Font";
  NSString *value;
  if ([sender isKindOfClass:NSColorWell.class]) {
    field = sender.identifier;
    value = hex(((NSColorWell *)sender).color);
  } else {
    NSString *family = _fontPicker.indexOfSelectedItem ? _fontPicker.titleOfSelectedItem : @"";
    value = [NSString stringWithFormat:@"-%@,0,0,0,400,0,0,0,0,0,0,0,0,%@", _sizePicker.titleOfSelectedItem, family];
  }
  NSString *file = _displayedSkin.length ? [_displayedSkin stringByAppendingString:@".xml"] : @"Default.xml";
  NSURL *folder = [_data URLByAppendingPathComponent:@"Skin"];
  AppearanceSettings *layout = [[AppearanceSettings alloc] initWithFile:[folder URLByAppendingPathComponent:file]];
  if ([layout saveValues:@{field:value} inSection:@"PlayList"]) {
    [_skins.playlistView refreshStyle];
    [self status];
  } else {
    [self reloadPage];
    [self showError:layout.warning];
  }
}

- (void)lyricStyle:(BOOL)fullscreen {
  [self group:fullscreen ? @"全屏歌词" : @"窗口歌词"];
  [self option:@"滚动模式" values:@[@"垂直滚动", @"水平滚动", @"逐行显示"] index:0];
  [self option:@"文字对齐" values:@[@"居左", @"居中", @"居右"] index:1];
  [self pendingText:@"行距（逻辑点）" value:@"4"];
  [self pending:@"卡拉 OK 逐字高亮" on:YES];
  [self pending:@"背景透明" on:NO];
  if (!fullscreen) [self pending:@"皮肤同时透明" on:NO];
  [self pending:fullscreen ? @"根据歌词宽度自动调整字号" : @"根据歌词宽度自动调整窗口" on:NO];
  if (!fullscreen) [self pending:@"只在垂直滚动时调整" on:YES];
  [self group:fullscreen ? @"全屏字体与配色" : @"当前皮肤的字体与配色"];
  [self row:@"字体" control:button(@"选择字体…") action:nullptr];
  [self row:@"普通文字" control:well(NSColor.labelColor) action:nullptr];
  [self row:@"高亮文字" control:well(NSColor.controlAccentColor) action:nullptr];
  [self row:@"背景" control:well(NSColor.windowBackgroundColor) action:nullptr];
  if (!fullscreen) [self row:@"配置文件" control:button(@"管理方案…") action:nullptr];
}

- (void)lyrics {
  if (_subpage == 1) return [self lyricStyle:NO];
  if (_subpage == 2) {
    [self group:@"显示与交互"];
    [self option:@"歌词行数" values:@[@"单行", @"双行"] index:1];
    [self option:@"文字对齐" values:@[@"居左", @"居中", @"居右"] index:1];
    for (NSString *name in @[@"置顶", @"锁定桌面歌词", @"关闭时自动解锁", @"自动调整宽度", @"卡拉 OK 逐字高亮",
                              @"平滑字体", @"显示背景", @"背景透明"])
      [self pending:name on:NO];
    [self group:@"字体与配色"];
    [self row:@"预设方案" control:button(@"选择方案…") action:nullptr];
    [self row:@"字体" control:button(@"选择字体…") action:nullptr];
    [self pending:@"启用描边" on:YES];
    [self pending:@"启用阴影" on:YES];
    for (NSString *name in @[@"未播放渐变", @"已播放渐变", @"背景颜色", @"描边颜色", @"阴影颜色"])
      [self row:name control:well(NSColor.controlAccentColor) action:nullptr];
    [self pendingText:@"文字不透明度（％）" value:@"100"];
    [self pendingText:@"背景不透明度（％）" value:@"50"];
    return;
  }
  [self group:@"加载与显示"];
  [self pending:@"播放时自动加载歌词" on:YES];
  [self pending:@"忽略歌曲内嵌歌词" on:NO];
  [self pending:@"去掉行首和行尾的空格" on:YES];
  [self pending:@"根据有无歌词自动显示或隐藏歌词窗口" on:NO];
  [self pending:@"拖动歌词定位播放" on:YES];
  [self pending:@"使用滚轮调整歌词时间" on:NO];
  [self group:@"编辑与保存"];
  [self option:@"修改歌词后" values:@[@"不保存", @"提示", @"自动保存"] index:1];
  [self pending:@"按行压缩保存" on:NO];
  [self pending:@"歌词标签后换行" on:YES];
  [self pending:@"自动将歌词嵌入音频文件" on:NO];
}

- (void)localSearch {
  [self group:@"本地歌词来源"];
  [self pending:@"优先匹配已关联的歌词" on:YES];
  [self pending:@"查找与歌曲同名的本地歌词" on:YES];
  [self row:@"歌词关联" control:button(@"管理关联…") action:nullptr];
  [self group:@"搜索目录"];
  [self row:@"目录" control:button(@"添加文件夹…") action:nullptr];
  [self pending:@"包括子目录" on:NO];
  [self row:@"搜索顺序" control:choices(@[@"上移", @"下移"], 0) action:nullptr];
  [self row:@"选中的目录" control:button(@"移除目录") action:nullptr];
}

- (void)device {
  [self group:@"音频输出"];
  [self option:@"输出设备" values:@[@"跟随系统默认设备"] index:0];
  [self pendingText:@"缓冲长度（毫秒）" value:@"1000"];
  [self note:@"当前跟随系统默认输出。正在使用的设备断开时，播放器会请求暂停。"];
  [self group:@"音频处理"];
  [self option:@"PCM 模式" values:@[@"原始模式", @"高精度处理", @"不处理 PCM"] index:0];
  [self option:@"输出位深" values:@[@"自动", @"16 位", @"24 位", @"32 位"] index:0];
  [self pending:@"启用采样频率转换" on:NO];
  [self option:@"采样频率" values:@[@"44.1 kHz", @"48 kHz", @"88.2 kHz", @"96 kHz", @"192 kHz"] index:0];
  [self option:@"重采样模式" values:@[@"快速", @"高质量"] index:1];
  [self pending:@"启用抖动处理" on:NO];
}

- (void)skin {
  [self group:@"本地皮肤"];
  NSArray<NSMenuItem *> *items = _skins.skinMenu.itemArray;
  _skinPicker = choices(@[], -1);
  for (NSMenuItem *item in items) {
    [_skinPicker.menu addItemWithTitle:item.title action:nil keyEquivalent:@""].representedObject = item.representedObject;
    if (item.state) [_skinPicker selectItem:_skinPicker.lastItem];
  }
  [_skinPicker setFrameSize:NSMakeSize(300, 22)];
  _skinPicker.identifier = @"PackageName";
  [self row:@"选择皮肤" control:_skinPicker action:items.count ? @selector(preview:) : nullptr];
  NSButton *folder = button(@"在访达中显示");
  folder.identifier = @"Skin";
  [self row:@"皮肤目录" control:folder action:@selector(openDataFolder:)];
  [self group:@"主面板预览"];
  _preview = [NSImageView new];
  _preview.imageScaling = NSImageScaleProportionallyDown;
  [_box setFrameSize:NSMakeSize(formWidth, 19 + 195)];
  place(_group, _preview, 12, 8, formWidth - 24, 190);
  _y += 195;
  _author = label(@"");
  _author.textColor = NSColor.secondaryLabelColor;
  place(_form, _author, _margin + 4, _y + 10, formWidth - 116, 21);
  _apply = button(@"应用皮肤");
  _apply.identifier = @"applySkin";
  _apply.target = self;
  _apply.action = @selector(applySkin:);
  place(_form, _apply, _margin + formWidth - 100, _y + 6, 100, 26);
  _y += 34;
  [self preview:nil];
}

- (void)preview:(id)sender {
  NSString *name = _skinPicker.selectedItem.representedObject;
  SkinPanel *panel = [_skins previewSkin:name];
  _preview.image = nil;
  _apply.enabled = panel && ![name isEqual:_skins.selectedName];
  if (!panel) {
    _author.stringValue = @"无法读取此皮肤，已保留当前皮肤。";
    return;
  }
  NSBitmapImageRep *rep = [panel bitmapImageRepForCachingDisplayInRect:panel.bounds];
  [panel cacheDisplayInRect:panel.bounds toBitmapImageRep:rep];
  NSImage *image = [[NSImage alloc] initWithSize:panel.bounds.size];
  [image addRepresentation:rep];
  _preview.image = image;
  _author.stringValue = panel.author.length ? [@"作者　" stringByAppendingString:panel.author] : @"未注明作者";
}

- (void)applySkin:(id)sender {
  if (![_skins selectSkin:_skinPicker.selectedItem.representedObject]) {
    [self showError:@"皮肤加载失败，已保留当前皮肤。"];
    return;
  }
  [self reloadPage];
}

- (void)fullscreen {
  if (_subpage == 1) return [self lyricStyle:YES];
  if (_subpage == 2) {
    [self group:@"梦幻星空"];
    [self option:@"内部分辨率" values:@[@"经典（最高 320 × 240）", @"800 × 800", @"自定义"] index:0];
    [self pendingText:@"自定义宽度" value:@"800"];
    [self pendingText:@"自定义高度" value:@"800"];
    [self option:@"填充方式" values:@[@"拉伸", @"居中裁剪"] index:0];
    [self pendingText:@"全屏每秒帧数" value:@"25"];
    return;
  }
  [self group:@"全屏显示"];
  [self option:@"显示器" values:@[@"当前显示器", @"主显示器"] index:0];
  [self option:@"显示内容" values:@[@"歌词", @"视觉效果", @"歌词与视觉同屏"] index:2];
  [self pending:@"对所有视觉效果使用统一布局" on:NO];
  [self option:@"视觉效果" values:@[@"梦幻星空", @"频谱分析", @"示波显示", @"专辑封面"] index:0];
  [self option:@"歌词位置" values:@[@"上方", @"下方", @"左侧", @"右侧"] index:1];
  [self pendingText:@"歌词占比（％）" value:@"20"];
  [self group:@"背景"];
  [self pending:@"使用桌面背景" on:NO];
  [self row:@"无封面时使用的图片" control:button(@"选择图片…") action:nullptr];
  [self pendingText:@"封面透明度（％）" value:@"60"];
}

- (void)clearPageControls {
  _alpha = nil;
  _scale = nil;
  _windowChecks = nil;
  _slide = nil;
  _interval = nil;
  _snap = nil;
  _distance = nil;
  _modePicker = _clockPicker = nil;
  _automatic = _follow = nil;
  _skinPicker = _fontPicker = _sizePicker = nil;
  _preview = nil;
  _author = nil;
  _apply = nil;
}

- (void)reloadPage {
  _displayedSkin = _skins.selectedName;
  _form = [SettingsForm new];
  _margin = MAX(0, floor((_scroll.contentSize.width - formWidth) / 2));
  _y = 0;
  switch (_page) {
    case 1: [self general]; break;
    case 2: [self playbackPage]; break;
    case 3: [self shortcuts]; break;
    case 4: [self visual]; break;
    case 5: [self playlist]; break;
    case 7: [self lyrics]; break;
    case 8: [self localSearch]; break;
    case 11: [self device]; break;
    case 12: [self skin]; break;
    case 13: [self fullscreen]; break;
  }
  [_form setFrameSize:NSMakeSize(_scroll.contentSize.width, _y + 6)];
  _scroll.documentView = _form;
  [_form scrollPoint:NSZeroPoint];
  [self.window recalculateKeyViewLoop];
  [self status];
}
@end
