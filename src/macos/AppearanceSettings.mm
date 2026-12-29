#import "AppearanceSettings.h"

#include <pugixml.hpp>
#include <string_view>

namespace {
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
}

- (instancetype)initWithDirectory:(NSURL *)directory {
  return [self initWithFile:[directory URLByAppendingPathComponent:@"TTPlayer.xml"]];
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

- (void)savePlayerValue:(NSInteger)value field:(NSString *)field {
  _warning = nil;
  pugi::xml_document document;
  if (![self readDocument:document]) return;
  auto root = document.document_element();
  auto player = root.child("Player");
  if (!player) player = root.append_child("Player");
  auto attr = player.attribute(field.UTF8String);
  if (!attr) attr = player.append_attribute(field.UTF8String);
  attr = int(value);
  [self writeDocument:document];
}

- (NSString *)history:(NSString *)field {
  pugi::xml_document document;
  if (![self readDocument:document]) return nil;
  return @(document.document_element().child("Histroy").attribute(field.UTF8String).value());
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

- (void)saveSkin:(NSString *)name {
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
  [self writeDocument:document];
}

- (void)writeDocument:(pugi::xml_document &)document {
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
