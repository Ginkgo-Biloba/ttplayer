#pragma once
#import <AppKit/AppKit.h>
@class SkinController;

@interface PlayerMenus : NSObject <NSMenuDelegate, NSMenuItemValidation>
+ (void)alignMenu:(NSMenu *)menu;
- (instancetype)initWithResources:(NSURL *)resources controller:(SkinController *)controller;
- (NSMenu *)menu:(NSInteger)resource;
- (void)decorate:(NSMenuItem *)item;
- (void)setItem:(NSMenuItem *)item checked:(BOOL)checked;
@end
