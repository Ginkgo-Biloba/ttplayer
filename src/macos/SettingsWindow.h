#pragma once
#import <AppKit/AppKit.h>

@class AppearanceSettings, SkinController;
@interface SettingsWindow : NSWindowController <NSWindowDelegate, NSTabViewDelegate>
- (instancetype)initWithSettings:(AppearanceSettings *)settings data:(NSURL *)data portable:(BOOL)portable;
@property(nonatomic, weak) SkinController *skins;
@property(nonatomic, copy) void (^showTrayIcon)(BOOL);
@property(nonatomic, readonly) NSInteger page;
- (void)selectPage:(NSInteger)page;
- (void)openDataFolder:(id)sender;
- (void)rememberPage;
- (void)showError:(NSString *)text;
@end
