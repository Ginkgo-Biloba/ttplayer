#import "VisualController.h"
#import "MetalVisual.h"
#import "FullscreenLyrics.h"
#import "AppearanceSettings.h"
#import "Playback.h"
#import "SkinController.h"
#import "SkinPanel.h"
#import "PlayerMenus.h"
#include "spectrum_analyzer.hpp"
#include <fileref.h>
#include <tbytevectorstream.h>
#include <tvariant.h>

NSString *TTLayoutSlot(NSDictionary *fullscreen, NSInteger mode) {
  if ([fullscreen[@"unified"] boolValue]) return @"all";
  return @[@"all", @"star", @"spec", @"wave", @"album"][std::clamp<NSInteger>(mode, 1, 4)];
}

NSColor *TTVisualColor(NSString *hex) {
  unsigned rgb = 0;
  if (hex.length) sscanf(hex.UTF8String, "#%6x", &rgb);
  return [NSColor colorWithSRGBRed:(rgb >> 16) / 255. green:((rgb >> 8) & 255) / 255.
                             blue:(rgb & 255) / 255. alpha:1];
}

namespace {
simd_float4 color(NSString *hex) {
  NSColor *rgb = TTVisualColor(hex);
  return {float(rgb.redComponent),float(rgb.greenComponent),float(rgb.blueComponent),1};
}

NSData *picture(const TagLib::FileRef &file) {
  if (file.isNull()) return nil;
  NSData *result = nil;
  for (const auto &item : file.complexProperties("PICTURE")) {
    auto bytes = item.value("data").toByteVector();
    if (bytes.isEmpty()) continue;
    bool front = item.value("pictureType").toString() == "Front Cover";
    if (!result || front) result = [NSData dataWithBytes:bytes.data() length:bytes.size()];
    if (front) break;
  }
  return result;
}
NSData *artwork(const playlist::Track &track) {
  auto source = playlist::resolve(track);
  if (source.bytes.empty())
    return source.file.empty() ? nil : picture(TagLib::FileRef(source.file.c_str(), false));
  TagLib::ByteVectorStream data(TagLib::ByteVector(
      reinterpret_cast<const char *>(source.bytes.data()), source.bytes.size()));
  return picture(TagLib::FileRef(&data, false));
}
}

@interface VisualWindow : NSWindow
@end
@implementation VisualWindow
- (BOOL)canBecomeKeyWindow { return !self.ignoresMouseEvents; }
- (BOOL)canBecomeMainWindow { return !self.ignoresMouseEvents; }
@end

@interface VisualController (LyricInteraction)
- (void)draw;
- (void)seekLyrics:(int64_t)time;
@end

@interface VisualScreen : MetalVisual
@property(nonatomic,weak) VisualController *owner;
@property(nonatomic) BOOL windowed;
@end

