#import "PanelDrag.h"
#import "SkinPanel.h"
#import "FontResolver.h"
#import <ImageIO/ImageIO.h>
#import <CoreText/CoreText.h>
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
  if (command == 57664) {
    NSImage *image = [[NSImage alloc] initWithContentsOfURL:[resources URLByAppendingPathComponent:@"TTPlayer.icns"]];
    image.size = NSMakeSize(16, 16);
    return image;
  }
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
@property BOOL right, bottom, centerX, centerY;
- (void)alignInSize:(NSSize)size native:(NSSize)native;
@property NSInteger overflow, scrollOffset, slideOffset;
@property SkinControl *incoming;
- (void)layoutInfo;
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

@implementation SkinControl {
  id _infoLine;
  NSPoint _origin;
}

- (void)alignInSize:(NSSize)size native:(NSSize)native {
  if (_right) _frame.origin.x = NSMaxX(_anchor) - NSWidth(_frame) + size.width - native.width;
  if (_bottom) _frame.origin.y = NSMaxY(_anchor) - NSHeight(_frame) + size.height - native.height;
  if (_centerX) _frame.origin.x = floor((size.width - NSWidth(_frame)) / 2);
  if (_centerY) _frame.origin.y = floor((size.height - NSHeight(_frame)) / 2);
}

// 皮肤的字号和矩形都是逻辑尺寸。用实际排版后的行高计入中文等回退字体。
- (void)layoutInfo {
  _scrollOffset = _overflow = 0;
  _infoLine = nil;
  if (!_text.length) return;
  NSFont *font = _attributes[NSFontAttributeName];
  NSParagraphStyle *style = _attributes[NSParagraphStyleAttributeName];
  CGFloat height = NSHeight(_frame);
  CGFloat size = MIN(font.pointSize, height);
  for (;;) {
    NSFont *scaled = [NSFont fontWithDescriptor:font.fontDescriptor size:size];
    NSAttributedString *string = [[NSAttributedString alloc] initWithString:_text
      attributes:@{NSFontAttributeName:scaled, NSForegroundColorAttributeName:_attributes[NSForegroundColorAttributeName]}];
    _infoLine = CFBridgingRelease(CTLineCreateWithAttributedString((__bridge CFAttributedStringRef)string));
    CTLineRef line = (__bridge CTLineRef)_infoLine;
    CGFloat ascent, descent;
    CGFloat width = CTLineGetTypographicBounds(line, &ascent, &descent, nullptr);
    CGRect ink = CTLineGetBoundsWithOptions(line, kCTLineBoundsUseGlyphPathBounds);
    ascent = MAX(ascent, CGRectGetMaxY(ink));
    descent = MAX(descent, -CGRectGetMinY(ink));
    if (ascent + descent > height && size > 1) {
      size = MAX(1, MIN(size - .25, floor(size * height * 4 / (ascent + descent)) / 4));
      continue;
    }
    CGFloat left = MIN(0, CGRectGetMinX(ink));
    CGFloat spare = NSWidth(_frame) - (MAX(width, CGRectGetMaxX(ink)) - left);
    _overflow = MAX(0, ceil(-spare));
    _origin = NSMakePoint(NSMinX(_frame) - left, NSMidY(_frame) + (ascent - descent) / 2);
    if (spare > 0 && style.alignment == NSTextAlignmentRight) _origin.x += spare;
    if (spare > 0 && style.alignment == NSTextAlignmentCenter) _origin.x += spare / 2;
    break;
  }
}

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

- (void)drawInfoAtOffset:(CGFloat)y {
  CGContextRef context = NSGraphicsContext.currentContext.CGContext;
  CGContextSaveGState(context);
  CGContextClipToRect(context, _frame);
  CGContextTranslateCTM(context, _origin.x - _scrollOffset, _origin.y + y);
  CGContextScaleCTM(context, 1, -1);
  CGContextSetTextMatrix(context, CGAffineTransformIdentity);
  CGContextSetTextPosition(context, 0, 0);
  CTLineDraw((__bridge CTLineRef)_infoLine, context);
  CGContextRestoreGState(context);
}

