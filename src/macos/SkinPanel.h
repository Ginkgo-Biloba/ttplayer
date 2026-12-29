#pragma once
#import <AppKit/AppKit.h>

@class SkinPanel;
@protocol SkinPanelDelegate <NSObject>
- (void)panel:(SkinPanel *)panel activate:(NSString *)control;
- (void)panel:(SkinPanel *)panel changed:(NSString *)control value:(NSInteger)value final:(BOOL)final;
@end

@interface SkinPanel : NSView
+ (NSDictionary<NSString *, SkinPanel *> *)panelsWithPackage:(NSURL *)url;
@property(nonatomic, weak) id<SkinPanelDelegate> delegate;
@property(nonatomic, readonly) NSPoint offset;
@property(nonatomic, readonly) NSRect listBounds;
@property(nonatomic, readonly) NSDictionary *listStyle;
@property(nonatomic, readonly) NSImage *toolbarHot;
@property(nonatomic, copy) BOOL (^fileDrop)(NSArray<NSURL *> *files);
- (NSRect)frameForControl:(NSString *)name;
- (NSString *)controlAt:(NSPoint)point;
- (NSInteger)stateForControl:(NSString *)name;
- (void)setControl:(NSString *)name enabled:(BOOL)enabled checked:(BOOL)checked;
- (void)setControl:(NSString *)name value:(NSInteger)value;
- (void)setPlaying:(BOOL)playing;
- (void)setText:(NSString *)text forControl:(NSString *)name;
- (void)setPlaybackMode:(NSInteger)mode;
@end

NSImage *TTMenuIcon(NSURL *resources, unsigned int command);