@implementation VisualScreen {
  NSPoint _anchor;
  NSRect _initial;
  unsigned _edges;
  BOOL _moving;
}
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent *)event { return YES; }
- (void)keyDown:(NSEvent *)event {
  if (event.keyCode == 53) [_owner exit];
  else [super keyDown:event];
}
- (NSPoint)lyricPoint:(NSEvent *)event {
  NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
  if (!self.flipped) p.y = NSHeight(self.bounds)-p.y;
  return p;
}
- (void)mouseDown:(NSEvent *)event {
  NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
  [self.lyrics beginDragAt:[self lyricPoint:event]];
  _initial = self.window.frame;
  _anchor = [self.window convertPointToScreen:event.locationInWindow];
  _edges = _windowed ? (p.x < 6 ? 1 : p.x > NSWidth(self.bounds)-6 ? 2 : 0) |
    (p.y < 6 ? 4 : p.y > NSHeight(self.bounds)-6 ? 8 : 0) : 0;
}
- (void)mouseDragged:(NSEvent *)event {
  if (!_edges) {
    if ([self.lyrics dragTo:[self lyricPoint:event]]) [_owner draw];
    return;
  }
  NSPoint p = [self.window convertPointToScreen:event.locationInWindow];
  CGFloat dx = p.x-_anchor.x, dy = p.y-_anchor.y;
  NSRect r = _initial;
  if (_edges & 1) { r.size.width = MAX(320,NSWidth(_initial)-dx); r.origin.x = NSMaxX(_initial)-NSWidth(r); }
  if (_edges & 2) r.size.width = MAX(320,NSWidth(_initial)+dx);
  if (_edges & 4) { r.size.height = MAX(240,NSHeight(_initial)-dy); r.origin.y = NSMaxY(_initial)-NSHeight(r); }
  if (_edges & 8) r.size.height = MAX(240,NSHeight(_initial)+dy);
  [self.window setFrame:r display:YES];
}
- (void)mouseUp:(NSEvent *)event {
  int64_t target = self.lyrics ? [self.lyrics endDrag] : -1;
  if (!_edges && target >= 0) [_owner seekLyrics:target];
  else if (!_edges && _owner.content != 1) [_owner cycle];
  _edges = 0;
}
- (void)resetCursorRects {
  if (!_windowed) return;
  for (CGFloat x : {0.,NSWidth(self.bounds)-6})
    [self addCursorRect:NSMakeRect(x,0,6,NSHeight(self.bounds)) cursor:NSCursor.resizeLeftRightCursor];
  for (CGFloat y : {0.,NSHeight(self.bounds)-6})
    [self addCursorRect:NSMakeRect(0,y,NSWidth(self.bounds),6) cursor:NSCursor.resizeUpDownCursor];
}
- (void)rightMouseDown:(NSEvent *)event {
  _anchor = [self.window convertPointToScreen:event.locationInWindow];
  _initial = self.window.frame;
  _moving = NO;
}
- (void)rightMouseDragged:(NSEvent *)event {
  if (!_windowed) return;
  NSPoint p = [self.window convertPointToScreen:event.locationInWindow];
  CGFloat dx = p.x-_anchor.x, dy = p.y-_anchor.y;
  if (!_moving && MAX(fabs(dx),fabs(dy)) <= 3) return;
  _moving = YES;
  [self.window setFrameOrigin:NSMakePoint(NSMinX(_initial)+dx, NSMinY(_initial)+dy)];
}
- (void)rightMouseUp:(NSEvent *)event {
  if (!_moving) [NSMenu popUpContextMenu:self.menu withEvent:event forView:self];
}
@end

@interface VisualController () <NSWindowDelegate>
@end
@implementation VisualController {
  __weak SkinController *_owner;
  AppearanceSettings *_layout;
  NSDictionary *_skinStyle;
  MetalVisual *_small;
  VisualScreen *_screen;
  NSTimer *_timer;
  NSRect _savedWindow;
  NSApplicationPresentationOptions _presentation;
  BOOL _hiddenPanels, _restorePlayer;
  id<MTLDevice> _device;
  id<MTLTexture> _cover;
  NSUInteger _artTrackRevision, _artRevision, _lyricRevision;
  id _escapeMonitor;
  visual::Frame _frame;
  tt::visual::SpectrumAnalyzer _analyzer;
  CFTimeInterval _last, _stopTime;
  audio::State _state;
}

- (instancetype)initWithOwner:(SkinController *)owner {
  if (!(self = [super init])) return nil;
  _owner = owner;
  _device = MTLCreateSystemDefaultDevice();
  [self loadOptions];
  return self;
}

- (void)dealloc {
  if (_escapeMonitor) [NSEvent removeMonitor:_escapeMonitor];
  [_timer invalidate];
  if (_hiddenPanels) NSApp.presentationOptions = _presentation;
}

