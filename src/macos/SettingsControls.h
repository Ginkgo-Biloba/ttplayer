#pragma once
#import <AppKit/AppKit.h>

// 设置窗口保留 AppKit 的跟踪、键盘和辅助功能语义，按需自绘直角控件。
@interface SettingsFrame : NSWindow
@end
@interface SettingsTitleBar : NSView
@end
@interface SettingsButton : NSButton
@end
@interface SettingsCheck : NSButton
@end
// 系统绘制上下箭头，滚轮事件与相邻数字框共用。
@interface SettingsStepper : NSStepper
@end
@interface SettingsPopup : NSPopUpButton
@end
@interface SettingsColor : NSColorWell
@property(nonatomic, copy) NSString *caption;
@end
@interface SettingsModes : NSSegmentedControl
@end
