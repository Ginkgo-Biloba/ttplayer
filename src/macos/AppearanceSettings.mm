#import "AppearanceSettings.h"

@implementation AppearanceSettings {
  NSURL *_file;
}

- (instancetype)initWithDirectory:(NSURL *)directory {
  if (!(self = [super init])) return nil;
  _file = [directory URLByAppendingPathComponent:@"TTPlayer.xml"];
  NSXMLDocument *document = [self readDocument];
  NSString *value = [document.rootElement attributeForName:@"MacAppearance"].stringValue;
  if ([value isEqual:@"light"]) _mode = PlayerAppearanceLight;
  if ([value isEqual:@"dark"]) _mode = PlayerAppearanceDark;

  NSFileManager *fm = NSFileManager.defaultManager;
  if (!_warning && [fm fileExistsAtPath:directory.path] &&
      ![fm isWritableFileAtPath:directory.path]) {
    _warning = @"数据目录只读，外观更改仅在本次运行生效。";
  }
  return self;
}

- (NSXMLDocument *)readDocument {
  NSError *error = nil;
  NSData *data = [NSData dataWithContentsOfURL:_file options:0 error:&error];
  if (!data) {
    if ([error.domain isEqual:NSCocoaErrorDomain] && error.code == NSFileReadNoSuchFileError) {
      return [[NSXMLDocument alloc] initWithRootElement:[NSXMLElement elementWithName:@"ttplayer"]];
    }
    _warning = @"无法读取 TTPlayer.xml，已保留原文件。";
    return nil;
  }

  NSXMLDocument *document = [[NSXMLDocument alloc] initWithData:data
    options:NSXMLNodeLoadExternalEntitiesNever | NSXMLNodePreserveWhitespace error:&error];
  if (error || document.DTD || ![document.rootElement.name isEqual:@"ttplayer"] ||
      document.rootElement.URI.length) {
    _warning = @"TTPlayer.xml 格式异常，已保留原文件。";
    return nil;
  }
  return document;
}

- (void)saveMode:(PlayerAppearance)mode {
  _mode = mode;
  _warning = nil;
  // 保存前重新读取，保留其他模块写入的字段。
  NSXMLDocument *document = [self readDocument];
  if (!document) return;
  NSString *value = @[@"system", @"light", @"dark"][mode];
  NSXMLElement *root = document.rootElement;
  NSXMLNode *attribute = [root attributeForName:@"MacAppearance"];
  if (attribute) {
    attribute.stringValue = value;
  } else {
    [root addAttribute:[NSXMLNode attributeWithName:@"MacAppearance" stringValue:value]];
  }
  document.characterEncoding = @"UTF-8";
  document.version = @"1.0";
  NSURL *directory = _file.URLByDeletingLastPathComponent;
  NSFileManager *fm = NSFileManager.defaultManager;
  if (([fm fileExistsAtPath:_file.path] && ![fm isWritableFileAtPath:_file.path]) ||
      ![fm createDirectoryAtURL:directory withIntermediateDirectories:YES attributes:nil error:nullptr] ||
      ![document.XMLData writeToURL:_file options:NSDataWritingAtomic error:nullptr]) {
    _warning = @"无法保存外观，请检查数据目录的写入权限。";
  }
}
@end
