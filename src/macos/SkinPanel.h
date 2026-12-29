#pragma once
#import <AppKit/AppKit.h>

@interface SkinPanel : NSView
+ (instancetype)panelWithPackage:(NSURL *)url;
- (NSRect)frameForControl:(NSString *)name;
@end

NSImage *TTMenuIcon(NSURL *resources, unsigned int command);
