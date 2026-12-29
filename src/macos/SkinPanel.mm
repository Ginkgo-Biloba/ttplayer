#import "SkinPanel.h"
#import <ImageIO/ImageIO.h>
#include <miniz.h>
#include <pugixml.hpp>
#include <algorithm>
#include <string_view>

namespace {
class Package {
  mz_zip_archive zip{};
public:
  explicit Package(NSURL *url) {
    mz_zip_reader_init_file(&zip, url.fileSystemRepresentation, 0);
  }
  ~Package() { mz_zip_reader_end(&zip); }
  Package(const Package &) = delete;
  Package &operator=(const Package &) = delete;

  NSData *read(const char *name) {
    if (!name || !*name || !zip.m_pState) return nil;
    int index = mz_zip_reader_locate_file(&zip, name, nullptr, 0);
    mz_zip_archive_file_stat entry{};
    if (index < 0 || !mz_zip_reader_file_stat(&zip, index, &entry) ||
        !entry.m_uncomp_size || entry.m_uncomp_size > 16 * 1024 * 1024) return nil;
    NSMutableData *bytes = [NSMutableData dataWithLength:entry.m_uncomp_size];
    return mz_zip_reader_extract_to_mem(&zip, index, bytes.mutableBytes, bytes.length, 0)
      ? bytes : nil;
  }
};

NSString *skinXML(NSData *data) {
  if (!data || data.length > 1024 * 1024) return nil;
  NSString *text = [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];
  if (!text) {
    auto gb = CFStringConvertEncodingToNSStringEncoding(kCFStringEncodingGB_18030_2000);
    text = [[NSString alloc] initWithData:data encoding:gb];
  }
  // 旧包中存在未加引号的数字属性和紧挨前一个引号的属性名。
  text = [text stringByReplacingOccurrencesOfString:@"\"(?=[a-zA-Z_]+\\s*=)"
    withString:@"\" " options:NSRegularExpressionSearch range:NSMakeRange(0, text.length)];
  return [text stringByReplacingOccurrencesOfString:@"=([0-9]+)(?=\\s|/?>)"
    withString:@"=\"$1\"" options:NSRegularExpressionSearch range:NSMakeRange(0, text.length)];
}

// 将颜色键转换为透明像素，保留 PNG 原有的 Alpha。
NSImage *bitmap(NSData *data, unsigned key, unsigned frames = 1, unsigned index = 0, NSData **mask = nullptr) {
  if (!data || index >= frames) return nil;
  auto source = CGImageSourceCreateWithData((__bridge CFDataRef)data, nullptr);
  if (!source) return nil;
  NSDictionary *properties = CFBridgingRelease(CGImageSourceCopyPropertiesAtIndex(source, 0, nullptr));
  auto width = [properties[(__bridge NSString *)kCGImagePropertyPixelWidth] unsignedIntegerValue];
  auto height = [properties[(__bridge NSString *)kCGImagePropertyPixelHeight] unsignedIntegerValue];
  if (!width || !height || width > 16384 || height > 4096 || width * height > 16 * 1024 * 1024) {
    CFRelease(source);
    return nil;
  }
  bool png = [(__bridge NSString *)CGImageSourceGetType(source) isEqualToString:@"public.png"];
  auto image = CGImageSourceCreateImageAtIndex(source, 0, nullptr);
  CFRelease(source);
  if (!image) return nil;
  auto w = CGImageGetWidth(image) / frames;
  auto h = CGImageGetHeight(image);
  if (!w || !h || w > 4096 || h > 4096 || w * h > 4096 * 1024) {
    CGImageRelease(image);
    return nil;
  }
  auto rgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
  auto context = CGBitmapContextCreate(nullptr, w, h, 8, w * 4, rgb,
    static_cast<CGBitmapInfo>(kCGImageAlphaPremultipliedLast) | kCGBitmapByteOrder32Big);
  CGColorSpaceRelease(rgb);
  if (!context) {
    CGImageRelease(image);
    return nil;
  }
  CGContextDrawImage(context, CGRectMake(-CGFloat(w * index), 0, CGImageGetWidth(image), h), image);
  CGImageRelease(image);
  auto *rgba = static_cast<unsigned char *>(CGBitmapContextGetData(context));
  for (size_t i = 0; !png && i < w * h; ++i, rgba += 4) {
    if (rgba[3] == 255 && ((rgba[0] << 16) | (rgba[1] << 8) | rgba[2]) == int(key))
      std::fill_n(rgba, 4, 0);
  }
  if (mask) {
    auto bytes = static_cast<const unsigned char *>(CGBitmapContextGetData(context));
    NSMutableData *alpha = [NSMutableData dataWithLength:w * h];
    auto dst = static_cast<unsigned char *>(alpha.mutableBytes);
    for (size_t i = 0; i < w * h; ++i) dst[i] = bytes[4 * i + 3];
    *mask = alpha;
  }
  auto result = CGBitmapContextCreateImage(context);
  CGContextRelease(context);
  if (!result) return nil;
  NSImage *icon = [[NSImage alloc] initWithCGImage:result size:NSMakeSize(w, h)];
  CGImageRelease(result);
  return icon;
}

NSRect position(pugi::xml_node node, const char *attribute = "position") {
  double x, y, right, bottom;
  if (sscanf(node.attribute(attribute).value(), "%lf , %lf , %lf , %lf",
             &x, &y, &right, &bottom) != 4 ||
      !(x >= -4096 && y >= -4096 && x < right && y < bottom &&
        right <= 8192 && bottom <= 8192)) return NSZeroRect;
  return NSMakeRect(x, y, right - x, bottom - y);
}
}

