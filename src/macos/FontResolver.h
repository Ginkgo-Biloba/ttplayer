#pragma once

#import <AppKit/AppKit.h>

// 解析逗号分隔的字体族列表，并为缺少字符的字体建立系统级联回退。
FOUNDATION_EXPORT NSArray<NSString *> *TTFontFamilyNames(NSString *value);
FOUNDATION_EXPORT NSFont *TTFontFromFamilyList(NSString *value, CGFloat size);
FOUNDATION_EXPORT NSString *TTNormalizedFontFamilyList(NSString *value);