- (void)loadOptions {
  AppearanceSettings *settings = _owner.playback.settings;
  NSDictionary *savedFullscreen = [settings valuesInSection:@"fullscreen"];
  NSMutableDictionary *options = [@{@"visual_mode":@2, @"visual_fps":@30, @"spectrum_bars":@256,
    @"render_scale_percent":savedFullscreen[@"render_scale_percent"] ?: @100,
    @"spectrum_peak_hold":@1, @"scope_samples":@512, @"scope_line_width":@6,
    @"dream_logical_preset":@5} mutableCopy];
  [options addEntriesFromDictionary:[settings valuesInSection:@"visual"]];
  _options = options;
  _mode = std::clamp([options[@"visual_mode"] intValue],0,4);
  _frame.mode = int(_mode);
  _frame.logicalPixels = visual::pixels[std::clamp([options[@"dream_logical_preset"] intValue],0,6)];
  _frame.width = std::clamp([options[@"scope_line_width"] floatValue],.5f,16.f);
  NSMutableDictionary *fs = [@{@"unified":@1, @"edit_visual_type":@1, @"display_mode":@0,
    @"lyric_font_size":@28, @"lyric_font_family":@"",
    @"lyric_align":@1, @"lyric_fade_mode":@1, @"lyric_line_space":@6,
    @"lyric_fade_current":@1, @"lyric_karaoke":@1, @"lyric_transparent":@0, @"lyric_auto_font":@1,
    @"lyric_color_text":@"#80A6D5", @"lyric_color_hilight":@"#FFFFFF", @"lyric_color_bg":@"#000000"} mutableCopy];
  [fs addEntriesFromDictionary:savedFullscreen];
  [fs removeObjectForKey:@"render_scale_percent"];
  _fullscreen = fs;
  _screen.lyrics.options = fs;
}

- (void)loadStyle {
  NSMutableDictionary *style = [@{@"SpectrumPeakColor":@"#FF8080", @"SpectrumTopColor":@"#FF8080",
    @"SpectrumMidColor":@"#008000", @"SpectrumBtmColor":@"#004040", @"BlurScopeColor":@"#40D8F0",
    @"TextColor":@"#345986", @"Blur":@1, @"BlurSpeed":@3} mutableCopy];
  [style addEntriesFromDictionary:_skinStyle];
  [style addEntriesFromDictionary:[_layout valuesInSection:@"Visual"]];
  _style = style;
  _frame.top = color(style[@"SpectrumTopColor"]);
  _frame.mid = color(style[@"SpectrumMidColor"]);
  _frame.bottom = color(style[@"SpectrumBtmColor"]);
  _frame.peak = color(style[@"SpectrumPeakColor"]);
  _frame.wave = color(style[@"BlurScopeColor"]);
  int speed = [style[@"BlurSpeed"] intValue];
  _frame.fade = ![style[@"Blur"] boolValue] ? 0 : speed <= 1 ? 1 : speed >= 5 ? 3 : 2;
}

- (void)attach:(SkinPanel *)panel layout:(AppearanceSettings *)layout style:(NSDictionary *)style {
  _skinStyle = style;
  [_small removeFromSuperview];
  _small = nil;
  _layout = layout;
  if (!NSIsEmptyRect(panel.visualBounds) && _device) {
    _small = [[MetalVisual alloc] initWithFrame:panel.visualBounds device:_device];
    _small.embedded = YES;
    [panel addSubview:_small];
  }
  [self loadStyle];
  [self refresh];
}

- (BOOL)save:(NSDictionary *)values section:(NSString *)section {
  BOOL style = [section isEqual:@"Visual"];
  AppearanceSettings *settings = style ? _layout : _owner.playback.settings;
  if (![settings saveValues:values inSection:section]) return NO;
  NSInteger oldMode = _mode;
  if (style) [self loadStyle]; else [self loadOptions];
  if (oldMode != _mode) {
    [self resetHistory];
    _artTrackRevision = 0;
    _cover = nil;
    ++_artRevision;
  }
  if (_content && (values[@"display_mode"] || (_content == 1 && values[@"lyric_transparent"]))) {
    NSWindow *settings = _owner.settingsWindow;
    BOOL editing = settings.keyWindow;
    [self displayWindow];
    if (editing) [settings makeKeyAndOrderFront:nil];
  }
  if (values[@"visual_fps"]) { [_timer invalidate]; _timer = nil; }
  [self refresh];
  [self draw];
  return YES;
}