NSImage *TTMenuIcon(NSURL *resources, unsigned int command) {
  for (NSString *stem in @[@"Menu130", @"Menu131", @"Menu148"]) {
    NSURL *base = [[resources URLByAppendingPathComponent:@"Icons"] URLByAppendingPathComponent:stem];
    NSData *commands = [NSData dataWithContentsOfURL:[base URLByAppendingPathExtension:@"toolbar"]];
    if (commands.length < 8) continue;
    const auto *items = static_cast<const uint16_t *>(commands.bytes);
    unsigned int frames = 0, selected = UINT_MAX;
    for (NSUInteger i = 4; i < commands.length / 2; ++i) {
      if (!items[i]) continue;
      if (items[i] == command) selected = frames;
      ++frames;
    }
    if (selected < frames) {
      NSData *strip = [NSData dataWithContentsOfURL:[base URLByAppendingPathExtension:@"bmp"]];
      return bitmap(strip, 0xc0c0c0, frames, selected);
    }
  }
  return nil;
}

@interface SkinControl : NSObject
@property NSRect frame;
@property NSRect anchor;
@property NSString *text;
@property NSDictionary *attributes;
@property BOOL led, left;
@property NSArray<NSImage *> *images;
@property NSData *mask;
@property NSImage *bar;
@property NSImage *fill;
@property BOOL checked, disabled, hidden, slider, vertical, decoration;
@property NSInteger value, maximum;
- (BOOL)contains:(NSPoint)point;
- (NSRect)thumb;
- (NSInteger)valueAt:(CGFloat)axis;
- (void)drawState:(NSInteger)state;
@end

static void draw(NSImage *image, NSRect target) {
  [image drawInRect:target fromRect:NSZeroRect operation:NSCompositingOperationSourceOver
           fraction:1 respectFlipped:YES hints:nil];
}

static NSRect centered(NSRect frame, NSSize size) {
  return NSMakeRect(floor(NSMidX(frame) - size.width / 2), floor(NSMidY(frame) - size.height / 2),
                    size.width, size.height);
}

@implementation SkinControl
- (BOOL)contains:(NSPoint)point {
  if (_hidden || _decoration || !NSPointInRect(point, _frame)) return NO;
  if (!_mask) return YES;
  NSUInteger x = point.x - _frame.origin.x, y = point.y - _frame.origin.y;
  NSUInteger offset = y * NSUInteger(_frame.size.width) + x;
  return offset < _mask.length && static_cast<const unsigned char *>(_mask.bytes)[offset];
}

