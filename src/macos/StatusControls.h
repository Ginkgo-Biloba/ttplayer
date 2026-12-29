#pragma once
#import <AppKit/AppKit.h>

@class Playback;
@interface StatusControls : NSView <NSMenuDelegate>
- (instancetype)initWithPlayback:(Playback *)playback;
- (void)refresh;
@end