- (void)cycle {
  [self save:@{@"visual_mode":@(_mode == 1 ? 2 : _mode == 2 ? 3 : 1)} section:@"visual"];
}

- (void)displayWindow {
  BOOL windowed = [_fullscreen[@"display_mode"] boolValue];
  NSScreen *screen = _owner.window.screen ?: NSScreen.mainScreen;
  if (_window.visible && _screen.windowed) _savedWindow = _window.frame;
  BOOL transparent = _content == 1 && [_fullscreen[@"lyric_transparent"] boolValue];
  [_screen.lyrics cancelDrag];
  _screen.lyrics.transparent = transparent;
  if (_window.ignoresMouseEvents != transparent) [_window orderOut:nil];
  _window.opaque = !transparent;
  _window.backgroundColor = transparent ? NSColor.clearColor : NSColor.blackColor;
  _window.ignoresMouseEvents = transparent;
  _window.level = transparent ? NSFloatingWindowLevel : NSNormalWindowLevel;
  _window.collectionBehavior = transparent ?
    NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorFullScreenAuxiliary :
    NSWindowCollectionBehaviorDefault;
  if (_escapeMonitor) {
    [NSEvent removeMonitor:_escapeMonitor];
    _escapeMonitor = nil;
  }
  if (transparent) {
    __weak VisualController *weak = self;
    _escapeMonitor = [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown handler:^NSEvent *(NSEvent *event) {
      VisualController *host = weak;
      if (host && event.keyCode == 53 && [event.window.contentView isKindOfClass:SkinPanel.class] &&
          ![event.window.firstResponder isKindOfClass:NSTextView.class]) {
        [host exit];
        return nil;
      }
      return event;
    }];
  }
  if ((windowed || transparent) && _hiddenPanels) {
    NSApp.presentationOptions = _presentation;
    _hiddenPanels = NO;
    if (_restorePlayer) [_owner show];
  }
  _screen.windowed = windowed;
  NSRect frame = screen.frame;
  if (windowed) {
    frame = _savedWindow;
    if (NSIsEmptyRect(frame) || !NSIntersectsRect(frame,screen.visibleFrame)) {
      NSRect area = screen.visibleFrame;
      frame = NSIntegralRect(NSInsetRect(area,NSWidth(area)/8,NSHeight(area)/8));
    }
  } else if (!transparent && !_hiddenPanels) {
    _presentation = NSApp.presentationOptions;
    NSApp.presentationOptions = NSApplicationPresentationAutoHideDock | NSApplicationPresentationAutoHideMenuBar;
    _hiddenPanels = YES;
    _restorePlayer = _owner.window.visible;
    for (NSString *key in @[@"lyric",@"equalizer",@"playlist"]) [[_owner windowForRole:key] orderOut:nil];
    [_owner.window orderOut:nil];
  }
  [_window setFrame:frame display:YES];
  [_window invalidateCursorRectsForView:_screen];
  if (transparent) [_window orderFront:nil];
  else {
    [_window makeKeyAndOrderFront:nil];
    [_window makeFirstResponder:_screen];
  }
}