// 原版绘制时两端各留一点，纵向反算值时则用整个高度。
- (NSInteger)extent {
  if (!_images.count) return 1;
  return _vertical ? _images.firstObject.size.height : _images.firstObject.size.width;
}

- (NSRect)thumb {
  NSRect strip = _frame;
  CGFloat size = _vertical ? NSHeight(strip) : NSWidth(strip);
  CGFloat value = _vertical ? _maximum - _value : _value;
  NSInteger offset = 1 + lround(value * (size - 2 - self.extent) / _maximum);
  if (_vertical) {
    strip.origin.y += MAX(0, offset);
    strip.size.height = self.extent;
  } else {
    strip.origin.x += MAX(0, offset);
    strip.size.width = self.extent;
  }
  return strip;
}

- (NSInteger)valueAt:(CGFloat)axis {
  CGFloat start = (_vertical ? NSMinY(_frame) : NSMinX(_frame) + 1) + self.extent / 2;
  CGFloat size = (_vertical ? NSHeight(_frame) : NSWidth(_frame) - 2) - self.extent;
  NSInteger v = lround((floor(axis) - start) * _maximum / MAX(1, size));
  return std::clamp<NSInteger>(_vertical ? _maximum - v : v, 0, _maximum);
}

- (void)drawState:(NSInteger)state {
  if (_hidden) return;
  if (_attributes) {
    NSRect rect = _frame;
    rect.origin.y += floor((rect.size.height - [_text sizeWithAttributes:_attributes].height) / 2);
    [_text drawInRect:rect withAttributes:_attributes];
    return;
  }
  if (_led) {
    NSRect rect = _frame;
    rect.size.width = _images.firstObject.size.width;
    for (NSUInteger i = 0; i < _text.length; ++i) {
      unichar ch = [_text characterAtIndex:i];
      int glyph = ch == ':' ? 10 : ch == '-' ? 11 : ch - '0';
      if (glyph >= 0 && glyph < 12) draw(_images[glyph], rect);
      rect.origin.x += rect.size.width;
    }
    return;
  }
  NSImage *image = _images.count == 4 ? _images[state] : _images.firstObject;
  if (!_slider) {
    draw(image, _frame);
    return;
  }
  [NSGraphicsContext saveGraphicsState];
  NSRectClip(_frame);
  draw(_bar, _frame);
  NSRect strip = self.thumb;
  if (_fill && (_value || _maximum != 10000)) {
    [NSGraphicsContext saveGraphicsState];
    NSRect crop = _frame;
    if (_vertical) {
      crop.origin.y = floor(NSMidY(strip));
      crop.size.height = NSMaxY(_frame) - crop.origin.y;
    } else {
      crop.size.width = floor(NSMidX(strip)) - NSMinX(_frame);
    }
    NSRectClip(crop);
    draw(_fill, centered(_frame, _fill.size));
    [NSGraphicsContext restoreGraphicsState];
  }
  if (image) draw(image, centered(strip, image.size));
  [NSGraphicsContext restoreGraphicsState];
}
@end

static NSArray<NSImage *> *frames(NSData *data, unsigned key, SkinControl *control) {
  if (!data) return nil;
  NSMutableArray *images = [NSMutableArray new];
  NSData *mask = nil;
  for (unsigned i = 0; i < 4; ++i) {
    NSImage *image = bitmap(data, key, 4, i, !i && !control.slider ? &mask : nullptr);
    if (!image) return nil;
    [images addObject:image];
  }
  control.mask = mask;
  return images;
}

@implementation SkinPanel {
  NSImage *_background;
  NSMutableArray<NSString *> *_order;
  NSMutableDictionary<NSString *, SkinControl *> *_controls;
  NSString *_pressed, *_hovered, *_focused;
  NSInteger _initial;
  CGFloat _grab, _scroll;
}