- (void)drawState:(NSInteger)state {
  if (_hidden) return;
  if (_infoLine) {
    [self drawInfoAtOffset:-_slideOffset];
    [_incoming drawInfoAtOffset:NSHeight(_frame) - _slideOffset];
    return;
  }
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

static NSColor *skinColor(const char *value) {
  unsigned rgb;
  if (!value || strlen(value) != 7 || sscanf(value, "#%6x", &rgb) != 1) return nil;
  return [NSColor colorWithSRGBRed:(rgb >> 16) / 255. green:((rgb >> 8) & 255) / 255.
                             blue:(rgb & 255) / 255. alpha:1];
}

static NSCursor *resizeCursor(unsigned edges) {
  if (@available(macOS 15.0, *)) {
    return [NSCursor frameResizeCursorFromPosition:static_cast<NSCursorFrameResizePosition>(edges)
                                     inDirections:NSCursorFrameResizeDirectionsAll];
  }
  if (edges == PanelLeft || edges == PanelRight) return NSCursor.resizeLeftRightCursor;
  if (edges == PanelTop || edges == PanelBottom) return NSCursor.resizeUpDownCursor;
  BOOL down = edges == (PanelTop | PanelLeft) || edges == (PanelBottom | PanelRight);
  NSString *symbol = down ? @"arrow.up.left.and.arrow.down.right" : @"arrow.up.right.and.arrow.down.left";
  NSImage *image = [NSImage imageWithSystemSymbolName:symbol accessibilityDescription:nil];
  return [[NSCursor alloc] initWithImage:image hotSpot:NSMakePoint(image.size.width / 2, image.size.height / 2)];
}

@implementation SkinPanel {
  BOOL _resizable, _miniLyric;
  NSSize _designSize;
  NSRect _content;
  NSColor *_miniBackground, *_miniTop, *_miniBottom;
  NSImage *_background;
  NSMutableArray<NSString *> *_order;
  NSMutableDictionary<NSString *, SkinControl *> *_controls;
  PanelDrag *_drag;
  BOOL _moved, _visualPress;
  NSPoint _pressScreen;
  NSString *_pressed, *_hovered, *_focused;
  NSInteger _initial;
  CGFloat _grab, _scroll;
  NSTimer *_infoTimer;
  NSInteger _hold, _direction, _infoOption;
  NSArray<NSString *> *_infoItems;
  NSUInteger _infoIndex;
}

+ (NSDictionary<NSString *, SkinPanel *> *)panelsWithPackage:(NSURL *)url {
  Package package(url);
  NSString *xml = skinXML(package.read("Skin.xml"));
  pugi::xml_document doc;
  if (!xml || !doc.load_string(xml.UTF8String)) return nil;
  auto root = doc.child("skin");
  NSString *name = @(root.attribute("name").value());
  NSString *author = @(root.attribute("author").value());
  NSString *homepage = @(root.attribute("url").value());
  NSString *email = @(root.attribute("email").value());
  if ([email.lowercaseString hasPrefix:@"mailto:"]) email = [email substringFromIndex:7];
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
    BOOL stretchable = !NSIsEmptyRect(stretch) && NSContainsRect({NSZeroPoint, size}, stretch) &&
                       layout.size.width <= 4096 && layout.size.height <= 4096;
    if (stretchable) {
      background.capInsets = NSEdgeInsetsMake(NSMinY(stretch), NSMinX(stretch),
        size.height - NSMaxY(stretch), size.width - NSMaxX(stretch));
      background.resizingMode = node.attribute("resize_tile").as_bool()
        ? NSImageResizingModeTile : NSImageResizingModeStretch;
      size.width = MAX(size.width, layout.size.width);
      size.height = MAX(size.height, layout.size.height);
    }
    SkinPanel *panel = [[self alloc] initWithFrame:{NSZeroPoint, size}];
    panel->_skinName = name;
    panel->_author = author;
    panel->_homepage = homepage;
    panel->_email = email;
    panel->_background = background;
    panel->_resizable = stretchable && ([role isEqual:@"playlist"] || [role isEqual:@"lyric"]);
    if (panel->_resizable)
      panel->_minimumPanelSize = NSMakeSize(MAX(10, background.size.width), MAX(10, background.size.height));
    if ([role isEqual:@"lyric"] || [role isEqual:@"playlist"])
      panel->_content = position(node.child(role.UTF8String));
    panel->_offset = layout.origin;
    panel->_order = [NSMutableArray new];
    panel->_controls = [NSMutableDictionary new];
    [panel loadControls:node package:package key:key];
    if (auto visual = node.child("visual")) {
      panel->_visualBounds = NSIntersectionRect(position(visual), panel.bounds);
      NSString *style = skinXML(package.read("Visual.xml"));
      pugi::xml_document doc;
      NSMutableDictionary *values = [NSMutableDictionary new];
      if (style && doc.load_string(style.UTF8String))
        for (auto a : doc.document_element().child("Visual").attributes())
          values[@(a.name())] = @(a.value());
      panel->_visualStyle = values;
    }
    if ([role isEqual:@"playlist"]) {
      auto bar = node.child("scrollbar");
      auto strip = [&](const char *field) -> NSArray<NSImage *> * {
        NSData *data = package.read(bar.attribute(field).value());
        NSMutableArray *images = [NSMutableArray new];
        for (unsigned i = 0; i < 3; ++i) {
          NSImage *frame = bitmap(data, key, 3, i);
          if (!frame) return nil;
          [images addObject:frame];
        }
        return images;
      };
      panel->_scrollButtons = strip("buttons_image");
      panel->_scrollThumbs = strip("thumb_image");
      panel->_scrollTrack = bitmap(package.read(bar.attribute("bar_image").value()), key);
      panel->_scrollbarWidth = panel.scrollButtons ? panel.scrollButtons.firstObject.size.width : 13;
      NSInteger center = bar.attribute("thumb_resize_center").as_int();
      panel->_stretchThumb = center > 0;
      if (center > 0) {
        for (NSImage *thumb in panel.scrollThumbs) {
          NSInteger caps = MAX(0, NSInteger(thumb.size.height) - center);
          thumb.capInsets = NSEdgeInsetsMake(caps / 2, 0, caps - caps / 2, 0);
          thumb.resizingMode = bar.attribute("thumb_resize_tile").as_bool()
            ? NSImageResizingModeTile : NSImageResizingModeStretch;
        }
      }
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
    result[role] = panel;
  }
  if (result[@"mini"] && result[@"lyric"]) {
    auto node = root.child("lyric_window");
    auto border = node.child("mini_border");
    NSString *style = skinXML(package.read("Lyric.xml"));
    pugi::xml_document colors;
    if (style) colors.load_string(style.UTF8String);
    auto lyric = colors.document_element().child("Lyric");
    CGFloat height = NSHeight([result[@"mini"] frame]);
    SkinPanel *mini = [[self alloc] initWithFrame:NSMakeRect(0, 0, 200, height)];
    mini->_miniLyric = YES;
    mini->_minimumPanelSize = NSMakeSize(10, height);
    mini->_miniBackground = skinColor(node.child("mini_lyric").attribute("BkgndColor").value())
      ?: skinColor(lyric.attribute("BkgndColor").value()) ?: NSColor.blackColor;
    mini->_miniTop = skinColor(border.attribute("left_top_color").value());
    mini->_miniBottom = skinColor(border.attribute("right_bottom_color").value());
    if (!mini->_miniTop || !mini->_miniBottom)
      mini->_miniTop = mini->_miniBottom = skinColor(lyric.attribute("TextColor").value()) ?: NSColor.whiteColor;
    result[@"miniLyric"] = mini;
  }
  for (SkinPanel *panel in result.allValues) {
    panel->_designSize = panel.frame.size;
    panel->_skinScale = 1;
    [panel addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect
      options:NSTrackingMouseEnteredAndExited | NSTrackingMouseMoved |
              NSTrackingActiveAlways | NSTrackingInVisibleRect
      owner:panel userInfo:nil]];
  }
  return result[@"player"] ? result : nil;
}

