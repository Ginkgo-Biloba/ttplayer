#pragma once
#import <AppKit/AppKit.h>

// 使用 AppKit 的跟踪、键盘和辅助功能语义，只替换设置窗口内的绘制。
@interface SettingsFrame : NSWindow
@end
@interface SettingsTitleBar : NSView
@end
@interface SettingsButton : NSButton
@end
@interface SettingsCheck : NSButton
@end
@interface SettingsStepper : NSStepper
@end
@interface SettingsPopup : NSPopUpButton
@end
@interface SettingsColor : NSColorWell
@property(nonatomic, copy) NSString *caption;
@end
@interface SettingsModes : NSSegmentedControl
@end
