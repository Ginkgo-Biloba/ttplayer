#pragma once

#import <AppKit/AppKit.h>
#include "AppPaths.hpp"

@interface PlayerDelegate : NSObject <NSApplicationDelegate>
@property(nonatomic, strong, readonly) NSWindow *window;
- (void)createMenu;
- (void)prepareWindow:(const AppPaths &)paths;
@end