+ (NSDictionary<NSString *, SkinPanel *> *)panelsWithPackage:(NSURL *)url {
  Package package(url);
  NSString *xml = skinXML(package.read("Skin.xml"));
  pugi::xml_document doc;
  if (!xml || !doc.load_string(xml.UTF8String)) return nil;
  auto root = doc.child("skin");
  unsigned key = 0xff00ff;
  sscanf(root.attribute("transparent_color").value(), "#%6x", &key);
  NSMutableDictionary *result = [NSMutableDictionary new];
  for (NSString *role in @[@"player", @"playlist", @"equalizer", @"lyric", @"mini"]) {
    auto node = root.child([role stringByAppendingString:@"_window"].UTF8String);
    NSImage *background = bitmap(package.read(node.attribute("image").value()), key);
    if (!background) continue;
    NSRect layout = position(node);
    NSSize size = background.size;
    NSRect stretch = position(node, "resize_rect");
    if (!NSIsEmptyRect(stretch) && NSContainsRect({NSZeroPoint, size}, stretch) &&
        layout.size.width <= 4096 && layout.size.height <= 4096) {
      background.capInsets = NSEdgeInsetsMake(NSMinY(stretch), NSMinX(stretch),
        size.height - NSMaxY(stretch), size.width - NSMaxX(stretch));
      background.resizingMode = node.attribute("resize_tile").as_bool()
        ? NSImageResizingModeTile : NSImageResizingModeStretch;
      size.width = MAX(size.width, layout.size.width);
      size.height = MAX(size.height, layout.size.height);
    }
    SkinPanel *panel = [[self alloc] initWithFrame:{NSZeroPoint, size}];
    panel->_background = background;
    panel->_offset = layout.origin;
    panel->_order = [NSMutableArray new];
    panel->_controls = [NSMutableDictionary new];
    [panel loadControls:node package:package key:key];
    if ([role isEqual:@"playlist"]) {
      NSRect list = position(node.child("playlist"));
      list.size.width += size.width - background.size.width;
      list.size.height += size.height - background.size.height;
      panel->_listBounds = NSIntersectionRect(list, panel.bounds);
      auto toolbar = node.child("toolbar");
      panel->_toolbarHot = bitmap(package.read(toolbar.attribute("hot_image").value()), key);
      NSString *style = skinXML(package.read("Playlist.xml"));
      pugi::xml_document colors;
      NSMutableDictionary *values = [NSMutableDictionary new];
      if (style && colors.load_string(style.UTF8String)) {
        for (auto a : colors.document_element().child("PlayList").attributes())
          values[@(a.name())] = @(a.value());
      }
      panel->_listStyle = values;
    }
    [panel addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect
      options:NSTrackingMouseEnteredAndExited | NSTrackingMouseMoved |
              NSTrackingActiveAlways | NSTrackingInVisibleRect
      owner:panel userInfo:nil]];
    result[role] = panel;
  }
  return result[@"player"] ? result : nil;
}

