#import "AppearanceSettings.h"

#include <pugixml.hpp>
#include <string_view>

namespace {
void setValues(pugi::xml_node root, NSString *section, NSDictionary *values) {
  auto player = root.child(section.UTF8String);
  if (!player) player = root.prepend_child(section.UTF8String);
  if ([section isEqual:@"Device"] && values[@"OutputDeviceUID"])
    player.remove_attribute("OutputDevice");
  if ([section isEqual:@"visual"] && values[@"render_scale_percent"])
    root.child("fullscreen").remove_attribute("render_scale_percent");
  for (NSString *field in [values.allKeys sortedArrayUsingSelector:@selector(compare:)]) {
    auto attr = player.attribute(field.UTF8String);
    if (!attr) attr = player.append_attribute(field.UTF8String);
    attr = [values[field] description].UTF8String;
  }
}

class XMLBuffer : public pugi::xml_writer {
public:
  NSMutableData *bytes = [NSMutableData data];
  void write(const void *data, size_t size) override {
    [bytes appendBytes:data length:size];
  }
};
}

@implementation AppearanceSettings {
  NSURL *_file;
  BOOL _global;
}

- (instancetype)initWithDirectory:(NSURL *)directory {
  self = [self initWithFile:[directory URLByAppendingPathComponent:@"TTPlayer.xml"]];
  if (self) _global = YES;
  return self;
}

- (instancetype)initWithFile:(NSURL *)file {
  if (!(self = [super init])) return nil;
  _file = file;
  NSURL *directory = file.URLByDeletingLastPathComponent;
  _skin = @"";
  pugi::xml_document document;
  if ([self readDocument:document]) {
    std::string_view value = document.document_element().attribute("MacAppearance").value();
    if (value == "light") _mode = PlayerAppearanceLight;
    if (value == "dark") _mode = PlayerAppearanceDark;
    auto name = document.document_element().child("Skin").attribute("PackageName").value();
    if (std::string_view(name) != "<Default_Skin>") _skin = @(name) ?: @"";
  }
  NSFileManager *fm = NSFileManager.defaultManager;
  if (!_warning && [fm fileExistsAtPath:directory.path] &&
      ![fm isWritableFileAtPath:directory.path]) {
    _warning = @"数据目录只读，外观更改仅在本次运行生效。";
  }
  return self;
}

- (BOOL)readDocument:(pugi::xml_document &)document {
  NSError *error = nil;
  NSData *data = [NSData dataWithContentsOfURL:_file options:0 error:&error];
  if (!data) {
    if ([error.domain isEqual:NSCocoaErrorDomain] && error.code == NSFileReadNoSuchFileError) {
      document.append_child("ttplayer");
      return YES;
    }
    _warning = [NSString stringWithFormat:@"无法读取 %@，已保留原文件。", _file.lastPathComponent];
    return NO;
  }

  auto result = document.load_buffer(data.bytes, data.length, pugi::parse_full);
  auto root = document.document_element();
  bool valid = result && std::string_view(root.name()) == "ttplayer" && !root.attribute("xmlns");
  for (auto node : document.children()) {
    if (node.type() == pugi::node_doctype || (node.type() == pugi::node_element && node != root))
      valid = false;
  }
  if (!valid) _warning = [NSString stringWithFormat:@"%@ 格式异常，已保留原文件。", _file.lastPathComponent];
  return valid;
}

- (NSInteger)playerValue:(NSString *)field fallback:(NSInteger)fallback {
  pugi::xml_document document;
  if (![self readDocument:document]) return fallback;
  return document.document_element().child("Player").attribute(field.UTF8String).as_int(int(fallback));
}

- (NSString *)playerString:(NSString *)field {
  pugi::xml_document document;
  if (![self readDocument:document]) return @"";
  return @(document.document_element().child("Player").attribute(field.UTF8String).value());
}

- (void)savePlayerValue:(NSInteger)value field:(NSString *)field {
  [self savePlayerValues:@{field:@(value)}];
}

- (NSDictionary<NSString *, NSString *> *)valuesInSection:(NSString *)section {
  pugi::xml_document document;
  if (![self readDocument:document]) return @{};
  NSMutableDictionary *result = [NSMutableDictionary new];
  for (auto field : document.document_element().child(section.UTF8String).attributes())
    result[@(field.name())] = @(field.value());
  return result;
}

