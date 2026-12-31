#pragma once

#import <AppKit/AppKit.h>
@class VisualController, AppearanceSettings, Playback, PlaylistView, SkinPanel;

@interface SkinController : NSObject <NSMenuDelegate, NSMenuItemValidation>
- (instancetype)initWithData:(NSURL *)data resources:(NSURL *)resources
                    settings:(AppearanceSettings *)settings;
- (instancetype)initWithData:(NSURL *)data resources:(NSURL *)resources
                    settings:(AppearanceSettings *)settings playback:(Playback *)playback;
@property(nonatomic, strong, readonly) NSWindow *window;
@property(nonatomic, copy, readonly) NSString *selectedName;
@property(nonatomic, readonly) NSInteger volume;
@property(class, nonatomic, readonly) NSArray<NSNumber *> *skinScaleOptions;
@property(nonatomic) NSInteger skinScalePercent;
@property(nonatomic, readonly) BOOL muted;
@property(nonatomic, weak) NSWindow *settingsWindow;
@property(nonatomic, readonly) BOOL mini, lyricPinned, desktopLyricsMode, desktopLyricsLocked;
@property(nonatomic, readonly) NSString *activeTopMostKey;
- (NSInteger)windowOption:(NSString *)key;
- (void)setWindowOption:(NSString *)key value:(NSInteger)value;
- (void)show;
- (BOOL)saveSession;
@property(nonatomic, readonly) Playback *playback;
@property(nonatomic, readonly) PlaylistView *playlistView;
- (void)selectMode:(NSInteger)mode;
- (void)changeVolumeBy:(NSInteger)change;
- (BOOL)equalizerEnabled;
- (NSInteger)equalizerProfile;
- (void)toggleEqualizer;
- (void)selectEqualizerProfile:(NSInteger)profile;
- (void)selectEqualizerCustom;
- (void)resetEqualizer;
- (void)toggleEqualizerSurround;
- (void)toggleDesktopLyrics;
- (void)toggleDesktopLyricsLock;
- (BOOL)validatePlayerCommand:(NSMenuItem *)item;
- (SkinPanel *)previewSkin:(NSString *)name;
- (BOOL)selectSkin:(NSString *)name;
- (NSWindow *)windowForRole:(NSString *)role;
- (NSMenu *)skinMenu;
- (NSMenu *)popupForResource:(NSInteger)resource;
@property(nonatomic, readonly) VisualController *visual;
- (void)addWindowCommands:(NSMenu *)menu;
- (NSMenu *)playbackMenu;
@end