- (void)loadControls:(pugi::xml_node)window package:(Package &)package key:(unsigned)key {
  for (auto node : window.children()) {
    std::string_view name(node.name());
    if (name == "browser") continue;
    NSRect rect = position(node);
    if (NSIsEmptyRect(rect)) continue;
    auto read = [&](const char *attr) { return package.read(node.attribute(attr).value()); };
    std::string_view align(node.attribute("align").value());
    NSRect original = rect;
    bool bands = name == "eqfactor";
    for (int n = 0; n < (bands ? 10 : 1); ++n) {
      NSString *control = bands ? [NSString stringWithFormat:@"eqfactor%d", n] : @(node.name());
      SkinControl *item = [SkinControl new];
      if (name == "info" || name == "status" || name == "stereo") {
        item.decoration = YES;
        unsigned rgb = 0xffffff;
        sscanf(node.attribute("color").value(), "#%6x", &rgb);
        NSColor *color = [NSColor colorWithSRGBRed:(rgb >> 16) / 255.
          green:((rgb >> 8) & 255) / 255. blue:(rgb & 255) / 255. alpha:1];
        int size = std::clamp(node.attribute("font_size").as_int(12), 6, 64);
        NSFont *font = [NSFont fontWithName:@(node.attribute("font").value()) size:size]
          ?: [NSFont systemFontOfSize:size];
        NSMutableParagraphStyle *style = [NSMutableParagraphStyle new];
        style.alignment = align == "right" ? NSTextAlignmentRight :
          align == "center" ? NSTextAlignmentCenter : NSTextAlignmentLeft;
        style.lineBreakMode = NSLineBreakByTruncatingTail;
        item.attributes = @{NSFontAttributeName:font, NSForegroundColorAttributeName:color,
                            NSParagraphStyleAttributeName:style};
      } else if (name == "led") {
        NSData *data = read("image");
        NSMutableArray *digits = [NSMutableArray new];
        for (int i = 0; i < 12; ++i) {
          NSImage *digit = bitmap(data, key, 12, i);
          if (!digit) break;
          [digits addObject:digit];
        }
        if (digits.count != 12) continue;
        item.images = digits;
        item.led = YES;
        item.anchor = rect;
        item.left = align == "left";
      } else if (name == "icon" || name == "title" || name == "toolbar") {
        NSData *ico = name == "icon" ? read("icon") : nil;
        NSImage *image = name == "icon"
          ? (ico ? [[NSImage alloc] initWithData:ico] : NSApp.applicationIconImage)
          : bitmap(read("image"), key);
        if (!image) continue;
        item.decoration = name != "icon";
        item.images = @[image];
        if (name != "icon") rect.size = image.size;
      } else if (name == "volume" || name == "progress" || name == "balance" ||
                 name == "surround" || name == "preamp" || bands) {
        item.slider = YES;
        item.vertical = bands || name == "preamp" ||
          (name != "balance" && node.attribute("vertical").as_bool());
        item.maximum = name == "progress" ? 10000 : name == "volume" ? 100 :
          name == "balance" ? 20 : name == "surround" ? 16 : 24;
        item.value = (bands || name == "preamp" || name == "balance") ? item.maximum / 2 : 0;
        item.images = frames(read("thumb_image"), key, item);
        item.bar = bitmap(read("bar_image"), UINT_MAX);
        item.fill = bitmap(read("fill_image"), key);
      } else {
        item.images = frames(read("image"), key, item);
        if (!item.images) continue;
        if (std::string_view(node.attribute("hit_test").value()) == "rect") item.mask = nil;
        rect.size = item.images.firstObject.size;
      }
      if (!bands && !item.attributes && !item.led) {
        CGFloat dx = NSWidth(self.bounds) - _background.size.width;
        CGFloat dy = NSHeight(self.bounds) - _background.size.height;
        if (align.find("right") != align.npos) rect.origin.x = NSMaxX(original) - NSWidth(rect) + dx;
        if (align.find("bottom") != align.npos) rect.origin.y = NSMaxY(original) - NSHeight(rect) + dy;
        if (align.find("vcenter") != align.npos)
          rect.origin.y = floor((NSHeight(self.bounds) - NSHeight(rect)) / 2);
        if (align.starts_with("center") || align.find("+center") != align.npos)
          rect.origin.x = floor((NSWidth(self.bounds) - NSWidth(rect)) / 2);
      }
      item.frame = rect;
      if (bands) rect.origin.x += NSWidth(rect) + window.attribute("eq_interval").as_int();
      item.disabled = [@[@"play", @"stop", @"prev", @"next", @"progress", @"open",
        @"enabled", @"profile", @"reset", @"desklrc"] containsObject:control] ||
        (item.slider && name != "volume");
      [_order removeObject:control];
      [_order addObject:control];
      _controls[control] = item;
    }
  }
  if (_controls[@"pause"]) {
    SkinControl *pause = _controls[@"pause"];
    if (!_controls[@"play"]) [_controls removeObjectForKey:@"pause"];
    else pause.frame = {_controls[@"play"].frame.origin, pause.frame.size};
  }
  [self setPlaying:NO];
  [self setPlaybackMode:2];
}

- (BOOL)isFlipped { return YES; }

- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)sender {
  return self.fileDrop ? NSDragOperationCopy : NSDragOperationNone;
}

