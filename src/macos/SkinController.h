#pragma once

#import <AppKit/AppKit.h>
@class AppearanceSettings;

@interface SkinController : NSObject <NSMenuDelegate>
- (instancetype)initWithData:(NSURL *)data resources:(NSURL *)resources
                    settings:(AppearanceSettings *)settings;
@property(nonatomic, strong, readonly) NSWindow *window;
@property(nonatomic, copy, readonly) NSString *selectedName;
- (BOOL)selectSkin:(NSString *)name;
- (NSMenu *)skinMenu;
@end
