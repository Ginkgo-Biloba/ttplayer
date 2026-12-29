#pragma once
#import <AppKit/AppKit.h>
@class Playback, SkinPanel;

@interface PlaylistView : NSView
- (instancetype)initWithPanel:(SkinPanel *)panel playback:(Playback *)playback
                       layout:(NSURL *)layout;
- (NSMenu *)commands;
- (void)selectRange:(NSRange)range;
- (BOOL)drop:(NSArray<NSURL *> *)files point:(NSPoint)point;
@end
