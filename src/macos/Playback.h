#pragma once
#import <AppKit/AppKit.h>
#import "AudioOutput.h"

extern NSNotificationName const PlaybackOutputsChanged;

#include "Playlist.hpp"
#include "Player.hpp"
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
@property(nonatomic, copy) void (^currentChanged)(void);
@property(nonatomic, copy) void (^selected)(NSRange);
@property(nonatomic) BOOL autoSwitch;
@property(nonatomic, readonly) AppearanceSettings *settings;
- (void)configure:(NSURL *)data settings:(AppearanceSettings *)settings;
- (void)restoreStartupPlayback;
- (audio::State)visualState;
@property(nonatomic,readonly) NSUInteger trackRevision;
- (int64_t)positionMs;
- (int64_t)durationMs;
- (void)seekToMs:(int64_t)time;
- (void)readVisual:(NSInteger)mode count:(int)count samples:(std::vector<float> &)data;
- (void)reloadPlaybackOptions;
- (void)reloadDeviceOptions;
@property(nonatomic, readonly) NSString *outputUID;
- (NSArray<AudioOutput *> *)outputChoices;
- (BOOL)selectOutputUID:(NSString *)uid;
- (void)reloadEqualizerOptions;
- (void)reloadListOptions;
- (void)refreshVisibleRows:(NSRange)range;
- (NSString *)displayTitle:(const playlist::Track &)row;
- (NSString *)trackTip:(NSUInteger)index;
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
- (BOOL)sortListsByName:(BOOL)ascending;
- (void)removeListAtIndex:(NSUInteger)index;
- (BOOL)importPlaylist:(NSURL *)file;
- (BOOL)saveList:(playlist::List)list;
- (BOOL)importFiles:(NSArray<NSURL *> *)files list:(NSUInteger)index
                 at:(NSUInteger)row replace:(BOOL)replace;
- (BOOL)openFiles:(NSArray<NSURL *> *)files;
- (void)setVolume:(NSInteger)volume muted:(BOOL)muted;
- (BOOL)equalizerEnabled;
- (NSInteger)equalizerProfile;
- (NSInteger)equalizerBand:(NSInteger)band;
- (NSInteger)equalizerPreamp;
- (NSInteger)equalizerBalance;
- (NSInteger)equalizerSurround;
- (void)setEqualizerEnabled:(BOOL)enabled;
- (void)selectEqualizerProfile:(NSInteger)profile;
- (void)selectEqualizerCustom;
- (void)resetEqualizer;
- (void)toggleEqualizerSurround;
- (void)changeEqualizerControl:(NSString *)control value:(NSInteger)value final:(BOOL)final;
- (void)update:(SkinPanel *)panel;
- (BOOL)canPerform:(NSString *)command;
- (void)perform:(NSString *)command;
- (void)seek:(NSInteger)value final:(BOOL)final;
- (void)outputChanged;
@end