- (BOOL)performDragOperation:(id<NSDraggingInfo>)sender {
  NSArray *files = [sender.draggingPasteboard readObjectsForClasses:@[NSURL.class]
    options:@{NSPasteboardURLReadingFileURLsOnlyKey:@YES}];
  return files.count && self.fileDrop && self.fileDrop(files);
}
- (BOOL)acceptsFirstMouse:(NSEvent *)event { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)mouseDownCanMoveWindow { return NO; }
- (NSRect)frameForControl:(NSString *)name { return _controls[name].frame; }

- (NSString *)controlAt:(NSPoint)point {
  for (NSString *name in _order.reverseObjectEnumerator) {
    if ([_controls[name] contains:point]) return name;
  }
  return nil;
}

- (NSInteger)stateForControl:(NSString *)name {
  SkinControl *item = _controls[name];
  if (item.disabled) return 3;
  if (item.checked || ([_pressed isEqual:name] && (item.slider || [_hovered isEqual:name]))) return 2;
  return !_pressed && [_hovered isEqual:name] ? 1 : 0;
}

- (void)setControl:(NSString *)name enabled:(BOOL)enabled checked:(BOOL)checked {
  SkinControl *item = _controls[name];
  if (!item || (item.disabled == !enabled && item.checked == checked)) return;
  item.disabled = !enabled;
  item.checked = checked;
  if (!enabled && [_pressed isEqual:name]) _pressed = nil;
  [self setNeedsDisplayInRect:item.frame];
}

- (void)setControl:(NSString *)name value:(NSInteger)value {
  SkinControl *item = _controls[name];
  if (!item.slider || [_pressed isEqual:name] || item.value == value) return;
  item.value = std::clamp<NSInteger>(value, 0, item.maximum);
  [self setNeedsDisplayInRect:item.frame];
}

- (void)setPlaying:(BOOL)playing {
  if (!_controls[@"pause"]) return;
  BOOL usePause = playing;
  if (_controls[@"play"].hidden == usePause && _controls[@"pause"].hidden == !usePause) return;
  _controls[@"play"].hidden = usePause;
  _controls[@"pause"].hidden = !usePause;
  self.needsDisplay = YES;
}

- (void)setText:(NSString *)text forControl:(NSString *)name {
  SkinControl *item = _controls[name];
  if (!item || [item.text isEqual:text]) return;
  item.text = text;
  if (item.led) {
    NSRect rect = item.anchor;
    rect.size = item.images.firstObject.size;
    rect.size.width *= text.length;
    if (!item.left) rect.origin.x = NSMaxX(item.anchor) - rect.size.width;
    item.frame = rect;
  }
  self.needsDisplay = YES;
}

- (void)setPlaybackMode:(NSInteger)mode {
  NSArray *names = @[@"mode_single", @"mode_loop", @"mode_slider", @"mode_circle", @"mode_random"];
  for (NSString *name in names) {
    _controls[name].hidden = ![name isEqual:names[mode]];
  }
  self.needsDisplay = YES;
}

- (void)hover:(NSString *)name {
  if (_hovered == name) return;
  _hovered = name;
  self.needsDisplay = YES;
}

- (void)mouseMoved:(NSEvent *)event {
  NSPoint point = [self convertPoint:event.locationInWindow fromView:nil];
  NSString *name = [self controlAt:point];
  SkinControl *item = name ? _controls[name] : nil;
  if (item.slider && !NSPointInRect(point, item.thumb)) name = nil;
  [self hover:name];
}

- (void)mouseEntered:(NSEvent *)event { [self mouseMoved:event]; }
- (void)mouseExited:(NSEvent *)event { [self hover:nil]; }

- (void)mouseDown:(NSEvent *)event {
  NSPoint point = [self convertPoint:event.locationInWindow fromView:nil];
  NSString *name = [self controlAt:point];
  if (!name) {
    [self.window performWindowDragWithEvent:event];
    return;
  }
  SkinControl *item = _controls[name];
  if (item.disabled) return;
  [self.window makeFirstResponder:self];
  _pressed = _hovered = name;
  _focused = item.slider ? name : nil;
  if (item.slider) {
    NSRect strip = item.thumb;
    CGFloat axis = item.vertical ? point.y : point.x;
    _grab = 0;
    if (NSPointInRect(point, strip)) {
      _grab = floor(item.vertical ? NSMidY(strip) : NSMidX(strip)) - floor(axis);
    } else {
      item.value = [item valueAt:axis];
      [_delegate panel:self changed:name value:item.value final:NO];
    }
    _initial = item.value;
  }
  self.needsDisplay = YES;
}

