#import "FontResolver.h"

NSArray<NSString *> *TTFontFamilyNames(NSString *value) {
  NSMutableArray<NSString *> *names = [NSMutableArray new];
  for (NSString *part in [value componentsSeparatedByString:@","]) {
    NSString *name = [part stringByTrimmingCharactersInSet:
      NSCharacterSet.whitespaceAndNewlineCharacterSet];
    if (name.length && ![names containsObject:name]) [names addObject:name];
  }
  return names;
}

NSString *TTNormalizedFontFamilyList(NSString *value) {
  return [TTFontFamilyNames(value) componentsJoinedByString:@", "];
}

NSFont *TTFontFromFamilyList(NSString *value, CGFloat size) {
  size = MAX(1, size);
  NSArray<NSString *> *names = TTFontFamilyNames(value);
  NSMutableArray<NSFontDescriptor *> *fallbacks = [NSMutableArray new];
  NSFont *base = nil;
  for (NSString *name in names) {
    NSFont *font = [NSFont fontWithName:name size:size];
    if (!font) {
      NSFontDescriptor *descriptor = [NSFontDescriptor fontDescriptorWithFontAttributes:
        @{NSFontFamilyAttribute:name}];
      font = [NSFont fontWithDescriptor:descriptor size:size];
    }
    if (!font) continue;
    if (!base) base = font;
    else [fallbacks addObject:font.fontDescriptor];
  }
  if (!base) return [NSFont systemFontOfSize:size];
  if (!fallbacks.count) return base;
  NSFontDescriptor *descriptor = [base.fontDescriptor fontDescriptorByAddingAttributes:
    @{NSFontCascadeListAttribute:fallbacks}];
  return [NSFont fontWithDescriptor:descriptor size:size] ?: base;
}
