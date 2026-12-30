#import "AppearanceSettings.h"
#import "Playback.h"
#include "SilentWav.hpp"
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { NSLog(@"失败，第 %d 行：%s", __LINE__, #x); return 1; } } while (0)

static bool until(double seconds, BOOL (^condition)()) {
  NSDate *limit = [NSDate dateWithTimeIntervalSinceNow:seconds];
  while (!condition() && limit.timeIntervalSinceNow > 0)
    [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.01]];
  return condition();
}

int main(int argc, char **argv) {
  @autoreleasepool {
    CHECK(argc == 2);
    namespace fs = std::filesystem;
    auto pattern = (fs::path(argv[1]) / "continuation.XXXXXX").string();
    CHECK(mkdtemp(pattern.data()));
    fs::path root(pattern);
    writeSilentWav(root / "a.wav");
    writeSilentWav(root / "b.wav");
    NSURL *data = [NSURL fileURLWithPath:@(root.c_str()) isDirectory:YES];
    AppearanceSettings *settings = [[AppearanceSettings alloc] initWithDirectory:data];
    auto configure = [&](Playback *player) {
      [player configure:data settings:settings];
      player.mode = 2;
    };
    @autoreleasepool {
      NSURL *dir = [data URLByAppendingPathComponent:@"过滤测试" isDirectory:YES];
      auto config = [[AppearanceSettings alloc] initWithDirectory:dir];
      Playback *player = [[Playback alloc] initSilent:YES];
      [player configure:dir settings:config];
      auto list = player.library.active();
      auto missing = root / "missing.wav";
      list.insert(0, playlist::collect({missing, root / "a.wav"}, false, true));
      list.current = 1;
      CHECK([player saveList:list]);
      CHECK([config saveValues:@{@"IgnoreBadFiles":@1} inSection:@"PlayList"]);
      CHECK([config saveValues:@{@"AutoPlay":@1} inSection:@"Playback"]);
      CHECK([config savePlayerValues:@{@"PlayingFileName":@(missing.c_str())}]);
      CHECK(player.library.active().rows.size() == 2);
      Playback *restored = [[Playback alloc] initSilent:YES];
      [restored configure:dir settings:[[AppearanceSettings alloc] initWithDirectory:dir]];
      [restored restoreStartupPlayback];
      const auto &live = restored.library.active();
      CHECK(live.rows.size() == 1 && live.rows[0].id == 2 && !live.current);
      CHECK(!restored.currentTrack && ![restored canPerform:@"pause"]);
    }
    @autoreleasepool {
      NSURL *dir = [data URLByAppendingPathComponent:@"独立列表" isDirectory:YES];
      auto config = [[AppearanceSettings alloc] initWithDirectory:dir];
      Playback *cache = [[Playback alloc] initSilent:YES];
      [cache configure:dir settings:config];
      auto pending = cache.library.active();
      pending.insert(0, playlist::collect({root / "a.wav", root / "b.wav"}, false, true));
      CHECK([cache saveList:pending]);
      [cache refreshVisibleRows:NSMakeRange(0, 1)];
      CHECK(until(1., ^BOOL { return cache.library.active().rows[0].duration == 2000; }));
      CHECK(cache.library.active().rows[1].duration == 0);
      CHECK([config saveValues:@{@"TagTitleFormat":@"%(Conductor)"} inSection:@"PlayList"]);
      [cache reloadListOptions];
      [cache refreshVisibleRows:NSMakeRange(0, 1)];
      CHECK(until(1., ^BOOL { return cache.library.active().rows[0].extraTags.contains("CONDUCTOR"); }));
      auto restored = playlist::Library(dir.fileSystemRepresentation).active();
      CHECK(restored.rows[0].extraTags.contains("CONDUCTOR"));
      CHECK([config saveValues:@{@"ReadInfoMode":@2} inSection:@"PlayList"]);
      [cache reloadListOptions];
      [cache refreshVisibleRows:NSMakeRange(1, 1)];
      CHECK(!until(.08, ^BOOL { return cache.library.active().rows[1].duration > 0; }));
      CHECK([cache playRow:1]);
      CHECK(until(1., ^BOOL { return cache.library.active().rows[1].duration == 2000; }));
      [cache perform:@"closeFile"];
    }
    auto options = [&](NSDictionary *values) { return [settings saveValues:values inSection:@"Playback"]; };
    auto time = [&] { return [settings playerValue:@"PlayingTime" fallback:-1]; };
    @autoreleasepool {
      Playback *player = [[Playback alloc] initSilent:YES];
      configure(player);
      auto list = player.library.active();
      for (auto name : {"a.wav", "b.wav", "b.wav", "missing.wav", "a.wav"}) {
        playlist::Track t;
        t.path = root / name;
        list.insert(list.rows.size(), {t});
      }
      CHECK([player saveList:list]);
      CHECK([player playRow:2]);
      [player seek:5000 final:YES];
      [player perform:@"pause"];
      CHECK([player createList:@"只浏览"]);
      CHECK([player saveSession:@{}] && time() >= 950 && time() < 1300);
    }
    @autoreleasepool {
      Playback *player = [[Playback alloc] initSilent:YES];
      configure(player);
      [player restoreStartupPlayback];
      CHECK(!player.currentTrack && ![player canPerform:@"pause"]);
      CHECK([player saveSession:@{}] && time() >= 950);
    }
    @autoreleasepool {
      NSURL *dir = [data URLByAppendingPathComponent:@"拖放不自动播放" isDirectory:YES];
      auto config = [[AppearanceSettings alloc] initWithDirectory:dir];
      Playback *drop = [[Playback alloc] initSilent:YES];
      [drop configure:dir settings:config];
      NSURL *source = [NSURL fileURLWithPath:@(root.c_str()) isDirectory:YES];
      CHECK([drop importFiles:@[source] list:drop.library.index() at:0 replace:NO]);
      CHECK(drop.library.active().rows.size() == 2);
      CHECK(![drop canPerform:@"pause"]);
    }
    CHECK((options(@{@"AutoPlay":@1, @"ContinuePlay":@1})));
    @autoreleasepool {
      Playback *player = [[Playback alloc] initSilent:YES];
      configure(player);
      [player restoreStartupPlayback];
      CHECK([player canPerform:@"pause"] && player.library.index() == 1);
      CHECK(player.currentTrack && player.currentTrack->id == player.library.lists()[0].rows[2].id);
      CHECK([player saveSession:@{}] && time() >= 950 && time() < 1400);
    }
    CHECK((options(@{@"ContinuePlay":@0, @"TracksInterval":@1})));
    Playback *player = [[Playback alloc] initSilent:YES];
    configure(player);
    [player restoreStartupPlayback];
    CHECK([player saveSession:@{}] && time() < 400 && [player canPerform:@"pause"]);
    [player selectList:0];
    auto gap = [&] {
      [player seek:9500 final:YES];
      return until(.8, ^BOOL { return ![player canPerform:@"pause"] && [player canPerform:@"stop"]; });
    };
    CHECK([player playRow:0] && gap());
    CHECK(player.library.active().current == player.library.active().rows[1].id);
    CHECK(!until(.45, ^BOOL { return [player marked:1]; }));
    CHECK(until(1., ^BOOL { return [player marked:1]; }));
    CHECK([player playRow:0] && gap());
    [player perform:@"next"];
    CHECK([player marked:2]);
    CHECK(!until(1.15, ^BOOL { return ![player marked:2]; }));
    CHECK([player playRow:0] && gap());
    [player perform:@"stop"];
    CHECK(![player canPerform:@"stop"] && !until(1.15, ^BOOL { return [player canPerform:@"pause"]; }));
    // 坏文件等待三秒后跳到下一行，不叠加一秒曲间间隔。
    CHECK(![player playRow:3] && [player canPerform:@"stop"]);
    CHECK([player.infoItems.firstObject containsString:@"无法播放"]);
    CHECK(!until(2.6, ^BOOL { return [player marked:4]; }));
    CHECK(until(1., ^BOOL { return [player marked:4]; }));
    CHECK(options(@{@"StopWhenFail":@1}));
    [player reloadPlaybackOptions];
    CHECK(![player playRow:3] && ![player canPerform:@"stop"] && ![player canPerform:@"pause"]);
    CHECK(options(@{@"StopWhenFail":@0}));
    [player reloadPlaybackOptions];
    for (int mode : {0, 1}) {
      player.mode = mode;
      CHECK(![player playRow:3] && ![player canPerform:@"stop"]);
    }
    player.mode = 3;
    auto list = player.library.active();
    list.rows = {list.rows[3]};
    CHECK([player saveList:list] && ![player playRow:0]);
    CHECK(until(3.6, ^BOOL { return ![player canPerform:@"stop"]; }));
    CHECK(![player canPerform:@"pause"]);
    fs::remove_all(root);
  }
}
