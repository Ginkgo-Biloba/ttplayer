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
NSImage *bitmap(NSData *data, unsigned key, unsigned frames = 1, unsigned index = 0) {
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
  auto result = CGBitmapContextCreateImage(context);
  CGContextRelease(context);
  if (!result) return nil;
  NSImage *icon = [[NSImage alloc] initWithCGImage:result size:NSMakeSize(w, h)];
  CGImageRelease(result);
  return icon;
}

NSRect position(pugi::xml_node node) {
  double x, y, right, bottom;
  if (sscanf(node.attribute("position").value(), "%lf , %lf , %lf , %lf",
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

@implementation SkinPanel {
  NSImage *_background;
  NSMutableArray<NSString *> *_order;
  NSMutableDictionary<NSString *, NSImage *> *_images;
  NSMutableDictionary<NSString *, NSValue *> *_frames;
}

+ (instancetype)panelWithPackage:(NSURL *)url {
  Package package(url);
  NSString *xml = skinXML(package.read("Skin.xml"));
  pugi::xml_document doc;
  if (!xml || !doc.load_string(xml.UTF8String)) return nil;
  auto root = doc.child("skin");
  auto player = root.child("player_window");
  unsigned key = 0xff00ff;
  sscanf(root.attribute("transparent_color").value(), "#%6x", &key);
  NSImage *background = bitmap(package.read(player.attribute("image").value()), key);
  if (!background) return nil;
  SkinPanel *panel = [[self alloc] initWithFrame:NSMakeRect(0, 0, background.size.width,
                                                            background.size.height)];
  panel->_background = background;
  panel->_order = [NSMutableArray new];
  panel->_images = [NSMutableDictionary new];
  panel->_frames = [NSMutableDictionary new];
  for (auto node : player.children()) {
    std::string_view name(node.name());
    if (name == "browser" || name == "pause" || name == "led" ||
        (name.starts_with("mode_") && name != "mode_circle")) continue;
    NSRect frame = position(node);
    if (NSIsEmptyRect(frame)) continue;
    NSString *control = @(node.name());
    NSImage *image = nil;
    if (name == "icon") {
      NSData *ico = package.read(node.attribute("icon").value());
      image = ico ? [[NSImage alloc] initWithData:ico] : NSApp.applicationIconImage;
    } else if (name == "volume" || name == "progress") {
      image = bitmap(package.read(node.attribute("thumb_image").value()), key, 4);
      if (image) {
        bool vertical = node.attribute("vertical").as_bool();
        frame = NSMakeRect(vertical ? NSMidX(frame) - image.size.width / 2 : NSMinX(frame),
          vertical ? NSMaxY(frame) - image.size.height : NSMidY(frame) - image.size.height / 2,
          image.size.width, image.size.height);
      }
    } else if (node.attribute("image")) {
      image = bitmap(package.read(node.attribute("image").value()), key, 4);
      frame.size = image.size;
    }
    if (!image) continue;
    panel->_frames[control] = [NSValue valueWithRect:frame];
    panel->_images[control] = image;
    [panel->_order addObject:control];
  }
  return panel;
}

- (NSRect)frameForControl:(NSString *)name { return _frames[name].rectValue; }
- (BOOL)isFlipped { return YES; }
- (BOOL)mouseDownCanMoveWindow { return YES; }

- (void)mouseDown:(NSEvent *)event {
  NSPoint point = [self convertPoint:event.locationInWindow fromView:nil];
  if (NSPointInRect(point, [self frameForControl:@"exit"])) {
    [NSApp terminate:nil];
  } else if (NSPointInRect(point, [self frameForControl:@"minimize"])) {
    [self.window miniaturize:nil];
  } else {
    [self.window performWindowDragWithEvent:event];
  }
}

- (void)drawRect:(NSRect)dirtyRect {
  NSGraphicsContext.currentContext.imageInterpolation = NSImageInterpolationHigh;
  [_background drawInRect:self.bounds fromRect:NSZeroRect operation:NSCompositingOperationCopy
                  fraction:1 respectFlipped:YES hints:nil];
  for (NSString *name in _order) {
    [_images[name] drawInRect:[self frameForControl:name] fromRect:NSZeroRect
                    operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES hints:nil];
  }
}
@end
