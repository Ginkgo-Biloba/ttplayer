#pragma once
#import <AppKit/AppKit.h>

@class SkinPanel;
@interface Playback : NSObject
@property(nonatomic, copy) void (^refresh)(void);
@property(nonatomic, weak) NSWindow *window;
@property(nonatomic) NSInteger mode;
@property(nonatomic) BOOL elapsed;
- (instancetype)initSilent:(BOOL)silent;
- (BOOL)openFiles:(NSArray<NSURL *> *)files;
- (void)setVolume:(NSInteger)volume muted:(BOOL)muted;
- (void)update:(SkinPanel *)panel;
- (BOOL)canPerform:(NSString *)command;
- (void)perform:(NSString *)command;
- (void)seek:(NSInteger)value final:(BOOL)final;
- (void)outputChanged;
@end