- (void)loadControls:(pugi::xml_node)window package:(Package &)package key:(unsigned)key {
  for (auto node : window.children()) {
    std::string_view name(node.name());
    if (name == "browser" || name == "visual") continue;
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
        NSFont *font = TTFontFromFamilyList(@(node.attribute("font").value()), size);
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
      item.frame = rect;
      if (!bands && !item.attributes && !item.led) {
        item.anchor = original;
        item.right = align.find("right") != align.npos;
        item.bottom = align.find("bottom") != align.npos;
        item.centerY = align.find("vcenter") != align.npos;
        item.centerX = align.starts_with("center") || align.find("+center") != align.npos;
        [item alignInSize:self.bounds.size native:_background.size];
      }
      if (bands) rect.origin.x += NSWidth(rect) + window.attribute("eq_interval").as_int();
      item.disabled = [@[@"play", @"stop", @"prev", @"next", @"progress", @"open",
        @"desklrc"] containsObject:control] ||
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

- (NSRect)contentBounds {
  if (NSIsEmptyRect(_content)) return NSZeroRect;
  NSRect rect = _content;
  rect.size.width += NSWidth(self.bounds) - _background.size.width;
  rect.size.height += NSHeight(self.bounds) - _background.size.height;
  return NSIntersectionRect(rect, self.bounds);
}

- (NSRect)listBounds { return self.contentBounds; }

- (NSRect)lyricBounds {
  if (_miniLyric) return NSMakeRect(2, 2, MAX(0, NSWidth(self.bounds) - 6), MAX(0, NSHeight(self.bounds) - 4));
  return self.contentBounds;
}

- (NSSize)scaledPanelSize {
  return NSMakeSize(round(_designSize.width * _skinScale), round(_designSize.height * _skinScale));
}

- (NSSize)scaledMinimumSize {
  return NSMakeSize(round(_minimumPanelSize.width * _skinScale), round(_minimumPanelSize.height * _skinScale));
}

// 窗口使用屏幕逻辑点，控件、透明像素命中和九宫格切片继续使用原皮肤坐标。
- (void)setFrameSize:(NSSize)size {
  if (!_skinScale || !size.width || !size.height) return [super setFrameSize:size];
  NSSize logical = _designSize;
  if (_resizable || _miniLyric) logical.width = MAX(_minimumPanelSize.width, size.width / _skinScale);
  if (_resizable) {
    logical.height = MAX(_minimumPanelSize.height, size.height / _skinScale);
    for (SkinControl *item in _controls.allValues)
      [item alignInSize:logical native:_background.size];
  }
  NSSize old = self.bounds.size;
  self.autoresizesSubviews = NO;
  [super setFrameSize:size];
  self.bounds = NSMakeRect(0, 0, logical.width, logical.height);
  self.autoresizesSubviews = YES;
  [self resizeSubviewsWithOldSize:old];
  self.needsDisplay = YES;
  [self.window invalidateCursorRectsForView:self];
}

// 普通边缘宽 4 点，命中一条边后沿另一轴放宽到 8 点，方便拖角。
- (unsigned)resizeEdgesAt:(NSPoint)p {
  CGFloat w = NSWidth(self.bounds), h = NSHeight(self.bounds);
  if (p.x < 0 || p.y < 0 || p.x > w || p.y > h) return 0;
  if (_miniLyric) return p.x >= w - 4 ? PanelRight : 0;
  if (!_resizable) return 0;
  CGFloat x = MIN(p.x, w - p.x), y = MIN(p.y, h - p.y);
  if (x > 4 && y > 4) return 0;
  unsigned edges = 0;
  if (x <= 8) edges |= p.x < w / 2 ? PanelLeft : PanelRight;
  if (y <= 8) edges |= p.y < h / 2 ? PanelTop : PanelBottom;
  return edges;
}

- (NSView *)hitTest:(NSPoint)point {
  NSView *hit = [super hitTest:point];
  if (hit && [self resizeEdgesAt:[self convertPoint:point fromView:self.superview]]) return self;
  return hit;
}

- (void)resetCursorRects {
  [super resetCursorRects];
  if (!_resizable && !_miniLyric) return;
  CGFloat w = NSWidth(self.bounds), h = NSHeight(self.bounds);
  if (_miniLyric) {
    [self addCursorRect:NSMakeRect(w - 4, 0, 4, h) cursor:resizeCursor(PanelRight)];
    return;
  }
  CGFloat xs[] = {0, 4, 8, w - 8, w - 4, w}, ys[] = {0, 4, 8, h - 8, h - 4, h};
  for (int i = 0; i < 5; ++i) for (int j = 0; j < 5; ++j) {
    NSRect rect = NSMakeRect(xs[i], ys[j], xs[i+1] - xs[i], ys[j+1] - ys[j]);
    unsigned edges = [self resizeEdgesAt:NSMakePoint(NSMidX(rect), NSMidY(rect))];
    if (edges) [self addCursorRect:rect cursor:resizeCursor(edges)];
  }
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

- (void)setInfoItems:(NSArray<NSString *> *)items option:(NSInteger)option {
  if (_infoItems == items && _infoOption == option) return;
  _infoItems = items;
  _infoOption = option;
  _infoIndex = 0;
  [self startInfo];
}

- (void)startInfo {
  SkinControl *info = _controls[@"info"];
  if (!info) return;
  info.incoming = nil;
  info.slideOffset = 0;
  info.text = _infoItems.count ? _infoItems[_infoIndex] : @"";
  [info layoutInfo];
  _direction = info.overflow ? 1 : 0;
  _hold = 25;
  [self updateInfoTimer];
  [self setNeedsDisplayInRect:info.frame];
}

- (BOOL)canSlide {
  return (_infoOption & 0x10000) && _infoItems.count > 1;
}

- (void)advanceInfo {
  SkinControl *info = _controls[@"info"];
  if (!_direction) {
    if (!self.canSlide) return;
    if (!info.incoming) {
      SkinControl *next = [SkinControl new];
      next.frame = info.frame;
      next.attributes = info.attributes;
      next.text = _infoItems[(_infoIndex + 1) % _infoItems.count];
      [next layoutInfo];
      info.incoming = next;
      [self updateInfoTimer];
      return;
    }
    if (++info.slideOffset >= NSHeight(info.frame)) {
      _infoIndex = (_infoIndex + 1) % _infoItems.count;
      [self startInfo];
    } else [self setNeedsDisplayInRect:info.frame];
    return;
  }
  if (_hold > 0) {
    --_hold;
    return;
  }
  info.scrollOffset += _direction;
  if (info.scrollOffset == info.overflow || !info.scrollOffset) {
    _direction = -_direction;
    _hold = 25;
    if (!info.scrollOffset && self.canSlide) {
      _direction = 0;
      [self updateInfoTimer];
    }
  }
  [self setNeedsDisplayInRect:info.frame];
}

- (void)updateInfoTimer {
  [_infoTimer invalidate];
  _infoTimer = nil;
  if (!self.window || (!_direction && !self.canSlide)) return;
  BOOL animating = _direction || _controls[@"info"].incoming;
  NSTimeInterval interval = animating ? .04 : MAX(1, _infoOption & 0xffff);
  __weak SkinPanel *panel = self;
  _infoTimer = [NSTimer timerWithTimeInterval:interval repeats:YES block:^(NSTimer *) {
    if (panel.window.visible) [panel advanceInfo];
  }];
  [NSRunLoop.mainRunLoop addTimer:_infoTimer forMode:NSRunLoopCommonModes];
}

- (void)viewDidMoveToWindow {
  [super viewDidMoveToWindow];
  _drag = nil;
  [self updateInfoTimer];
}

- (void)dealloc { [_infoTimer invalidate]; }

- (void)setText:(NSString *)text forControl:(NSString *)name {
  SkinControl *item = _controls[name];
  if (!item || [item.text isEqual:text]) return;
  if ([name isEqual:@"info"]) {
    [self setInfoItems:@[text] option:0];
    return;
  }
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
  NSString *name = [self resizeEdgesAt:point] ? nil : [self controlAt:point];
  SkinControl *item = name ? _controls[name] : nil;
  if (item.slider && !NSPointInRect(point, item.thumb)) name = nil;
  [self hover:name];
}

- (void)mouseEntered:(NSEvent *)event { [self mouseMoved:event]; }
- (void)mouseExited:(NSEvent *)event { [self hover:nil]; }

- (void)rightMouseDown:(NSEvent *)event {
  [_delegate panelMouseDown:self];
  if (NSPointInRect([self convertPoint:event.locationInWindow fromView:nil], _visualBounds)) {
    [NSMenu popUpContextMenu:[_delegate popupForResource:145] withEvent:event forView:self];
    return;
  }
  [super rightMouseDown:event];
}

- (void)mouseDown:(NSEvent *)event {
  [_delegate panelMouseDown:self];
  NSPoint point = [self convertPoint:event.locationInWindow fromView:nil];
  _drag = nil;
  unsigned edges = [self resizeEdgesAt:point];
  NSString *name = edges ? nil : [self controlAt:point];
  if (!name) {
    _moved = NO;
    _visualPress = !edges && NSPointInRect(point, _visualBounds);
    _pressScreen = [self.window convertPointToScreen:event.locationInWindow];
    _drag = [_delegate beginDrag:self at:_pressScreen edges:edges];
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
  if (_drag) {
    if (_visualPress && !_moved) {
      NSPoint p = [self.window convertPointToScreen:event.locationInWindow];
      if (MAX(fabs(p.x-_pressScreen.x),fabs(p.y-_pressScreen.y)) <= 3) return;
    }
    _moved = YES;
    [_drag moveWithEvent:event];
    return;
  }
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
  if (_drag && _visualPress && !_moved && NSPointInRect([self convertPoint:event.locationInWindow fromView:nil], _visualBounds))
    [_delegate panel:self activate:@"visual"];
  if (_drag && _moved) {
    [_drag moveWithEvent:event];
    [_delegate finishPanelDrag];
  }
  _drag = nil;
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
  _drag = nil;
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
  if (_miniLyric) {
    [_miniBackground setFill];
    NSRectFill(self.bounds);
    CGFloat w = NSWidth(self.bounds), h = NSHeight(self.bounds);
    [_miniTop setFill];
    NSRectFill(NSMakeRect(0, 0, w, 1));
    NSRectFill(NSMakeRect(0, 0, 1, h));
    [_miniBottom setFill];
    NSRectFill(NSMakeRect(w - 1, 0, 1, h));
    NSRectFill(NSMakeRect(0, h - 1, w, 1));
    return;
  }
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
