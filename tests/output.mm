#import "AppearanceSettings.h"
#import "Playback.h"
#include "SilentWav.hpp"
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { NSLog(@"失败，第 %d 行：%s", __LINE__, #x); return 1; } } while (0)

@interface Playback (OutputTest)
- (void)outputChanged;
- (AudioOutput *)selectedOutput;
@end

@interface TestOutput : AudioOutput
@property(nonatomic) int rate, queries;
@end
@implementation TestOutput
- (int)sampleRate {
  ++_queries;
  return _rate;
}
@end

@interface TestPlayback : Playback
@property(nonatomic, copy) NSArray<AudioOutput *> *availableOutputs;
@property(nonatomic) AudioDeviceID defaultOutputID;
@end
@implementation TestPlayback
@end

static TestOutput *device(NSString *uid, int index, int rate) {
  TestOutput *item = [TestOutput new];
  item.name = @"同名设备";
  item.uid = uid;
  item.deviceID = 100 + index;
  item.bassIndex = index;
  item.rate = rate;
  return item;
}

int main(int argc, char **argv) {
  @autoreleasepool {
    CHECK(argc == 2);
    namespace fs = std::filesystem;
    auto pattern = (fs::path(argv[1]) / "output.XXXXXX").string();
    CHECK(mkdtemp(pattern.data()));
    fs::path root(pattern);
    writeSilentWav(root / "a.wav");
    writeSilentWav(root / "b.wav");
    NSURL *data = [NSURL fileURLWithPath:@(root.c_str()) isDirectory:YES];
    auto settings = [[AppearanceSettings alloc] initWithDirectory:data];
    TestOutput *speaker = device(@"speaker", 2, 44100);
    TestOutput *headset = device(@"耳机 & USB", 3, 48000);
    auto configure = [&]() {
      auto player = [[TestPlayback alloc] initSilent:YES];
      player.availableOutputs = @[speaker, headset];
      player.defaultOutputID = speaker.deviceID;
      [player configure:data settings:settings];
      player.mode = 2;
      return player;
    };
    CHECK(([settings saveValues:@{@"OutputDevice":@3, @"ResampleRate":@(-1)} inSection:@"Device"]));
    @autoreleasepool {
      auto player = configure();
      auto list = player.library.active();
      list.insert(0, playlist::collect({root / "a.wav", root / "b.wav"}, false, true));
      playlist::Track missing;
      missing.path = root / "missing.wav";
      list.insert(1, {missing});
      CHECK([player saveList:list]);
      // 旧编号即使恰好可用也不能据此猜测设备身份。
      CHECK(!player.outputUID && !player.selectedOutput.selectable && ![player playRow:0]);
      CHECK(![player canPerform:@"stop"] && !player.library.active().current);
      CHECK([player selectOutputUID:headset.uid]);
      NSDictionary *values = [settings valuesInSection:@"Device"];
      CHECK([values[@"OutputDeviceUID"] isEqual:headset.uid] && !values[@"OutputDevice"]);
      CHECK([player playRow:0] && headset.queries >= 2 && speaker.queries == 0);
      [player seek:4000 final:YES];
      [player perform:@"pause"];
      CHECK([player saveSession:@{}]);
    }
    CHECK([settings saveValues:@{@"AutoPlay":@1} inSection:@"Playback"]);
    @autoreleasepool {
      auto player = configure();
      // 冷启动时原编号已属于另一台设备，同名也不能替换。
      player.availableOutputs = @[speaker, device(@"other", 3, 96000)];
      auto row = player.library.active().current;
      CHECK(row && [player.outputUID isEqual:headset.uid]);
      [player restoreStartupPlayback];
      CHECK(!player.currentTrack && ![player canPerform:@"stop"]);
      CHECK([player.infoItems.firstObject containsString:@"输出设备不可用"]);
      CHECK(player.library.active().current == row && ![player playRow:2]);
      CHECK(player.library.active().current == row && ![player canPerform:@"stop"]);
      TestOutput *back = device(headset.uid, 7, 48000);
      player.availableOutputs = @[speaker, back];
      [player outputChanged];
      CHECK(player.selectedOutput.bassIndex == 7 && !player.currentTrack);
      CHECK([player playRow:0] && back.queries > 0);
      player.defaultOutputID = 0;
      [player outputChanged];
      CHECK([player canPerform:@"pause"] && player.selectedOutput == back);
      player.availableOutputs = @[speaker];
      [player outputChanged];
      CHECK(![player canPerform:@"stop"] && player.library.active().current == row);
      CHECK([player.outputUID isEqual:headset.uid] && !player.selectedOutput.selectable);
      back.rate = 0;
      player.availableOutputs = @[speaker, back];
      [player outputChanged];
      CHECK(!player.currentTrack && [player playRow:0]);
      [player perform:@"pause"];
      player.availableOutputs = @[speaker];
      [player outputChanged];
      CHECK(![player canPerform:@"stop"]);
      // 歌曲错误已经安排了三秒后跳歌，设备掉线必须取消这次等待。
      player.availableOutputs = @[speaker, back];
      [player outputChanged];
      CHECK(![player playRow:1] && [player canPerform:@"stop"]);
      player.availableOutputs = @[speaker];
      [player outputChanged];
      CHECK(![player canPerform:@"stop"] && !player.currentTrack);
      player.defaultOutputID = speaker.deviceID;
      CHECK([player selectOutputUID:@""] && player.selectedOutput.deviceID == speaker.deviceID);
      CHECK(!player.currentTrack && [player playRow:2]);
    }
    // 真实 BASS 初始化失败，使用不存在的编号，不向物理设备送音频。
    audio::Player invalid;
    invalid.setOutputDevice(999999, "unavailable");
    CHECK(!invalid.open(root / "a.wav") && invalid.outputFailed());
    fs::remove_all(root);
  }
  return 0;
}