- (void)enter:(NSInteger)content {
  if (!_device || (!_content && _owner.playback.visualState != audio::State::playing)) return;
  if (!_mode && content != 1) [self save:@{@"visual_mode":@2} section:@"visual"];
  if (!_window) {
    _window = [[VisualWindow alloc] initWithContentRect:NSMakeRect(0,0,640,480)
      styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO];
    _window.releasedWhenClosed = NO;
    _window.backgroundColor = NSColor.blackColor;
    _window.hasShadow = NO;
    _window.title = @"千千静听 · 全屏显示";
    _screen = [[VisualScreen alloc] initWithFrame:_window.contentView.bounds device:_device];
    _screen.owner = self;
    _window.contentView = _screen;
    _window.delegate = self;
  }
  BOOL show = !_content || _window.ignoresMouseEvents != (content == 1 && [_fullscreen[@"lyric_transparent"] boolValue]);
  _content = content;
  [_screen.lyrics cancelDrag];
  if (content == 2) _screen.lyrics = nil;
  else if (!_screen.lyrics) {
    _screen.lyrics = [FullscreenLyrics new];
    _screen.lyrics.options = _fullscreen;
    _lyricRevision = NSNotFound;
  }
  _screen.menu = [_owner popupForResource:391];
  if (show) [self displayWindow];
  [self refresh];
  [self draw];
}

- (void)windowDidResize:(NSNotification *)note { [self draw]; }
- (void)windowDidChangeBackingProperties:(NSNotification *)note { [self draw]; }
- (BOOL)windowShouldClose:(NSWindow *)sender { [self exit]; return NO; }

- (void)exit {
  if (!_content) return;
  if (_screen.windowed) _savedWindow = _window.frame;
  _content = 0;
  if (_escapeMonitor) {
    [NSEvent removeMonitor:_escapeMonitor];
    _escapeMonitor = nil;
  }
  _screen.lyrics = nil;
  [_window orderOut:nil];
  [_screen resetHistory];
  if (_hiddenPanels) {
    NSApp.presentationOptions = _presentation;
    _hiddenPanels = NO;
    if (_restorePlayer) [_owner show];
  }
  [self refresh];
}

- (void)seekLyrics:(int64_t)time {
  [_owner.playback seekToMs:time];
  [self draw];
}

- (void)loadLyrics {
  Playback *playback = _owner.playback;
  FullscreenLyrics *layer = _screen.lyrics;
  if (!layer || _lyricRevision == playback.trackRevision) return;
  const auto *track = playback.currentTrack;
  if (!track) return;
  _lyricRevision = playback.trackRevision;
  [layer setTimeline:nullptr];
  layer.fallback = [playback displayTitle:*track];
  playlist::Track copy = *track;
  NSUInteger revision = _lyricRevision;
  __weak VisualController *weak = self;
  __weak FullscreenLyrics *weakLayer = layer;
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0), ^{
    std::shared_ptr<const lyrics::Timeline> timeline;
    try {
      timeline = std::make_shared<lyrics::Timeline>(lyrics::load(copy));
    } catch (const std::exception &) {
      return;
    }
    dispatch_async(dispatch_get_main_queue(), ^{
      VisualController *host = weak;
      FullscreenLyrics *target = weakLayer;
      if (!host || !target || host->_screen.lyrics != target || host->_lyricRevision != revision) return;
      [target setTimeline:timeline];
      [host draw];
    });
  });
}

- (void)loadCover {
  Playback *playback = _owner.playback;
  auto track = playback.currentTrack;
  // 每次成功打开曲目都有新序号，包含同一 CUE 的子曲目和重新打开的文件。
  NSUInteger current = track ? playback.trackRevision : 0;
  if (_artTrackRevision == current) return;
  _artTrackRevision = current;
  NSUInteger revision = ++_artRevision;
  _cover = nil;
  if (!track) return;
  playlist::Track copy = *track;
  __weak VisualController *weak = self;
  auto device = _device;
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY,0), ^{
    NSData *data = artwork(copy);
    id<MTLTexture> texture = data ? [[[MTKTextureLoader alloc] initWithDevice:device]
      newTextureWithData:data options:@{MTKTextureLoaderOptionSRGB:@NO} error:nil] : nil;
    dispatch_async(dispatch_get_main_queue(), ^{
      VisualController *host = weak;
      if (!host || revision != host->_artRevision) return;
      host->_cover = texture;
      [host draw];
    });
  });
}