- (BOOL)savePlayerValues:(NSDictionary<NSString *, id> *)values {
  return [self saveValues:values inSection:@"Player"];
}

- (BOOL)saveValues:(NSDictionary *)values inSection:(NSString *)section {
  _warning = nil;
  pugi::xml_document document;
  if (![self readDocument:document]) return NO;
  auto root = document.document_element();
  setValues(root, section, values);
  [self writeDocument:document];
  return !_warning;
}

- (NSString *)history:(NSString *)field {
  pugi::xml_document document;
  if (![self readDocument:document]) return nil;
  return @(document.document_element().child("Histroy").attribute(field.UTF8String).value());
}

- (BOOL)trayIcon {
  pugi::xml_document document;
  if (![self readDocument:document]) return YES;
  return document.document_element().child("General").attribute("TrayIcon").as_int(1) != 0;
}

- (NSInteger)titleSlideOption {
  pugi::xml_document document;
  if (![self readDocument:document]) return 65541;
  int value = document.document_element().child("General").attribute("TitleSlideInterval").as_int(65541);
  return (value & 0x10000) | MAX(1, MIN(100, value & 0xffff));
}

- (NSInteger)snapOption {
  pugi::xml_document document;
  if (![self readDocument:document]) return 65546;
  int value = document.document_element().child("General").attribute("Snap_Windows").as_int(65546);
  return (value & 0x10000) | MAX(1, MIN(100, value & 0xffff));
}

- (BOOL)recursive {
  return ![[self history:@"CheckSubFolder"] isEqual:@"0"];
}

- (void)saveHistory:(NSString *)path folder:(BOOL)folder recursive:(BOOL)recursive {
  pugi::xml_document document;
  if (![self readDocument:document]) return;
  auto root = document.document_element();
  auto node = root.child("Histroy");
  if (!node) node = root.append_child("Histroy");
  const char *field = folder ? "Folder" : "SoundPath";
  auto attr = node.attribute(field);
  if (!attr) attr = node.append_attribute(field);
  attr = path.UTF8String;
  if (folder) {
    attr = node.attribute("CheckSubFolder");
    if (!attr) attr = node.append_attribute("CheckSubFolder");
    attr = int(recursive);
  }
  [self writeDocument:document];
}

- (void)saveMode:(PlayerAppearance)mode {
  _mode = mode;
  _warning = nil;
  pugi::xml_document document;
  if (![self readDocument:document]) return;
  auto root = document.document_element();
  auto attr = root.attribute("MacAppearance");
  if (!attr) attr = root.append_attribute("MacAppearance");
  attr = mode == PlayerAppearanceDark ? "dark" : mode == PlayerAppearanceLight ? "light" : "system";
  [self writeDocument:document];
}

- (void)saveSkin:(NSString *)name playerValues:(NSDictionary *)values {
  _skin = [name copy];
  _warning = nil;
  pugi::xml_document document;
  if (![self readDocument:document]) return;
  auto root = document.document_element();
  auto skin = root.child("Skin");
  if (!skin) skin = root.append_child("Skin");
  auto attr = skin.attribute("PackageName");
  if (!attr) attr = skin.append_attribute("PackageName");
  attr = name.length ? name.UTF8String : "<Default_Skin>";
  setValues(root, @"Player", values);
  [self writeDocument:document];
}

- (void)writeDocument:(pugi::xml_document &)document {
  if (_global) {
    auto root = document.document_element();
    if (!root.attribute("MacAppearance")) root.append_attribute("MacAppearance") = "system";
    auto skin = root.child("Skin");
    if (!skin) skin = root.append_child("Skin");
    if (!skin.attribute("PackageName")) skin.append_attribute("PackageName") = "<Default_Skin>";
  }
  XMLBuffer buffer;
  document.save(buffer, "  ", pugi::format_default, pugi::encoding_utf8);
  NSURL *directory = _file.URLByDeletingLastPathComponent;
  NSFileManager *fm = NSFileManager.defaultManager;
  if (([fm fileExistsAtPath:_file.path] && ![fm isWritableFileAtPath:_file.path]) ||
      ![fm createDirectoryAtURL:directory withIntermediateDirectories:YES attributes:nil error:nullptr] ||
      ![buffer.bytes writeToURL:_file options:NSDataWritingAtomic error:nullptr]) {
    _warning = @"无法保存设置，请检查数据目录的写入权限。";
  }
}
@end
