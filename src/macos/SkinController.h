#pragma once

#import <AppKit/AppKit.h>
@class AppearanceSettings, Playback;

@interface SkinController : NSObject <NSMenuDelegate, NSMenuItemValidation>
- (instancetype)initWithData:(NSURL *)data resources:(NSURL *)resources
                    settings:(AppearanceSettings *)settings;
- (instancetype)initWithData:(NSURL *)data resources:(NSURL *)resources
                    settings:(AppearanceSettings *)settings playback:(Playback *)playback;
@property(nonatomic, strong, readonly) NSWindow *window;
@property(nonatomic, copy, readonly) NSString *selectedName;
@property(nonatomic, readonly) NSInteger volume;
@property(nonatomic, readonly) BOOL muted;
- (void)show;
- (BOOL)selectSkin:(NSString *)name;
- (NSWindow *)windowForRole:(NSString *)role;
- (NSMenu *)skinMenu;
- (void)addWindowCommands:(NSMenu *)menu;
- (NSMenu *)playbackMenu;
@end
