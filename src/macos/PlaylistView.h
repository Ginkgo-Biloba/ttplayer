#pragma once
#import <AppKit/AppKit.h>
namespace playlist { struct Track; }
@class Playback, SkinPanel;

@interface PlaylistView : NSView <NSTextInputClient>
- (instancetype)initWithPanel:(SkinPanel *)panel playback:(Playback *)playback
                       layout:(NSURL *)layout;
@property(nonatomic, readonly) NSFont *listFont;
@property(nonatomic, copy, readonly) NSString *listFontFamily;
@property(nonatomic, readonly) CGFloat rowHeightMultiplier;
@property(nonatomic, readonly) NSDictionary<NSString *, NSColor *> *listColors;
- (void)refreshStyle;
- (NSMenu *)commands;
- (BOOL)canRunMenuCommand:(NSInteger)command;
- (void)runMenuCommand:(NSInteger)command;
- (void)showProperties:(playlist::Track)track;
- (void)selectRange:(NSRange)range;
- (BOOL)drop:(NSArray<NSURL *> *)files point:(NSPoint)point;
@end
