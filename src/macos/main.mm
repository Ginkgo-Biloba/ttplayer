#import "PlayerDelegate.h"

int main() {
  @autoreleasepool {
    NSApplication *app = NSApplication.sharedApplication;
    [app setActivationPolicy:NSApplicationActivationPolicyRegular];
    // NSApplication 只弱引用代理，必须持有它直到事件循环结束。
    __attribute__((objc_precise_lifetime)) PlayerDelegate *delegate = [PlayerDelegate new];
    app.delegate = delegate;
    [app run];
  }
  return 0;
}
