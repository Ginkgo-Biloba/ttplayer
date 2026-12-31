#pragma once
#import <AppKit/AppKit.h>

@class SkinPanel, PanelDrag;
@protocol SkinPanelDelegate <NSObject>
- (NSMenu *)popupForResource:(NSInteger)resource;
- (void)panelMouseDown:(SkinPanel *)panel;
- (void)finishPanelDrag;
- (PanelDrag *)beginDrag:(SkinPanel *)panel at:(NSPoint)point edges:(unsigned)edges;
- (void)panel:(SkinPanel *)panel activate:(NSString *)control;
- (void)panel:(SkinPanel *)panel changed:(NSString *)control value:(NSInteger)value final:(BOOL)final;
@end

@interface SkinPanel : NSView
+ (NSDictionary<NSString *, SkinPanel *> *)panelsWithPackage:(NSURL *)url;
@property(nonatomic, weak) id<SkinPanelDelegate> delegate;
@property(nonatomic, readonly) NSString *skinName, *author, *homepage, *email;
@property(nonatomic, readonly) NSPoint offset;
@property(nonatomic, readonly) NSRect listBounds;
@property(nonatomic, readonly) NSRect lyricBounds;
@property(nonatomic, readonly) NSSize minimumPanelSize, scaledPanelSize, scaledMinimumSize;
@property(nonatomic) CGFloat skinScale;
- (unsigned)resizeEdgesAt:(NSPoint)point;
@property(nonatomic, readonly) NSRect visualBounds;
@property(nonatomic, readonly) NSDictionary *visualStyle;
@property(nonatomic, readonly) NSDictionary *listStyle;
@property(nonatomic, readonly) NSImage *toolbarHot;
@property(nonatomic, readonly) CGFloat scrollbarWidth;
@property(nonatomic, readonly) NSArray<NSImage *> *scrollButtons, *scrollThumbs;
@property(nonatomic, readonly) NSImage *scrollTrack;
@property(nonatomic, readonly) BOOL stretchThumb;
@property(nonatomic, copy) BOOL (^fileDrop)(NSArray<NSURL *> *files);
- (NSRect)frameForControl:(NSString *)name;
- (NSString *)controlAt:(NSPoint)point;
- (NSInteger)stateForControl:(NSString *)name;
- (void)setControl:(NSString *)name enabled:(BOOL)enabled checked:(BOOL)checked;
- (void)setControl:(NSString *)name value:(NSInteger)value;
- (void)setPlaying:(BOOL)playing;
- (void)setInfoItems:(NSArray<NSString *> *)items option:(NSInteger)option;
- (void)setText:(NSString *)text forControl:(NSString *)name;
- (void)setPlaybackMode:(NSInteger)mode;
@end

NSImage *TTMenuIcon(NSURL *resources, unsigned int command);
