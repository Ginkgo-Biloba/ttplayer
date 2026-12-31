#import "SettingsControls.h"
#import "VisualController.h"
#import "SettingsWindow.h"
#import "AppearanceSettings.h"
#import "Playback.h"
#import "PlaylistView.h"
#import "SkinController.h"
#import "SkinPanel.h"
#import "FontResolver.h"
#import <CoreAudio/CoreAudio.h>
#include <algorithm>
#include <cmath>

namespace {
constexpr CGFloat width = 646, height = 474, sidebar = 128, titleHeight = 28;
constexpr CGFloat inset = 10, formWidth = width - sidebar - 2 * inset - 16;
constexpr CGFloat rowHeight = 25;
constexpr CGFloat visualTabsTop = 132, visualTabsHeight = 130;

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

NSArray<NSArray<NSString *> *> *outputInfoForDevice(AudioOutput *output) {
  AudioDeviceID device = output.deviceID;
  if (device == kAudioObjectUnknown)
    return @[
      @[@"设备名称", @"所选输出设备不可用"],
      @[@"设备 UID", output.uid ?: @"—"],
      @[@"标称采样率", @"—"],
      @[@"输出声道", @"—"],
      @[@"缓冲帧数", @"—"],
      @[@"设备状态", @"不可用"]
    ];
  UInt32 size = 0;
  CFStringRef cfName = nullptr;
  size = sizeof(cfName);
  const AudioObjectPropertyAddress name = {
    kAudioObjectPropertyName, kAudioObjectPropertyScopeGlobal,
    kAudioObjectPropertyElementMain
  };
  NSString *deviceName = @"未命名设备";
  if (AudioObjectGetPropertyData(device, &name, 0, nullptr, &size, &cfName) == noErr && cfName) {
    deviceName = [(__bridge NSString *)cfName copy];
    CFRelease(cfName);
  }
  int rate = output.sampleRate;
  UInt32 channels = 0;
  size = 0;
  const AudioObjectPropertyAddress streams = {
    kAudioDevicePropertyStreamConfiguration, kAudioDevicePropertyScopeOutput,
    kAudioObjectPropertyElementMain
  };
  if (AudioObjectGetPropertyDataSize(device, &streams, 0, nullptr, &size) == noErr && size) {
    NSMutableData *data = [NSMutableData dataWithLength:size];
    if (AudioObjectGetPropertyData(device, &streams, 0, nullptr, &size, data.mutableBytes) == noErr) {
      auto *list = static_cast<AudioBufferList *>(data.mutableBytes);
      for (UInt32 index = 0; index < list->mNumberBuffers; ++index)
        channels += list->mBuffers[index].mNumberChannels;
    }
  }
  UInt32 frames = 0;
  size = sizeof(frames);
  const AudioObjectPropertyAddress buffer = {
    kAudioDevicePropertyBufferFrameSize, kAudioDevicePropertyScopeOutput,
    kAudioObjectPropertyElementMain
  };
  if (AudioObjectGetPropertyData(device, &buffer, 0, nullptr, &size, &frames) != noErr)
    frames = 0;
  return @[
    @[@"设备名称", deviceName],
    @[@"设备 UID", output.uid ?: @"—"],
    @[@"标称采样率", rate > 0 ? [NSString stringWithFormat:@"%d Hz", rate] : @"—"],
    @[@"输出声道", channels ? [NSString stringWithFormat:@"%u", unsigned(channels)] : @"—"],
    @[@"缓冲帧数", frames ? [NSString stringWithFormat:@"%u", unsigned(frames)] : @"—"],
    @[@"设备状态", @"可用"]
  ];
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

// 每个数字框独立管理步进、范围和上次保存值，避免同一页的吸附间距与轮换间隔互相影响。
@interface SettingsNumberField : NSTextField <NSTextFieldDelegate>
@property(nonatomic, strong) NSStepper *stepper;
@property(nonatomic) double savedValue;
@end

@implementation SettingsNumberField {
  CGFloat _wheel;
}

- (NSInteger)decimalPlaces {
  double step = _stepper.increment;
  NSInteger places = 0;
  while (places < 4 && std::abs(step - std::round(step)) > 1e-9) {
    step *= 10;
    ++places;
  }
  return places;
}

- (instancetype)initWithKey:(NSString *)key value:(double)value min:(double)low max:(double)high
                  increment:(double)increment label:(NSString *)label {
  if (!(self = [super initWithFrame:NSMakeRect(0, 0, 44, 22)])) return nil;
  self.identifier = key;
  self.bezeled = NO;
  self.bordered = YES;
  self.focusRingType = NSFocusRingTypeNone;
  self.alignment = NSTextAlignmentCenter;
  self.usesSingleLineMode = YES;
  self.cell.sendsActionOnEndEditing = YES;
  self.delegate = self;
  self.accessibilityLabel = label;
  _stepper = [SettingsStepper new];
  _stepper.identifier = [key stringByAppendingString:@"Step"];
  _stepper.accessibilityLabel = label;
  _stepper.minValue = low;
  _stepper.maxValue = high;
  _stepper.valueWraps = NO;
  _stepper.increment = increment;
  _stepper.target = self;
  _stepper.action = @selector(step:);
  _savedValue = std::clamp(value, low, high);
  [self displayValue:_savedValue];
  return self;
}

- (void)displayValue:(double)value {
  _stepper.doubleValue = value;
  self.stringValue = [NSString stringWithFormat:@"%.*f", int(self.decimalPlaces), value];
}

- (double)validatedValue {
  NSString *text = [self.stringValue stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
  NSScanner *scanner = [NSScanner scannerWithString:text];
  double value;
  if (_stepper.increment < 1) {
    if (![scanner scanDouble:&value] || !std::isfinite(value)) return _savedValue;
    const double factor = std::pow(10., self.decimalPlaces);
    value = round(value * factor) / factor;
  } else {
    NSInteger integer;
    if (![scanner scanInteger:&integer]) return _savedValue;
    value = integer;
  }
  return scanner.isAtEnd ? std::clamp(value, _stepper.minValue, _stepper.maxValue) : _savedValue;
}

- (void)step:(NSStepper *)sender {
  [self displayValue:sender.doubleValue];
  [self sendAction:self.action to:self.target];
}

- (void)controlTextDidChange:(NSNotification *)note {
  _stepper.doubleValue = self.validatedValue;
}

- (void)adjust:(NSInteger)steps {
  _stepper.doubleValue = std::clamp(self.validatedValue + steps * _stepper.increment,
                                    _stepper.minValue, _stepper.maxValue);
  [self step:_stepper];
}

- (void)scrollWheel:(NSEvent *)event {
  if (!self.enabled) return [super scrollWheel:event];
  if (event.momentumPhase != NSEventPhaseNone) return;
  if (event.phase == NSEventPhaseBegan) _wheel = 0;
  _wheel += event.hasPreciseScrollingDeltas ? event.scrollingDeltaY / 20. : event.scrollingDeltaY;
  NSInteger steps = trunc(_wheel);
  _wheel -= steps;
  if (steps) [self adjust:steps];
}

- (BOOL)control:(NSControl *)control textView:(NSTextView *)view doCommandBySelector:(SEL)command {
  if (command != @selector(moveUp:) && command != @selector(moveDown:)) return NO;
  [self adjust:command == @selector(moveUp:) ? 1 : -1];
  return YES;
}
@end

@implementation SettingsWindow {
  AppearanceSettings *_settings;
  NSURL *_data;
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
  NSButton *_snap, *_slide, *_resume;
  NSPopUpButton *_replayGainMode;
  SettingsNumberField *_replayGainPreamp;
  NSTextField *_tagTitle, *_defaultTitle;
  NSTextField *_listFont;
  SettingsNumberField *_distance, *_interval, *_rowHeight, *_speedCustom;
  SettingsNumberField *_listFontSize;
  NSMutableArray<SettingsNumberField *> *_visualNumbers;
  NSMutableArray<NSButton *> *_fullscreenChecks;
  NSPopUpButton *_displayMode;
  NSPopUpButton *_visualMode, *_layoutMode, *_layoutPosition, *_layoutPercent;
  NSTextField *_fpsLabel, *_fsFont;
  NSPopUpButton *_speedMenu;
  NSPopUpButton *_deviceOutput, *_deviceChannels, *_deviceRate, *_deviceAlgorithm;
  NSButton *_deviceNormalize;
  SettingsNumberField *_deviceBuffer;
  NSMutableArray<NSTextField *> *_deviceInfoValues;
  NSMutableArray<SettingsColor *> *_listColors;
  NSPopUpButton *_scale;
  CGFloat _y;
  NSInteger _subpage;
  NSPopUpButton *_skinPicker;
  NSImageView *_preview;
  NSTextField *_skinFile, *_skinName, *_author, *_homepage, *_email;
  NSButton *_apply;
  NSString *_displayedSkin;
}

- (instancetype)initWithSettings:(AppearanceSettings *)settings data:(NSURL *)data {
  NSWindow *window = [[SettingsFrame alloc] initWithContentRect:NSMakeRect(0, 0, width, height + titleHeight)
    styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskClosable
      backing:NSBackingStoreBuffered defer:NO];
  if (!(self = [super initWithWindow:window])) return nil;
  _settings = settings;
  _data = data;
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
  place(root, close, width - 86, height - 33, 76, 25);
}

- (void)setSkins:(SkinController *)skins {
  NSNotificationCenter *center = NSNotificationCenter.defaultCenter;
  [center removeObserver:self name:PlaybackOutputsChanged object:_skins.playback];
  _skins = skins;
  [center addObserver:self selector:@selector(outputsChanged:) name:PlaybackOutputsChanged object:skins.playback];
  skins.settingsWindow = self.window;
  [_scale selectItemWithTag:skins.skinScalePercent];
  if (_page == 4 || _page == 13) [self selectPage:_page];
  else if (_page == 2 || _page == 5 || _page == 12) [self reloadCategory];
}

- (void)navigate:(NSButton *)sender {
  if (sender.tag != _page) [self selectPage:sender.tag];
}

- (void)selectPage:(NSInteger)page {
  [self finishNumberEditing];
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
  NSArray *titles = @{@4:@[@"梦幻星空", @"频谱分析", @"示波显示"],
    @7:@[@"常规", @"窗口歌词", @"桌面歌词"]}[@(_page)];
  NSRect frame = NSMakeRect(sidebar + inset, 36, width - sidebar - 2 * inset, height - 85);
  if (titles) {
    _book = [[SettingsCanvas alloc] initWithFrame:frame];
    [_root addSubview:_book];
    CGFloat top = 0, h = NSHeight(frame);
    if (_page == 4) {
      [self visualCommon];
      top = visualTabsTop;
      h = visualTabsHeight;
    }
    NSBox *body = [NSBox new];
    body.boxType = NSBoxCustom;
    body.cornerRadius = 0;
    body.borderColor = NSColor.separatorColor;
    body.fillColor = NSColor.controlBackgroundColor;
    body.titlePosition = NSNoTitle;
    place(_book, body, 0, top + 26, NSWidth(frame), h - 26);
    _subtabs = [NSTabView new];
    _subtabs.identifier = @"subpages";
    _subtabs.tabViewType = NSNoTabsNoBorder;
    _subtabs.drawsBackground = NO;
    place(_book, _subtabs, 2, top + 31, NSWidth(frame) - 4, h - 34);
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
      place(_book, tab, x, top, w, 27);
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
  [self finishNumberEditing];
  if (_page == 4) [self closeListPanels];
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

- (void)finishNumberEditing {
  for (SettingsNumberField *field in _visualNumbers)
    if (field.currentEditor) [self.window makeFirstResponder:nil];
  if (_distance.currentEditor || _interval.currentEditor || _rowHeight.currentEditor ||
      _deviceBuffer.currentEditor ||
      _replayGainPreamp.currentEditor ||
      _tagTitle.currentEditor || _defaultTitle.currentEditor) [self.window makeFirstResponder:nil];
}

- (void)windowDidResignKey:(NSNotification *)note { [self finishNumberEditing]; }

- (void)windowWillClose:(NSNotification *)note {
  [self finishNumberEditing];
  [self closeListPanels];
  [self rememberPage];
}

- (void)windowDidUpdate:(NSNotification *)note {
  if (!self.window.visible || !_skins) return;
  if (_page == 4) {
    if (![_displayedSkin isEqual:_skins.selectedName]) [self selectPage:4];
    else if (_visualMode.selectedTag != _skins.visual.mode) [_visualMode selectItemWithTag:_skins.visual.mode];
  }
  if (_page == 13) {
    // 画面右键菜单也能改动这些选项。只同步对应控件，保留尚未保存的字体输入。
    NSDictionary *fs = _skins.visual.fullscreen;
    for (NSButton *box in _fullscreenChecks) {
      BOOL checked = [fs[box.identifier] boolValue];
      if (box.state != checked) box.state = checked;
    }
    NSInteger mode = [fs[@"display_mode"] integerValue];
    if (_displayMode.selectedTag != mode) [_displayMode selectItemWithTag:mode];
  }
  if ((_page == 5 || _page == 12) && ![_displayedSkin isEqual:_skins.selectedName])
    [self reloadCategory];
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
  [self finishNumberEditing];
  if (_page == 13 && _fsFont) {
    NSString *name = TTNormalizedFontFamilyList(_fsFont.stringValue);
    if (![_skins.visual save:@{@"lyric_font_family":name} section:@"fullscreen"]) return [self showError:@"无法保存全屏字体"];
    _fsFont.stringValue = name;
  }
  if (_page == 5 && _listFont && [_displayedSkin isEqual:_skins.selectedName]) {
    NSString *family = TTNormalizedFontFamilyList(_listFont.stringValue);
    CGFloat size = _listFontSize ? _listFontSize.validatedValue : _skins.playlistView.listFont.pointSize;
    NSString *value = [NSString stringWithFormat:@"-%g,0,0,0,400,0,0,0,0,0,0,0,0,%@", size, family];
    if (![self saveListStyleValue:@{@"Font":value}]) return;
  }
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
  BOOL inlineLabel = control == _scale || control == _speedMenu || [control isKindOfClass:SettingsNumberField.class] ||
                     [control isKindOfClass:SettingsModes.class];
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
  NSTextField *hint = [NSTextField wrappingLabelWithString:text];
  hint.font = [NSFont systemFontOfSize:12];
  hint.textColor = NSColor.secondaryLabelColor;
  hint.toolTip = text;
  hint.lineBreakMode = NSLineBreakByWordWrapping;
  CGFloat width = formWidth - 6;
  hint.preferredMaxLayoutWidth = width;
  CGFloat height = ceil([hint.cell cellSizeForBounds:NSMakeRect(0, 0, width, CGFLOAT_MAX)].height);
  height = MAX(20, height);
  place(_form, hint, _margin + 3, _y + 4, width, height);
  _y += height + 4;
}

- (SettingsNumberField *)numberField:(NSString *)key value:(NSInteger)value min:(NSInteger)low max:(NSInteger)high
                               title:(NSString *)title unit:(NSString *)unit after:(NSButton *)box action:(SEL)action {
  NSString *name = [NSString stringWithFormat:@"%@（%@）", title, unit];
  SettingsNumberField *field = [[SettingsNumberField alloc] initWithKey:key value:value min:low max:high
                                                             increment:1 label:name];
  field.toolTip = [NSString stringWithFormat:@"输入 %ld 至 %ld 的整数", low, high];
  if (box) {
    place(_group, field, NSMaxX(box.frame) + 2, NSMinY(box.frame), 44, 22);
    field.target = self;
    field.action = action;
    field.enabled = box.state;
  } else {
    _half = NO;
    [self row:title control:field action:action];
  }
  _half = NO;
  field.accessibilityLabel = name;
  NSStepper *stepper = field.stepper;
  stepper.enabled = field.enabled;
  place(_group, stepper, NSMaxX(field.frame), NSMinY(field.frame), 18, 22);
  NSTextField *suffix = label(unit);
  place(_group, suffix, NSMaxX(stepper.frame) + 5, NSMinY(field.frame) + 2, NSWidth(suffix.frame), 20);
  return field;
}

- (void)general {
  [self group:@"外观与启动"];
  NSSegmentedControl *appearance = [SettingsModes segmentedControlWithLabels:
    @[@"系统", @"浅色", @"深色"] trackingMode:NSSegmentSwitchTrackingSelectOne
    target:self action:@selector(changeAppearance:)];
  appearance.identifier = @"MacAppearance";
  appearance.selectedSegment = _settings.mode;
  constexpr CGFloat segmentWidth = 56;
  for (NSInteger i = 0; i < 3; ++i) [appearance setWidth:segmentWidth forSegment:i];
  [appearance setFrameSize:NSMakeSize(3 * segmentWidth, 22)];
  [self row:@"主题" control:appearance action:@selector(changeAppearance:)];
  _scale = [[SettingsPopup alloc] initWithFrame:NSMakeRect(0, 0, 80, 22) pullsDown:NO];
  _scale.identifier = @"SkinScale";
  for (NSNumber *value in SkinController.skinScaleOptions) {
    [_scale addItemWithTitle:[value.stringValue stringByAppendingString:@"%"]];
    _scale.lastItem.tag = value.integerValue;
  }
  [_scale selectItemWithTag:_skins ? _skins.skinScalePercent : 100];
  [self row:@"皮肤缩放" control:_scale action:@selector(changeScale:)];
  // 首行的分段按钮和下拉框比复选框高，只在这两行之间多留一点空白。
  _used += 4;
  _y += 4;
  NSButton *minimize = toggle([[_settings valuesInSection:@"General"][@"StartupMinimize"] boolValue]);
  minimize.identifier = @"StartupMinimize";
  [self row:@"启动后最小化" control:minimize action:@selector(changeOption:)];
  NSButton *tray = toggle(_settings.trayIcon);
  tray.identifier = @"TrayIcon";
  [self row:@"在菜单栏显示播放器图标" control:tray action:@selector(changeOption:)];
  NSInteger snap = _settings.snapOption;
  _snap = toggle((snap & 0x10000) != 0);
  _snap.identifier = @"SnapEnabled";
  [self row:@"窗口靠近时自动吸附，吸附间距" control:_snap action:@selector(changeGeneralNumber:)];
  _distance = [self numberField:@"SnapDistance" value:snap & 0xffff min:1 max:100
                         title:@"吸附间距" unit:@"像素" after:_snap action:@selector(changeGeneralNumber:)];
  _distance.toolTip = @"输入 1 至 100 的整数，按 macOS 逻辑像素计算";
  [self group:@"信息与提示"];
  NSInteger slide = _settings.titleSlideOption;
  _slide = toggle((slide & 0x10000) != 0);
  _slide.identifier = @"TitleSlideEnabled";
  [self row:@"主面板自动切换歌曲信息，间隔" control:_slide action:@selector(changeGeneralNumber:)];
  _interval = [self numberField:@"TitleSlideInterval" value:slide & 0xffff min:1 max:100
                         title:@"歌曲信息切换间隔" unit:@"秒" after:_slide action:@selector(changeGeneralNumber:)];
  [self pending:@"在工具提示中显示快捷键" on:YES];
  [self pending:@"显示菜单命令提示" on:YES];
  [self group:@"数据目录"];
  NSButton *show = button(@"在访达中显示");
  show.identifier = @"RevealDataFolder";
  show.target = self;
  show.action = @selector(openDataFolder:);
  NSTextField *path = [NSTextField wrappingLabelWithString:_data.path];
  path.identifier = @"DataPath";
  path.selectable = YES;
  path.editable = NO;
  path.lineBreakMode = NSLineBreakByWordWrapping;
  CGFloat buttonX = formWidth - 12 - NSWidth(show.frame);
  CGFloat pathWidth = buttonX - 20;
  path.preferredMaxLayoutWidth = pathWidth;
  CGFloat pathHeight = ceil([path.cell cellSizeForBounds:NSMakeRect(0, 0, pathWidth, CGFLOAT_MAX)].height);
  _used = MAX(rowHeight, pathHeight + 4);
  _y += _used;
  [_box setFrameSize:NSMakeSize(formWidth, 19 + _used)];
  place(_group, path, 10, 10 + floor((_used - pathHeight) / 2), pathWidth, pathHeight);
  place(_group, show, buttonX, 10 + floor((_used - NSHeight(show.frame)) / 2), NSWidth(show.frame), NSHeight(show.frame));
}

- (void)changePlayback:(NSControl *)sender {
  if (sender == _speedMenu || sender == _speedCustom) {
    double customSpeed = _speedCustom.validatedValue;
    double speed = customSpeed;
    if (sender == _speedCustom) [_speedCustom displayValue:customSpeed];
    if (sender == _speedMenu) {
      const NSInteger tag = _speedMenu.selectedTag;
      NSArray<NSNumber *> *presets = @[@.5, @.8, @1., @1.2, @1.4, @1.5, @2.];
      speed = tag > 0 && tag <= NSInteger(presets.count) ? presets[tag - 1].doubleValue : customSpeed;
      _speedCustom.enabled = _speedCustom.stepper.enabled = tag == 0;
    }
    if (!(customSpeed >= .25 && customSpeed <= 4.) || !std::isfinite(customSpeed) ||
        !(speed >= .25 && speed <= 4.) || !std::isfinite(speed)) {
      [self reloadPage];
      return;
    }
    if (![_settings saveValues:@{ @"Speed":@(speed), @"SpeedCustom":@(customSpeed) } inSection:@"Playback"]) {
      [self reloadPage];
      return;
    }
    [_skins.playback reloadPlaybackOptions];
    [self status];
    return;
  }
  NSInteger value = sender == _interval ? _interval.validatedValue : ((NSButton *)sender).state;
  if (sender == _interval) {
    _interval.integerValue = _interval.stepper.integerValue = value;
    if (value == _interval.savedValue) return;
  }
  if (![_settings saveValues:@{sender.identifier:@(value)} inSection:@"Playback"]) {
    [self reloadPage];
    return;
  }
  if (sender == _interval) _interval.savedValue = value;
  if ([sender.identifier isEqual:@"AutoPlay"]) _resume.enabled = value;
  [_skins.playback reloadPlaybackOptions];
  [self status];
}

- (void)changeReplayGain:(NSControl *)sender {
  NSDictionary *values = [_settings valuesInSection:@"Playback"];
  NSInteger oldMode = [values[@"ReplayGainMode"] integerValue];
  NSInteger mode = oldMode;
  if ([sender.identifier isEqual:@"ReplayGainEnabled"]) {
    mode = ((NSButton *)sender).state ? (oldMode > 0 ? oldMode : 1) : 0;
    _replayGainMode.enabled = mode > 0;
    _replayGainPreamp.enabled = _replayGainPreamp.stepper.enabled = mode > 0;
  } else if (sender == _replayGainMode) {
    mode = _replayGainMode.indexOfSelectedItem + 1;
    if (mode < 1 || mode > 2) mode = 1;
  } else {
    _replayGainPreamp.integerValue = _replayGainPreamp.stepper.integerValue =
      _replayGainPreamp.validatedValue;
  }
  NSInteger preamp = sender == _replayGainPreamp ? _replayGainPreamp.validatedValue :
    [values[@"ReplayGainPreamp"] integerValue];
  NSDictionary *save = @{@"ReplayGainMode":@(mode), @"ReplayGainPreamp":@(preamp)};
  if (![_settings saveValues:save inSection:@"Playback"]) {
    [self reloadPage];
    return;
  }
  if (sender == _replayGainPreamp)
    _replayGainPreamp.savedValue = preamp;
  [_skins.playback reloadPlaybackOptions];
  [self status];
}

- (void)playbackPage {
  NSDictionary *values = [_settings valuesInSection:@"Playback"];
  Playback *player = _skins.playback;
  SEL action = player ? @selector(changePlayback:) : nullptr;
  auto check = [&](NSString *key, NSString *title) {
    NSButton *box = toggle([values[key] boolValue]);
    box.identifier = key;
    [self row:title control:box action:action];
    return box;
  };
  [self group:@"选项"];
  NSButton *startup = check(@"AutoPlay", @"启动时自动播放");
  _resume = check(@"ContinuePlay", @"继续上次的播放进度");
  _resume.enabled = startup.enabled && startup.state;
  check(@"StopWhenFail", @"遇到错误时停止连续播放");
  const CGFloat intervalY = 10 + _used - rowHeight;
  const CGFloat intervalX = floor(formWidth / 2);
  place(_group, label(@"连续播放间隔", 13), intervalX, intervalY + 3, 92, 20);
  _interval = [[SettingsNumberField alloc] initWithKey:@"TracksInterval"
    value:[values[@"TracksInterval"] integerValue] min:0 max:10 increment:1 label:@"连续播放间隔（秒）"];
  _interval.target = self;
  _interval.action = action;
  _interval.stepper.enabled = _interval.enabled;
  place(_group, _interval, intervalX + 96, intervalY + 1, 44, 22);
  place(_group, _interval.stepper, intervalX + 140, intervalY + 1, 18, 22);
  place(_group, label(@"秒"), intervalX + 163, intervalY + 3, 20, 20);
  _half = NO;
  _used += rowHeight;
  _y += rowHeight;
  [_box setFrameSize:NSMakeSize(formWidth, 19 + _used)];
  double speed = [values[@"Speed"] doubleValue];
  if (!(speed >= .25 && speed <= 4.) || !std::isfinite(speed)) speed = 1.;
  double customSpeed = [values[@"SpeedCustom"] doubleValue];
  if (!(customSpeed >= .25 && customSpeed <= 4.) || !std::isfinite(customSpeed)) customSpeed = speed;
  NSArray *speedTitles = @[@"0.5 倍", @"0.8 倍", @"1.0 倍", @"1.2 倍", @"1.4 倍", @"1.5 倍", @"2.0 倍", @"自定义"];
  NSArray<NSNumber *> *speedValues = @[@.5, @.8, @1., @1.2, @1.4, @1.5, @2., @0.];
  _speedMenu = choices(speedTitles, speedTitles.count - 1);
  _speedMenu.identifier = @"PlaybackSpeed";
  for (NSInteger i = 0; i < 7; ++i) [_speedMenu itemAtIndex:i].tag = i + 1;
  NSInteger selected = speedTitles.count - 1;
  for (NSInteger i = 0; i < 7; ++i)
    if (std::abs(speed - speedValues[i].doubleValue) < .0001) selected = i;
  [_speedMenu selectItemAtIndex:selected];
  _speedMenu.target = self;
  _speedMenu.action = @selector(changePlayback:);
  [_speedMenu setFrameSize:NSMakeSize(96, 22)];
  [self row:@"播放速度" control:_speedMenu action:@selector(changePlayback:)];
  const CGFloat speedY = 10 + _used - rowHeight;
  _speedCustom = [[SettingsNumberField alloc] initWithKey:@"SpeedCustom" value:customSpeed min:.25 max:4 increment:.05 label:@"自定义播放速度"];
  _speedCustom.target = self;
  _speedCustom.action = @selector(changePlayback:);
  _speedCustom.enabled = _speedCustom.stepper.enabled = selected == NSInteger(speedTitles.count) - 1;
  const CGFloat customX = NSMaxX(_speedMenu.frame) + 8;
  place(_group, _speedCustom, customX, speedY, 44, 22);
  place(_group, _speedCustom.stepper, customX + 44, speedY, 18, 22);
  [self group:@"回放增益"];
  NSInteger modeValue = [values[@"ReplayGainMode"] integerValue];
  NSButton *gain = toggle(modeValue > 0);
  gain.identifier = @"ReplayGainEnabled";
  [self row:@"使用回放增益调节不同歌曲的音量" control:gain action:@selector(changeReplayGain:)];
  gain.accessibilityLabel = @"使用回放增益调节不同歌曲的音量";
  _replayGainMode = choices(@[@"按音轨增益", @"按专辑增益"], modeValue == 2 ? 1 : 0);
  _replayGainMode.identifier = @"ReplayGainMode";
  _replayGainMode.enabled = gain.state;
  _replayGainMode.target = self;
  _replayGainMode.action = @selector(changeReplayGain:);
  _replayGainMode.accessibilityLabel = @"增益模式";
  const CGFloat gainGap = 6;
  const CGFloat gainY = 10 + _used + gainGap;
  place(_group, label(@"增益模式"), 10, gainY, 65, 20);
  place(_group, _replayGainMode, 82, gainY - 2, 120, 22);
  _replayGainPreamp = [[SettingsNumberField alloc] initWithKey:@"ReplayGainPreamp"
    value:[values[@"ReplayGainPreamp"] doubleValue] min:-96 max:96 increment:1 label:@"前置增益（dB）"];
  _replayGainPreamp.target = self;
  _replayGainPreamp.action = @selector(changeReplayGain:);
  _replayGainPreamp.enabled = _replayGainPreamp.stepper.enabled = gain.state;
  place(_group, label(@"前置增益（dB）"), 225, gainY, 92, 20);
  place(_group, _replayGainPreamp, 322, gainY - 2, 44, 22);
  place(_group, _replayGainPreamp.stepper, 366, gainY - 2, 18, 22);
  _used += gainGap + rowHeight;
  _y += gainGap + rowHeight;
  [_box setFrameSize:NSMakeSize(formWidth, 19 + _used)];
  [self note:@"每次播放都会重新读取当前文件的增益标签，支持音轨增益和专辑增益。缺少所选增益时回退到音轨增益，仍缺少时保持原音量。"];
}

- (void)changeScale:(NSPopUpButton *)sender {
  _skins.skinScalePercent = sender.selectedTag;
  [self status];
}

- (void)changeGeneralNumber:(NSControl *)sender {
  BOOL snap = sender == _snap || sender == _distance;
  SettingsNumberField *field = snap ? _distance : _interval;
  NSButton *box = snap ? _snap : _slide;
  if (sender == box) [self finishNumberEditing];
  NSInteger number = field.validatedValue;
  field.integerValue = field.stepper.integerValue = number;
  if (sender == field && number == field.savedValue) return;
  NSInteger value = (box.state ? 0x10000 : 0) | number;
  NSString *key = snap ? @"Snap_Windows" : @"TitleSlideInterval";
  if (![_settings saveValues:@{key:@(value)} inSection:@"General"]) {
    [self reloadPage];
    return;
  }
  field.savedValue = number;
  field.enabled = field.stepper.enabled = box.state;
  if (!snap) _skins.playback.titleSlideOption = value;
  [self status];
}

- (void)changeOption:(NSButton *)control {
  NSString *key = control.identifier;
  NSString *section = ([key isEqual:@"StartupMinimize"] || [key isEqual:@"TrayIcon"]) ? @"General" : @"PlayList";
  if ([_settings saveValues:@{key:@(control.state)} inSection:section]) {
    if ([section isEqual:@"PlayList"] && ![key isEqual:@"IgnoreBadFiles"]) [_skins.playlistView refreshStyle];
    if ([key isEqual:@"TrayIcon"] && _showTrayIcon) _showTrayIcon(control.state);
  } else [self reloadPage];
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

- (void)visualGroupHeight:(CGFloat)height {
  [_box setFrameSize:NSMakeSize(formWidth,19+height)];
  _y += height;
}

- (void)visualPlace:(NSControl *)control key:(NSString *)key x:(CGFloat)x y:(CGFloat)y width:(CGFloat)w {
  control.identifier = key;
  control.target = self;
  control.action = @selector(visualChanged:);
  place(_group,control,x,y,w,22);
}

- (NSPopUpButton *)visualPopup:(NSString *)key titles:(NSArray *)titles values:(NSArray *)values
                         value:(NSInteger)value x:(CGFloat)x y:(CGFloat)y width:(CGFloat)w {
  NSPopUpButton *popup = choices(titles,0);
  for (NSInteger i = 0; i < popup.numberOfItems; ++i) {
    NSInteger tag = values ? [values[i] integerValue] : i;
    [popup itemAtIndex:i].tag = tag;
    if (tag == value) [popup selectItemAtIndex:i];
  }
  [self visualPlace:popup key:key x:x y:y width:w];
  return popup;
}

- (void)visualCheck:(NSString *)key title:(NSString *)title value:(BOOL)value x:(CGFloat)x y:(CGFloat)y {
  NSButton *box = toggle(value);
  box.title = title;
  if ([key isEqual:@"lyric_transparent"])
    box.toolTip = @"仅对「歌词全屏」生效。鼠标点击会落到下方窗口，可从「窗口 → 全屏显示 → 退出全屏」关闭。";
  [box sizeToFit];
  [self visualPlace:box key:key x:x y:y width:NSWidth(box.frame)+3];
  [_fullscreenChecks addObject:box];
}

- (void)visualColor:(NSString *)key title:(NSString *)title value:(NSString *)value
                  x:(CGFloat)x y:(CGFloat)y width:(CGFloat)w {
  SettingsColor *control = (SettingsColor *)well(TTVisualColor(value));
  control.caption = control.accessibilityLabel = title;
  if (!_listColors) _listColors = [NSMutableArray new];
  [_listColors addObject:control];
  [self visualPlace:control key:key x:x y:y width:w];
}

- (void)visualNumber:(NSString *)key title:(NSString *)title values:(NSDictionary *)values
                 min:(double)min max:(double)max step:(double)step x:(CGFloat)x y:(CGFloat)y {
  auto field = [[SettingsNumberField alloc] initWithKey:key value:[values[key] doubleValue]
    min:min max:max increment:step label:title];
  if (!_visualNumbers) _visualNumbers = [NSMutableArray new];
  [_visualNumbers addObject:field];
  [self visualPlace:field key:key x:x y:y width:44];
  place(_group,field.stepper,x+44,y,18,22);
}

- (void)syncLayoutSlot {
  NSDictionary *fs = _skins.visual.fullscreen;
  _layoutMode.enabled = ![fs[@"unified"] boolValue];
  NSString *slot = TTLayoutSlot(fs,_layoutMode.selectedTag);
  [_layoutPosition selectItemWithTag:[fs[[@"rel_" stringByAppendingString:slot]] integerValue]];
  [_layoutPercent selectItemWithTag:[(fs[[@"pct_" stringByAppendingString:slot]] ?: @100) integerValue]];
}

- (void)visualChanged:(NSControl *)sender {
  NSString *key = sender.identifier;
  NSString *section = _page == 13 ? @"fullscreen" : @"visual";
  id value = nil;
  if ([sender isKindOfClass:NSColorWell.class]) {
    if (_page == 4) section = @"Visual";
    value = hex(((NSColorWell *)sender).color);
  } else if ([sender isKindOfClass:NSPopUpButton.class]) {
    value = @(((NSPopUpButton *)sender).selectedTag);
    if (sender == _layoutPosition || sender == _layoutPercent)
      key = [key stringByAppendingString:TTLayoutSlot(_skins.visual.fullscreen,_layoutMode.selectedTag)];
  } else if ([sender isKindOfClass:SettingsNumberField.class]) {
    SettingsNumberField *number = (SettingsNumberField *)sender;
    number.savedValue = number.validatedValue;
    [number displayValue:number.savedValue];
    value = @(number.savedValue);
  } else if ([sender isKindOfClass:NSSlider.class]) {
    value = @(lround(sender.doubleValue));
    _fpsLabel.stringValue = [NSString stringWithFormat:@"%@ 帧/秒",value];
  } else {
    value = @(((NSButton *)sender).state);
  }
  NSDictionary *change = @{key:value};
  if ([key isEqual:@"scope_fade"]) {
    section = @"Visual";
    change = @{@"Blur":@([value intValue] != 0), @"BlurSpeed":@[@3,@1,@3,@5][[value intValue]]};
  }
  if (![_skins.visual save:change section:section]) return [self showError:@"无法保存视觉设置"];
  if (_page == 13) [self syncLayoutSlot];
  [self status];
}

// dev 的选项和文字显示固定在标签区域外，子页只切换各效果的参数。
- (void)visualCommon {
  _form = [SettingsForm new];
  place(_book,_form,0,0,NSWidth(_book.bounds),visualTabsTop-5);
  _margin = 8;
  _y = 0;
  [self group:@"选项"];
  NSDictionary *v = _skins.visual.options;
  place(_group,label(@"视觉效果类型"),10,13,88,20);
  _visualMode = [self visualPopup:@"visual_mode" titles:@[@"<不显示>",@"梦幻星空",@"频谱分析",@"示波显示",@"专辑封面"]
    values:nil value:_skins.visual.mode x:106 y:10 width:150];
  place(_group,label(@"分析显示速度"),10,43,88,20);
  NSSlider *fps = [NSSlider new];
  fps.minValue = 10;
  fps.maxValue = 60;
  fps.integerValue = [v[@"visual_fps"] intValue];
  fps.continuous = YES;
  [self visualPlace:fps key:@"visual_fps" x:106 y:39 width:150];
  place(_group,label(@"10",11),106,59,24,15);
  place(_group,label(@"60",11),241,59,24,15);
  _fpsLabel = label([NSString stringWithFormat:@"%ld 帧/秒",fps.integerValue]);
  place(_group,_fpsLabel,268,42,95,20);
  place(_group,label(@"最大渲染尺寸"),10,82,88,20);
  [self visualNumber:@"render_scale_percent" title:@"视觉效果最大渲染尺寸" values:v
    min:5 max:100 step:5 x:106 y:79];
  place(_group,label(@"%"),174,82,20,20);
  [self visualGroupHeight:95];
  _form = [SettingsForm new];
  place(_book,_form,0,visualTabsTop+visualTabsHeight+13,NSWidth(_book.bounds),70);
  _y = 0;
  [self group:@"文字显示"];
  place(_group,label(@"颜色"),10,13,70,20);
  [self visualColor:@"TextColor" title:@"文字" value:_skins.visual.style[@"TextColor"] x:106 y:10 width:80];
  [self visualGroupHeight:25];
}

- (void)visual {
  _group = _form;
  NSDictionary *v = _skins.visual.options, *s = _skins.visual.style;
  if (_subpage == 0) {
    place(_group,label(@"逻辑像素数量"),14,14,88,20);
    [self visualPopup:@"dream_logical_preset" titles:@[@"380×240（原版）",@"480×270",@"480×360",
      @"640×360",@"640×480",@"960×540",@"960×720"] values:nil
      value:[v[@"dream_logical_preset"] integerValue] x:108 y:11 width:146];
    place(_group,label(@"渲染逻辑尺寸将等比缩放到像素数量附近"),14,46,420,20);
  } else if (_subpage == 1) {
    place(_group,label(@"配色方案"),14,14,76,20);
    NSArray *keys = @[@"SpectrumPeakColor",@"SpectrumTopColor",@"SpectrumMidColor",@"SpectrumBtmColor"];
    NSArray *titles = @[@"高峰",@"顶端",@"中端",@"底端"];
    for (int i = 0; i < 4; ++i)
      [self visualColor:keys[i] title:titles[i] value:s[keys[i]] x:94+i*92 y:11 width:88];
    place(_group,label(@"频谱柱数"),14,47,76,20);
    [self visualPopup:@"spectrum_bars" titles:@[@"128",@"256",@"512"] values:@[@128,@256,@512]
      value:[v[@"spectrum_bars"] integerValue] x:94 y:44 width:88];
    [self visualCheck:@"spectrum_peak_hold" title:@"峰值保持" value:[v[@"spectrum_peak_hold"] boolValue] x:224 y:44];
  } else {
    place(_group,label(@"配色方案"),14,14,76,20);
    [self visualColor:@"BlurScopeColor" title:@"波形" value:s[@"BlurScopeColor"] x:94 y:11 width:88];
    place(_group,label(@"线条粗细"),214,14,76,20);
    [self visualNumber:@"scope_line_width" title:@"线条粗细" values:v min:.5 max:16 step:.5 x:294 y:11];
    place(_group,label(@"消逝速度"),14,47,76,20);
    int speed = [s[@"BlurSpeed"] intValue];
    [self visualPopup:@"scope_fade" titles:@[@"禁用",@"慢速",@"中速",@"快速"] values:nil
      value:![s[@"Blur"] boolValue] ? 0 : speed <= 1 ? 1 : speed >= 5 ? 3 : 2 x:94 y:44 width:88];
    place(_group,label(@"采样点数"),214,47,76,20);
    [self visualPopup:@"scope_samples" titles:@[@"384",@"512",@"768",@"1024"] values:@[@384,@512,@768,@1024]
      value:[v[@"scope_samples"] intValue] x:294 y:44 width:88];
  }
  _y = 74;
}

- (void)playlist {
  // 原版对话框 254。三个分组共用同一页，读信息和标题格式按句子排版。
  PlaylistView *view = _skins.playlistView;
  NSDictionary *options = [_settings valuesInSection:@"PlayList"];
  auto finishGroup = [&](CGFloat contentHeight) {
    [_box setFrameSize:NSMakeSize(formWidth, 19 + contentHeight)];
    _y += contentHeight - _used;
  };
  [self group:@"选项"];
  NSButton *drag = toggle(![options[@"EnableDragDrop"] isEqual:@"0"]);
  drag.identifier = @"EnableDragDrop";
  [self row:@"允许在播放列表上进行拖放操作" control:drag action:@selector(changeOption:)];
  NSButton *protect = toggle(![options[@"DisableDelFile"] isEqual:@"0"]);
  protect.identifier = @"DisableDelFile";
  [self row:@"禁用物理文件删除功能" control:protect action:@selector(changeOption:)];
  protect.toolTip = @"取消勾选后可使用「移到废纸篓…」。Delete 键仍只移除列表记录。";
  NSButton *relative = toggle(NO);
  relative.identifier = @"SaveRelativePath";
  [self row:@"使用相对路径保存歌曲的文件名" control:relative action:nullptr];
  relative.toolTip = @"当前仅支持绝对路径。";
  NSButton *ignore = toggle([options[@"IgnoreBadFiles"] boolValue]);
  ignore.identifier = @"IgnoreBadFiles";
  [self row:@"加载列表时忽略不存在的文件" control:ignore action:@selector(changeOption:)];
  ignore.toolTip = @"下次启动时生效。未挂载的外接盘上的曲目也会被跳过，列表写回后不再保留这些记录。";
  NSButton *tips = toggle(![options[@"ItemTips"] isEqual:@"0"]);
  tips.identifier = @"ItemTips";
  [self row:@"在每个曲目上提示文件信息" control:tips action:@selector(changeOption:)];
  NSPopUpButton *mode = choices(@[@"显示", @"添加", @"播放"], [options[@"ReadInfoMode"] integerValue]);
  mode.identifier = @"ReadInfoMode";
  mode.target = self;
  mode.action = @selector(changeListFormat:);
  mode.accessibilityLabel = @"读取文件信息";
  place(_group, label(@"当"), 251, 63, 19, 20);
  place(_group, mode, 272, 61, 75, 22);
  place(_group, label(@"时读取文件信息"), 350, 63, 114, 20);
  [self group:@"显示"];
  place(_group, label(@"颜色"), 10, 14, 36, 20);
  NSArray *names = @[@"标题", @"加亮", @"序号", @"长度", @"选择", @"背景", @"背景2"];
  NSArray *keys = @[@"Text", @"Hilight", @"Number", @"Duration", @"Select", @"Bkgnd", @"Bkgnd2"];
  _listColors = [NSMutableArray new];
  for (NSUInteger i = 0; i < keys.count; ++i) {
    NSString *field = [@"Color_" stringByAppendingString:keys[i]];
    SettingsColor *color = (SettingsColor *)well(view.listColors[field] ?: NSColor.controlAccentColor);
    color.identifier = field;
    [_listColors addObject:color];
    color.caption = names[i];
    color.accessibilityLabel = names[i];
    color.target = self;
    color.action = @selector(changeStyle:);
    color.enabled = view != nil;
    // 与 dev 的紧凑布局一致，颜色项集中在同一行。
    place(_group, color, 50 + i * 60, 10, 58, 23);
  }
  NSTextField *font = [NSTextField textFieldWithString:view.listFontFamily ?: view.listFont.familyName ?: @""];
  _listFont = font;
  font.identifier = @"ListFont";
  font.editable = view != nil;
  font.selectable = YES;
  font.usesSingleLineMode = YES;
  font.cell.scrollable = YES;
  place(_group, label(@"字体"), 10, 40, 36, 20);
  place(_group, font, 50, 36, 200, 22);
  _listFontSize = [[SettingsNumberField alloc] initWithKey:@"ListFontSize" value:view.listFont.pointSize
                                                     min:8 max:36 increment:1 label:@"字号"];
  _listFontSize.target = self;
  _listFontSize.action = @selector(changeListFontSize:);
  _listFontSize.enabled = _listFontSize.stepper.enabled = view != nil;
  place(_group, label(@"字号"), 260, 40, 36, 20);
  place(_group, _listFontSize, 300, 36, 40, 22);
  place(_group, _listFontSize.stepper, 340, 36, 18, 22);
  _rowHeight = [[SettingsNumberField alloc] initWithKey:@"RowHeightMultiplier" value:view.rowHeightMultiplier
                                                   min:1 max:2 increment:.1 label:@"行高倍数"];
  _rowHeight.target = self;
  _rowHeight.action = @selector(changeRowHeight:);
  _rowHeight.toolTip = @"基础行高的 1.0 至 2.0 倍，可用滚轮或上下箭头调节。";
  _rowHeight.enabled = _rowHeight.stepper.enabled = view != nil;
  place(_group, label(@"行高"), 370, 40, 36, 20);
  place(_group, _rowHeight, 410, 36, 40, 22);
  place(_group, _rowHeight.stepper, 450, 36, 18, 22);
  finishGroup(58);

  [self group:@"标题格式"];
  NSButton *numbers = toggle(![options[@"TitleNumber"] isEqual:@"0"]);
  numbers.identifier = @"TitleNumber";
  [self row:@"在歌曲标题前显示序号" control:numbers action:@selector(changeOption:)];
  _half = NO;
  NSButton *useTags = toggle(![options[@"TagFormat"] isEqual:@"0"]);
  useTags.identifier = @"TagFormat";
  [self row:@"有标签时的格式" control:useTags action:@selector(changeListFormat:)];
  _tagTitle = [NSTextField textFieldWithString:options[@"TagTitleFormat"] ?: @"%A - %T"];
  _defaultTitle = [NSTextField textFieldWithString:options[@"DefTitleFormat"] ?: @"%F"];
  _tagTitle.identifier = @"TagTitleFormat";
  _defaultTitle.identifier = @"DefTitleFormat";
  _tagTitle.enabled = useTags.state;
  for (NSTextField *field in @[_tagTitle, _defaultTitle]) {
    field.target = self;
    field.action = @selector(changeListFormat:);
    field.cell.sendsActionOnEndEditing = YES;
    field.cell.scrollable = YES;
    field.usesSingleLineMode = YES;
  }
  place(_group, _tagTitle, 134, 36, 119, 22);
  place(_group, label(@"默认格式"), 272, 38, 65, 20);
  place(_group, _defaultTitle, 339, 36, 119, 22);
  NSArray *fields = @[@"%F：文件名", @"%E：扩展名", @"%P：上级路径", @"%C：编码", @"%B：码率",
                      @"%A：艺术家", @"%T：标题", @"%L：专辑", @"%G：流派", @"%I：音轨号",
                      @"%Y：年代", @"%D：备注", @"%R：星级", @"%(字段名)：其它标签字段"];
  const CGFloat columns[] = {10, 100, 190, 294, 378};
  for (NSUInteger i = 0; i < fields.count; ++i) {
    NSTextField *item = label(fields[i], 12);
    place(_group, item, columns[i % 5], 65 + i / 5 * 18, NSWidth(item.frame) + 2, 18);
  }
  finishGroup(112);
}

- (void)changeListFormat:(NSControl *)sender {
  id value = sender.stringValue;
  if ([sender isKindOfClass:NSPopUpButton.class]) value = @([(NSPopUpButton *)sender indexOfSelectedItem]);
  else if ([sender isKindOfClass:NSButton.class]) value = @([(NSButton *)sender state]);
  if (![_settings saveValues:@{sender.identifier:value} inSection:@"PlayList"]) {
    [self reloadPage];
    return;
  }
  if ([sender.identifier isEqual:@"TagFormat"]) _tagTitle.enabled = [value boolValue];
  [_skins.playback reloadListOptions];
  [_skins.playlistView refreshStyle];
  [self status];
}

- (void)chooseListFont:(id)sender {
  NSFontManager *manager = NSFontManager.sharedFontManager;
  manager.target = self;
  [manager setSelectedFont:_skins.playlistView.listFont isMultiple:NO];
  [manager orderFrontFontPanel:sender];
}

- (void)cancelOperation:(id)sender {
  // 拖动系统面板的滑块后，键盘焦点可能仍在设置窗口。
  NSFontManager *manager = NSFontManager.sharedFontManager;
  NSFontPanel *font = manager.target == self ? [manager fontPanel:NO] : nil;
  NSColorPanel *picker = nil;
  for (SettingsColor *color in _listColors) {
    if (color.active) picker = NSColorPanel.sharedColorPanel;
  }
  NSPanel *front = picker.visible ? picker : font;
  if (picker.visible && font.visible) {
    // 应用的 orderedWindows 不包含这些浮动面板。
    NSArray *order = [NSWindow windowNumbersWithOptions:0];
    if ([order indexOfObject:@(font.windowNumber)] < [order indexOfObject:@(picker.windowNumber)]) front = font;
  }
  if (front.visible) [front performClose:self];
}

- (void)closeListPanels {
  for (SettingsColor *color in _listColors) {
    if (!color.active) continue;
    [color deactivate];
    [NSColorPanel.sharedColorPanel orderOut:nil];
  }
  NSFontManager *manager = NSFontManager.sharedFontManager;
  if (manager.target != self) return;
  manager.target = nil;
  [[manager fontPanel:NO] orderOut:nil];
}

- (void)changeFont:(NSFontManager *)sender {
  if (_page != 5 || ![_displayedSkin isEqual:_skins.selectedName]) return;
  NSFont *font = [sender convertFont:_skins.playlistView.listFont];
  if (!font) return;
  _listFont.stringValue = font.familyName ?: font.fontName;
}

- (void)changeListFontSize:(SettingsNumberField *)sender {
  if (sender != _listFontSize || ![_displayedSkin isEqual:_skins.selectedName]) return;
  double value = sender.validatedValue;
  [sender displayValue:value];
  if (value == sender.savedValue) return;
  sender.savedValue = value;
  // 字号即时生效，字体输入框中的草稿只由「全部保存」提交。
  NSString *family = _skins.playlistView.listFontFamily;
  NSString *font = [NSString stringWithFormat:@"-%g,0,0,0,400,0,0,0,0,0,0,0,0,%@", value, family];
  [self saveListStyle:@"Font" value:font];
}

- (void)changeRowHeight:(SettingsNumberField *)sender {
  if (sender != _rowHeight || ![_displayedSkin isEqual:_skins.selectedName]) return;
  double value = sender.validatedValue;
  [sender displayValue:value];
  if (value == sender.savedValue) return;
  sender.savedValue = value;
  [self saveListStyle:sender.identifier value:sender.stringValue];
}

- (void)changeStyle:(NSColorWell *)sender {
  if (![_displayedSkin isEqual:_skins.selectedName] || sender.window != self.window) return;
  [self saveListStyle:sender.identifier value:hex(sender.color)];
}

- (void)saveListStyle:(NSString *)field value:(NSString *)value {
  [self saveListStyleValue:@{field:value}];
}

- (BOOL)saveListStyleValue:(NSDictionary<NSString *, NSString *> *)values {
  NSString *file = _displayedSkin.length ? [_displayedSkin stringByAppendingString:@".xml"] : @"Default.xml";
  NSURL *folder = [_data URLByAppendingPathComponent:@"Skin"];
  AppearanceSettings *layout = [[AppearanceSettings alloc] initWithFile:[folder URLByAppendingPathComponent:file]];
  if ([layout saveValues:values inSection:@"PlayList"]) {
    [_skins.playlistView refreshStyle];
    [self status];
    return YES;
  } else {
    [self reloadPage];
    [self showError:layout.warning];
    return NO;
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

- (void)changeDevice:(NSControl *)sender {
  if (sender == _deviceOutput) {
    AudioOutput *output = _deviceOutput.selectedItem.representedObject;
    if (!output.selectable || ![_skins.playback selectOutputUID:output.selectionUID])
      [self reloadPage];
    [self status];
    return;
  }
  NSString *key = sender.identifier;
  id value = nil;
  if ([sender isKindOfClass:NSPopUpButton.class])
    value = @(((NSPopUpButton *)sender).selectedItem.tag ?: ((NSPopUpButton *)sender).indexOfSelectedItem);
  else if (sender == _deviceBuffer) {
    NSInteger number = std::clamp<NSInteger>(_deviceBuffer.validatedValue, 100, 5000);
    _deviceBuffer.integerValue = _deviceBuffer.stepper.integerValue = number;
    _deviceBuffer.savedValue = number;
    value = @(number);
  }
  else if ([sender isKindOfClass:NSButton.class])
    value = @(((NSButton *)sender).state);
  if (!key || !value || ![_settings saveValues:@{key:value} inSection:@"Device"]) {
    [self reloadPage];
    return;
  }
  if (sender == _deviceChannels)
    _deviceNormalize.enabled = _deviceChannels.indexOfSelectedItem != 0;
  if (sender == _deviceRate)
    _deviceAlgorithm.enabled = _deviceRate.selectedItem.tag > 0;
  [_skins.playback reloadDeviceOptions];
  [self status];
}

- (void)populateOutputChoices {
  [_deviceOutput removeAllItems];
  _deviceOutput.autoenablesItems = NO;
  for (AudioOutput *output in _skins.playback.outputChoices) {
    NSMenuItem *item = [_deviceOutput.menu addItemWithTitle:output.name action:nil keyEquivalent:@""];
    item.representedObject = output;
    item.enabled = output.selectable;
    if (output.selected) [_deviceOutput selectItem:item];
  }
}

- (void)outputsChanged:(NSNotification *)notification {
  if (_page != 11) return;
  [self populateOutputChoices];
  if (!_deviceInfoValues || !_deviceOutput) return;
  NSArray<NSArray<NSString *> *> *info = outputInfoForDevice(_deviceOutput.selectedItem.representedObject);
  NSUInteger count = MIN(_deviceInfoValues.count, info.count);
  for (NSUInteger index = 0; index < count; ++index) {
    NSTextField *value = _deviceInfoValues[index];
    value.stringValue = info[index][1];
    value.toolTip = info[index][1];
  }
}

- (void)device {
  NSDictionary *values = [_settings valuesInSection:@"Device"];
  NSInteger (^integer)(NSString *, NSInteger) = ^NSInteger(NSString *key, NSInteger fallback) {
    NSInteger value = [values[key] integerValue];
    return values[key] ? value : fallback;
  };
  [self group:@"选项"];
  _deviceOutput = [[SettingsPopup alloc] initWithFrame:NSZeroRect pullsDown:NO];
  _deviceOutput.identifier = @"OutputDevice";
  [self populateOutputChoices];

  NSArray *channels = @[@"源输入", @"单声道", @"立体声"];
  _deviceChannels = choices(channels, std::clamp<NSInteger>(integer(@"OutputChannels", 0), 0, 2));
  _deviceChannels.identifier = @"OutputChannels";
  _deviceNormalize = toggle([values[@"NormalizeMatrix"] boolValue]);
  _deviceNormalize.identifier = @"NormalizeMatrix";
  _deviceNormalize.enabled = _deviceChannels.indexOfSelectedItem != 0;
  NSArray *rates = @[@"源输入", @"跟随设备", @"8000 Hz", @"11025 Hz", @"16000 Hz",
                     @"22050 Hz", @"24000 Hz", @"32000 Hz", @"44100 Hz", @"48000 Hz",
                     @"64000 Hz", @"88200 Hz", @"96000 Hz"];
  NSArray<NSNumber *> *rateTags = @[@0, @-1, @8000, @11025, @16000, @22050, @24000,
                                    @32000, @44100, @48000, @64000, @88200, @96000];
  NSInteger savedRate = integer(@"ResampleRate", 0);
  NSInteger rateIndex = [rateTags indexOfObject:@(savedRate)];
  if (rateIndex == NSNotFound) rateIndex = 0;
  _deviceRate = choices(rates, rateIndex);
  _deviceRate.identifier = @"ResampleRate";
  for (NSInteger index = 0; index < NSInteger(rateTags.count); ++index)
    [_deviceRate itemAtIndex:index].tag = rateTags[index].integerValue;
  NSArray *algorithms = @[@"线性（最低）", @"8 点 sinc", @"16 点 sinc（默认）", @"32 点 sinc", @"64 点 sinc（最高）"];
  _deviceAlgorithm = choices(algorithms, std::clamp<NSInteger>(integer(@"ResampleQuality", 2), 0, 4));
  _deviceAlgorithm.identifier = @"ResampleQuality";
  _deviceAlgorithm.enabled = _deviceRate.selectedItem.tag > 0;

  auto single = [&](NSString *title, NSControl *control, CGFloat controlWidth = 260.) {
    const CGFloat y = 10 + _used;
    if ([control isKindOfClass:SettingsCheck.class]) {
      NSButton *button = (NSButton *)control;
      button.title = title;
      [button sizeToFit];
      place(_group, button, 10, y + 1, NSWidth(button.frame) + 6, 22);
    } else {
      NSTextField *name = label(title);
      place(_group, name, 10, y + 3, 74, 20);
      place(_group, control, 90, y + 1, controlWidth, 22);
    }
    control.accessibilityLabel = title;
    control.target = self;
    control.action = @selector(changeDevice:);
    _used += rowHeight;
    _y += rowHeight;
    [_box setFrameSize:NSMakeSize(formWidth, 19 + _used)];
  };
  single(@"输出设备", _deviceOutput, 260);
  _deviceBuffer = [[SettingsNumberField alloc] initWithKey:@"BufferDuration" value:integer(@"BufferDuration", 500)
    min:100 max:5000 increment:50 label:@"输出缓冲（毫秒）"];
  _deviceBuffer.target = self;
  _deviceBuffer.action = @selector(changeDevice:);
  _deviceBuffer.toolTip = @"输入 100 至 5000 毫秒，步长 50";
  _deviceBuffer.savedValue = integer(@"BufferDuration", 500);
  place(_group, label(@"输出缓冲"), 10, 10 + _used + 3, 74, 20);
  place(_group, _deviceBuffer, 90, 10 + _used + 1, 44, 22);
  place(_group, _deviceBuffer.stepper, 134, 10 + _used + 1, 18, 22);
  place(_group, label(@"毫秒"), 157, 10 + _used + 3, 40, 20);
  _used += rowHeight;
  _y += rowHeight;
  [_box setFrameSize:NSMakeSize(formWidth, 19 + _used)];
  _half = NO;

  auto pair = [&](NSString *leftTitle, NSControl *left, CGFloat leftWidth,
                  NSString *rightTitle, NSControl *right, CGFloat rightWidth) {
    const CGFloat y = 10 + _used;
    NSTextField *leftName = label(leftTitle);
    place(_group, leftName, 10, y + 3, 74, 20);
    place(_group, left, 90, y + 1, leftWidth, 22);
    left.accessibilityLabel = leftTitle;
    left.target = self;
    left.action = @selector(changeDevice:);
    if ([right isKindOfClass:SettingsCheck.class]) {
      NSButton *check = (NSButton *)right;
      check.title = rightTitle;
      [check sizeToFit];
      check.accessibilityLabel = rightTitle;
      check.target = self;
      check.action = @selector(changeDevice:);
      place(_group, check, 250, y + 1, MAX(rightWidth, NSWidth(check.frame)), 22);
    } else {
      NSTextField *rightName = label(rightTitle);
      place(_group, rightName, 250, y + 3, 72, 20);
      place(_group, right, 328, y + 1, rightWidth, 22);
      right.accessibilityLabel = rightTitle;
      right.target = self;
      right.action = @selector(changeDevice:);
    }
    _used += rowHeight;
    _y += rowHeight;
    [_box setFrameSize:NSMakeSize(formWidth, 19 + _used)];
  };
  pair(@"输出声道", _deviceChannels, 120, @"标准化矩阵", _deviceNormalize, 120);
  pair(@"重采样率", _deviceRate, 120, @"采样品质", _deviceAlgorithm, 145);
  _half = NO;

  [self group:@"设备信息"];
  NSArray<NSArray<NSString *> *> *info = outputInfoForDevice(_deviceOutput.selectedItem.representedObject);
  _deviceInfoValues = [NSMutableArray arrayWithCapacity:info.count];
  const CGFloat tableWidth = formWidth - 20;
  const CGFloat row = 23;
  NSBox *table = [NSBox new];
  table.boxType = NSBoxCustom;
  table.cornerRadius = 0;
  table.borderColor = NSColor.separatorColor;
  table.fillColor = NSColor.clearColor;
  place(_group, table, 10, 10, tableWidth, row * info.count);
  for (NSUInteger index = 0; index < info.count; ++index) {
    CGFloat y = row * index;
    if (index) rule(_group, 10, 10 + y, tableWidth, 1);
    NSTextField *name = label(info[index][0]);
    NSTextField *value = label(info[index][1]);
    name.textColor = NSColor.secondaryLabelColor;
    value.lineBreakMode = NSLineBreakByTruncatingMiddle;
    value.toolTip = info[index][1];
    place(_group, name, 20, 10 + y + 2, 105, 20);
    place(_group, value, 135, 10 + y + 2, tableWidth - 145, 20);
    [_deviceInfoValues addObject:value];
  }
  _used = row * info.count + 20;
  _y += _used;
  [_box setFrameSize:NSMakeSize(formWidth, 19 + _used)];
  [self note:@"输出设备不可用时停止播放。重新连接后，请手动播放。"];
}

- (void)skin {
  [self group:@"本地皮肤"];
  NSArray<NSMenuItem *> *items = _skins.skinMenu.itemArray;
  _skinPicker = choices(@[], -1);
  for (NSMenuItem *item in items) {
    [_skinPicker.menu addItemWithTitle:item.title action:nil keyEquivalent:@""].representedObject = item.representedObject;
    if (item.state) [_skinPicker selectItem:_skinPicker.lastItem];
  }
  [_skinPicker setFrameSize:NSMakeSize(formWidth - 102, 22)];
  _skinPicker.identifier = @"PackageName";
  [self row:@"选择皮肤" control:_skinPicker action:items.count ? @selector(preview:) : nullptr];
  NSButton *folder = button(@"打开皮肤目录");
  folder.identifier = @"Skin";
  folder.toolTip = [_data URLByAppendingPathComponent:@"Skin"].path;
  [self row:@"皮肤文件" control:folder action:@selector(openDataFolder:)];
  _skinFile = label(@"");
  _skinFile.identifier = @"SkinFile";
  _skinFile.accessibilityLabel = @"皮肤文件";
  _skinFile.selectable = YES;
  _skinFile.lineBreakMode = NSLineBreakByTruncatingMiddle;
  CGFloat x = NSMinX(_skinPicker.frame);
  place(_group, _skinFile, x, NSMinY(folder.frame) + 2, NSMinX(folder.frame) - x - 8, 20);
  [self group:@"主面板预览"];
  _preview = [NSImageView new];
  _preview.imageScaling = NSImageScaleProportionallyDown;
  constexpr CGFloat previewHeight = 178;
  [_box setFrameSize:NSMakeSize(formWidth, previewHeight + 16)];
  place(_group, _preview, 12, 8, formWidth - 24, previewHeight);
  _y = NSMaxY(_box.frame);
  auto info = [&](NSString *title, NSString *key, NSInteger row) {
    CGFloat y = _y + 8 + 21 * row;
    NSTextField *caption = label(title);
    caption.textColor = NSColor.secondaryLabelColor;
    place(_form, caption, _margin + 10, y, 36, 20);
    NSTextField *value = label(@"");
    value.identifier = key;
    value.accessibilityLabel = title;
    value.selectable = YES;
    place(_form, value, _margin + 52, y, formWidth - 160, 20);
    return value;
  };
  _skinName = info(@"名称", @"SkinName", 0);
  _author = info(@"作者", @"SkinAuthor", 1);
  _homepage = info(@"主页", @"SkinHomepage", 2);
  _email = info(@"邮箱", @"SkinEmail", 3);
  _apply = button(@"应用皮肤");
  _apply.identifier = @"applySkin";
  _apply.target = self;
  _apply.action = @selector(applySkin:);
  place(_form, _apply, _margin + formWidth - 100, _y + 6, 100, 26);
  _y += 8 + 4 * 21;
  [self preview:nil];
}

- (void)preview:(id)sender {
  NSString *name = _skinPicker.selectedItem.representedObject;
  SkinPanel *panel = [_skins previewSkin:name];
  _preview.image = nil;
  _apply.enabled = panel && ![name isEqual:_skins.selectedName];
  auto show = [](NSTextField *field, NSString *text) {
    field.stringValue = text.length ? text : @"—";
    field.toolTip = text.length ? text : nil;
  };
  show(_skinFile, name.length ? name : @"Default.skn（内置）");
  show(_skinName, panel ? panel.skinName : @"无法读取此皮肤，已保留当前皮肤。");
  show(_author, panel.author);
  show(_homepage, panel.homepage);
  show(_email, panel.email);
  if (!panel) return;
  NSBitmapImageRep *rep = [panel bitmapImageRepForCachingDisplayInRect:panel.bounds];
  [panel cacheDisplayInRect:panel.bounds toBitmapImageRep:rep];
  NSImage *image = [[NSImage alloc] initWithSize:panel.bounds.size];
  [image addRepresentation:rep];
  _preview.image = image;
}

- (void)applySkin:(id)sender {
  if (![_skins selectSkin:_skinPicker.selectedItem.representedObject]) {
    [self showError:@"皮肤加载失败，已保留当前皮肤。"];
    return;
  }
  [self reloadPage];
}

- (void)fullscreen {
  NSDictionary *fs = _skins.visual.fullscreen;
  [self group:@"视觉效果与歌词同屏显示"];
  place(_group,label(@"视觉效果"),10,13,70,20);
  _layoutMode = [self visualPopup:@"edit_visual_type" titles:@[@"梦幻星空",@"频谱分析",@"示波显示",@"专辑封面"]
    values:@[@1,@2,@3,@4] value:[fs[@"edit_visual_type"] intValue] x:82 y:10 width:134];
  [self visualCheck:@"unified" title:@"对所有视觉效果使用统一设置" value:[fs[@"unified"] boolValue] x:242 y:10];
  place(_group,label(@"位置布局"),10,42,70,20);
  _layoutPosition = [self visualPopup:@"rel_" titles:@[@"重叠",@"并列（歌词在上）",@"并列（歌词在下）",
    @"并列（歌词在左）",@"并列（歌词在右）"] values:nil value:0 x:82 y:39 width:145];
  place(_group,label(@"歌词占据屏幕"),242,42,94,20);
  _layoutPercent = [self visualPopup:@"pct_" titles:@[@"10%",@"20%",@"25%",@"30%",@"40%",@"50%",@"60%",@"70%",@"80%",@"100%"]
    values:@[@10,@20,@25,@30,@40,@50,@60,@70,@80,@100] value:100 x:342 y:39 width:86];
  [self syncLayoutSlot];
  [self visualGroupHeight:54];

  [self group:@"歌词全屏显示"];
  _fullscreenChecks = [NSMutableArray new];
  place(_group,label(@"字体"),10,13,36,20);
  _fsFont = [NSTextField textFieldWithString:fs[@"lyric_font_family"] ?: @""];
  _fsFont.identifier = @"lyric_font_family";
  _fsFont.usesSingleLineMode = YES;
  _fsFont.cell.scrollable = YES;
  place(_group,_fsFont,50,10,298,22);
  place(_group,label(@"字号"),358,13,37,20);
  [self visualNumber:@"lyric_font_size" title:@"字号" values:fs min:12 max:96 step:1 x:400 y:10];
  place(_group,label(@"淡入淡出"),10,41,70,20);
  [self visualPopup:@"lyric_fade_mode" titles:@[@"无",@"1/16 高度",@"1/8 高度",@"1/4 高度"] values:nil
    value:[fs[@"lyric_fade_mode"] intValue] x:82 y:38 width:110];
  place(_group,label(@"垂直行距"),242,41,70,20);
  [self visualNumber:@"lyric_line_space" title:@"垂直行距" values:fs min:0 max:64 step:1 x:314 y:38];
  place(_group,label(@"像素"),382,41,40,20);
  [self visualCheck:@"lyric_fade_current" title:@"淡入淡出当前行的歌词" value:[fs[@"lyric_fade_current"] boolValue] x:10 y:66];
  [self visualCheck:@"lyric_karaoke" title:@"卡拉OK方式显示当前行歌词" value:[fs[@"lyric_karaoke"] boolValue] x:242 y:66];
  [self visualCheck:@"lyric_transparent" title:@"透明背景并穿透鼠标点击" value:[fs[@"lyric_transparent"] boolValue] x:10 y:93];
  [self visualCheck:@"lyric_auto_font" title:@"自动调整字体以适应歌词宽度" value:[fs[@"lyric_auto_font"] boolValue] x:242 y:93];
  place(_group,label(@"颜色"),10,124,36,20);
  NSArray *keys = @[@"lyric_color_text",@"lyric_color_hilight",@"lyric_color_bg"];
  for (int i=0; i<3; ++i)
    [self visualColor:keys[i] title:@[@"普通",@"加亮",@"背景"][i] value:fs[keys[i]] x:50+i*61 y:121 width:58];
  place(_group,label(@"对齐方式"),242,124,70,20);
  [self visualPopup:@"lyric_align" titles:@[@"左对齐",@"居中",@"右对齐"] values:nil
    value:[fs[@"lyric_align"] intValue] x:314 y:121 width:110];
  [self visualGroupHeight:136];

  [self group:@"渲染选项"];
  place(_group,label(@"显示模式"),10,13,70,20);
  _displayMode = [self visualPopup:@"display_mode" titles:@[@"全屏",@"窗口"] values:nil
    value:[fs[@"display_mode"] intValue] x:82 y:10 width:110];
  [self visualGroupHeight:25];
}

- (void)clearPageControls {
  _visualNumbers = nil;
  _fullscreenChecks = nil;
  _displayMode = nil;
  _visualMode = _layoutMode = _layoutPosition = _layoutPercent = nil;
  _fsFont = _fpsLabel = nil;
  _scale = nil;
  _snap = _slide = _resume = nil;
  _distance = _interval = _rowHeight = nil;
  _speedMenu = nil;
  _speedCustom = nil;
  [self closeListPanels];
  _listColors = nil;
  _skinPicker = nil;
  _tagTitle = _defaultTitle = nil;
  _listFont = nil;
  _listFontSize = nil;
  _preview = nil;
  _skinFile = _skinName = _author = _homepage = _email = nil;
  _apply = nil;
}

- (void)reloadPage {
  if (_page == 5) [self closeListPanels];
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