- (void)refresh {
  auto state = _owner.playback.visualState;
  BOOL stopped = state != _state && state == audio::State::stopped;
  if (state != _state) {
    _state = state;
    _stopTime = CACurrentMediaTime();
  }
  if (_mode == 4 && _device) [self loadCover];
  if (_screen.lyrics && state != audio::State::stopped) [self loadLyrics];
  BOOL animated = _mode && _mode != 4 && !(_hiddenPanels && _content == 1);
  BOOL active = _device && (animated || _screen.lyrics) &&
    (_state == audio::State::playing ||
    (_state == audio::State::stopped && _timer && CACurrentMediaTime()-_stopTime < 1.5));
  _small.hidden = !_mode || (_state == audio::State::stopped && !active && _mode != 4);
  if (!active) {
    if ((_timer || stopped) && _state == audio::State::stopped && _mode != 4) {
      [self resetHistory];
      if (_content && !_screen.lyrics) [self drawBlack];
    }
    [_timer invalidate];
    _timer = nil;
    if (_mode == 4 || !_mode || _screen.lyrics) [self draw];
  } else if (!_timer) {
    __weak VisualController *weak = self;
    _last = 0;
    int fps = std::clamp([_options[@"visual_fps"] intValue],10,60);
    _timer = [NSTimer timerWithTimeInterval:1./fps repeats:YES block:^(NSTimer *) {
      [weak draw];
    }];
    [NSRunLoop.mainRunLoop addTimer:_timer forMode:NSRunLoopCommonModes];
  }
}

- (void)resetHistory {
  [_small resetHistory];
  [_screen resetHistory];
  _analyzer.reset();
  _frame.samples.clear();
  _frame.bars.clear();
  _frame.peaks.clear();
}

- (void)drawBlack {
  visual::Frame blank;
  blank.mode = 0;
  [_screen presentFrame:blank layout:visual::Layout{2} cover:nil];
}

- (void)draw {
  if (!_device) return;
  Playback *playback = _owner.playback;
  _frame.playing = playback.visualState == audio::State::playing;
  _frame.paused = playback.visualState == audio::State::paused;
  double now = CACurrentMediaTime();
  _frame.dt = _last ? std::clamp(now-_last,.001,.1) : 1./30;
  _last = now;
  if (!_frame.playing && !_frame.paused && _timer && now-_stopTime > 1.5) {
    [self refresh];
    return;
  }
  if (!_content && (!_small.window.visible || _small.hidden)) return;
  BOOL needVisual = _content != 1 || (_small.window.visible && !_small.hidden);
  if (needVisual && _mode == 2) {
    int count = std::clamp([_options[@"spectrum_bars"] intValue],128,512);
    [playback readVisual:2 count:count samples:_frame.samples];
    _analyzer.update(_frame.samples,_frame.dt,_frame.playing,_frame.paused,count,
                     [_options[@"spectrum_peak_hold"] boolValue]);
    _frame.bars = _analyzer.bins();
    _frame.peaks = _analyzer.peaks();
  } else if (needVisual && _frame.playing && (_mode == 1 || _mode == 3)) {
    [playback readVisual:_mode count:[_options[@"scope_samples"] intValue] samples:_frame.samples];
  }
  if (_small.window.visible && !_small.hidden) {
    [_small presentFrame:_frame layout:visual::Layout{} cover:_cover];
  }
  if (_content && _window.visible) {
    if (_screen.lyrics) {
      _screen.lyrics.positionMs = playback.positionMs;
      _screen.lyrics.durationMs = playback.durationMs;
    }
    NSString *slot = TTLayoutSlot(_fullscreen, _mode);
    int pos = [_fullscreen[[@"rel_" stringByAppendingString:slot]] intValue];
    int pct = [(_fullscreen[[@"pct_" stringByAppendingString:slot]] ?: @100) intValue];
    visual::Layout layout{int(_content),pos,pct,[_options[@"render_scale_percent"] intValue]};
    [_screen presentFrame:_frame layout:layout cover:_cover];
  }
}
@end
