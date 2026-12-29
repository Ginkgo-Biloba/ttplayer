#pragma once
#import <AppKit/AppKit.h>

#include "Playlist.hpp"
@class SkinPanel, AppearanceSettings;
@interface Playback : NSObject
@property(nonatomic, copy) void (^refresh)(void);
@property(nonatomic, weak) NSWindow *window;
@property(nonatomic) NSInteger mode, titleSlideOption;
@property(nonatomic, readonly) NSArray<NSString *> *infoItems;
@property(nonatomic, copy) void (^refreshStatus)(void);
@property(nonatomic) BOOL elapsed;
- (instancetype)initSilent:(BOOL)silent;
@property(nonatomic, copy) void (^changed)(void);
@property(nonatomic, copy) void (^selected)(NSRange);
@property(nonatomic) BOOL autoSwitch;
@property(nonatomic, readonly) AppearanceSettings *settings;
- (void)configure:(NSURL *)data settings:(AppearanceSettings *)settings;
- (const playlist::Library &)library;
- (const playlist::Track *)currentTrack;
- (BOOL)saveSession:(NSDictionary *)windowValues;
- (BOOL)marked:(NSUInteger)row;
- (void)rememberRow:(NSUInteger)row;
@property(nonatomic) BOOL playFollowCursor;
@property(nonatomic, copy) NSUInteger (^takeSelectedCursor)(void);
- (BOOL)playRow:(NSUInteger)row;
- (void)selectList:(NSUInteger)index;
- (BOOL)createList:(NSString *)name;
- (void)renameList:(NSUInteger)index to:(NSString *)name;
- (void)removeList;
- (BOOL)saveList:(playlist::List)list;
- (BOOL)importFiles:(NSArray<NSURL *> *)files list:(NSUInteger)index
                 at:(NSUInteger)row replace:(BOOL)replace;
- (BOOL)openFiles:(NSArray<NSURL *> *)files;
- (void)setVolume:(NSInteger)volume muted:(BOOL)muted;
- (void)update:(SkinPanel *)panel;
- (BOOL)canPerform:(NSString *)command;
- (void)perform:(NSString *)command;
- (void)seek:(NSInteger)value final:(BOOL)final;
- (void)outputChanged;
@end
