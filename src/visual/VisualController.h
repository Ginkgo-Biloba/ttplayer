#pragma once
#import <AppKit/AppKit.h>
@class AppearanceSettings, SkinController, SkinPanel;

@interface VisualController : NSObject
- (instancetype)initWithOwner:(SkinController *)owner;
- (void)attach:(SkinPanel *)panel layout:(AppearanceSettings *)layout style:(NSDictionary *)style;
@property(nonatomic, readonly) NSInteger mode, content;
@property(nonatomic, readonly) NSDictionary *options, *style, *fullscreen;
@property(nonatomic, readonly) NSWindow *window;
- (BOOL)save:(NSDictionary *)values section:(NSString *)section;
- (void)cycle;
- (void)enter:(NSInteger)content;
- (void)exit;
- (void)refresh;
@end

NSString *TTLayoutSlot(NSDictionary *fullscreen, NSInteger mode);
NSColor *TTVisualColor(NSString *hex);