- (void)mouseDragged:(NSEvent *)event {
  if (!_pressed) return;
  NSPoint point = [self convertPoint:event.locationInWindow fromView:nil];
  SkinControl *item = _controls[_pressed];
  if (!item.slider) {
    [self hover:[item contains:point] ? _pressed : nil];
    return;
  }
  NSInteger next = [item valueAt:(item.vertical ? point.y : point.x) + _grab];
  if (next == item.value) return;
  item.value = next;
  [_delegate panel:self changed:_pressed value:next final:NO];
  [self setNeedsDisplayInRect:item.frame];
}

- (void)mouseUp:(NSEvent *)event {
  if (!_pressed) return;
  NSString *name = _pressed;
  SkinControl *item = _controls[name];
  BOOL inside = [item contains:[self convertPoint:event.locationInWindow fromView:nil]];
  BOOL invoke = inside && [_hovered isEqual:name];
  _pressed = _hovered = nil;
  self.needsDisplay = YES;
  if (item.slider) [_delegate panel:self changed:name value:item.value final:YES];
  else if (invoke) [_delegate panel:self activate:name];
}

- (void)cancelOperation:(id)sender {
  if (!_pressed) return;
  NSString *name = _pressed;
  SkinControl *item = _controls[name];
  _pressed = _hovered = nil;
  if (item.slider) {
    item.value = _initial;
    [_delegate panel:self changed:name value:item.value final:YES];
  }
  self.needsDisplay = YES;
}

- (void)scrollWheel:(NSEvent *)event {
  SkinControl *volume = _controls[@"volume"];
  if (!volume || _pressed) return;
  _scroll += event.hasPreciseScrollingDeltas ? event.scrollingDeltaY / 8 : event.scrollingDeltaY * 3;
  NSInteger change = trunc(_scroll);
  _scroll -= change;
  if (!change) return;
  [self setControl:@"volume" value:volume.value + change];
  [_delegate panel:self changed:@"volume" value:volume.value final:YES];
}

- (void)keyDown:(NSEvent *)event {
  if ([event.charactersIgnoringModifiers isEqual:@" "] && !_pressed) {
    [_delegate panel:self activate:@"toggle"];
    return;
  }
  if (event.keyCode == 53 && _pressed) return [self cancelOperation:nil];
  SkinControl *item = _focused ? _controls[_focused] : nil;
  if (item.slider && !item.disabled && !_pressed) {
    NSInteger step = event.keyCode == (item.vertical ? 126 : 124) ? 1 :
      event.keyCode == (item.vertical ? 125 : 123) ? -1 : 0;
    if (step) {
      [self setControl:_focused value:item.value + step];
      [_delegate panel:self changed:_focused value:item.value final:YES];
      return;
    }
  }
  [super keyDown:event];
}

- (void)drawRect:(NSRect)dirtyRect {
  NSGraphicsContext.currentContext.imageInterpolation = NSImageInterpolationHigh;
  // 在未翻转的图像坐标系做九宫格，避免上下边框切片被反转。
  [NSGraphicsContext saveGraphicsState];
  CGContextRef context = NSGraphicsContext.currentContext.CGContext;
  CGContextTranslateCTM(context, 0, NSHeight(self.bounds));
  CGContextScaleCTM(context, 1, -1);
  [_background drawInRect:self.bounds fromRect:NSZeroRect operation:NSCompositingOperationCopy
                  fraction:1 respectFlipped:NO hints:nil];
  [NSGraphicsContext restoreGraphicsState];
  for (NSString *name in _order) [_controls[name] drawState:[self stateForControl:name]];
}
@end
