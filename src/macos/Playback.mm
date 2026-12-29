#import "Playback.h"
#import "SkinPanel.h"
#import <CoreAudio/CoreAudio.h>
#include "Player.hpp"
#include <algorithm>
#include <memory>

namespace {
using audio::State;
const AudioObjectPropertyAddress output = {
  kAudioHardwarePropertyDefaultOutputDevice, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain
};
const AudioObjectPropertyAddress devices = {
  kAudioHardwarePropertyDevices, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain
};

UInt32 property(AudioObjectID device, const AudioObjectPropertyAddress &address) {
  UInt32 value = 0, size = sizeof(value);
  if (!device || AudioObjectGetPropertyData(device, &address, 0, nullptr, &size, &value) != noErr)
    return 0;
  return value;
}

bool alive(AudioObjectID id) {
  return property(id, {kAudioDevicePropertyDeviceIsAlive, kAudioObjectPropertyScopeGlobal,
                       kAudioObjectPropertyElementMain}) != 0;
}
}

@implementation Playback {
  std::unique_ptr<audio::Player> _player;
  NSArray<NSURL *> *_files;
  NSInteger _index;
  NSUInteger _session;
  NSMutableArray<NSNumber *> *_order;
  NSTimer *_timer;
  AudioObjectPropertyListenerBlock _listener;
  AudioObjectID _output;
  BOOL _muted, _silent;
  double _preview;
}

- (instancetype)initSilent:(BOOL)silent {
  if (!(self = [super init])) return nil;
  _silent = silent;
  _elapsed = YES;
  _preview = -1;
  _player = std::make_unique<audio::Player>(silent);
  return self;
}

- (void)dealloc {
  [_timer invalidate];
  if (_listener) {
    for (const auto &address : {output, devices})
      AudioObjectRemovePropertyListenerBlock(kAudioObjectSystemObject, &address,
        dispatch_get_main_queue(), _listener);
  }
}

- (void)observeOutput {
  if (_silent || _listener) return;
  _output = property(kAudioObjectSystemObject, output);
  __weak Playback *weakSelf = self;
  _listener = ^(UInt32, const AudioObjectPropertyAddress *) {
    [weakSelf outputChanged];
  };
  for (const auto &address : {output, devices})
    AudioObjectAddPropertyListenerBlock(kAudioObjectSystemObject, &address,
      dispatch_get_main_queue(), _listener);
}

- (void)outputChanged {
  AudioObjectID previous = _output;
  _output = property(kAudioObjectSystemObject, output);
  if (_player->state() != State::playing || !previous) return;
  if (!_output || !alive(previous)) {
    [self perform:@"pause"];
  } else if (previous != _output) {
    // 有些蓝牙设备先切走默认输出，稍后才从设备列表消失。
    NSUInteger session = _session;
    __weak Playback *weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 300 * NSEC_PER_MSEC),
      dispatch_get_main_queue(), ^{
        Playback *host = weakSelf;
        if (host && session == host->_session && !alive(previous)) [host perform:@"pause"];
      });
  }
}

- (void)notify {
  if (_player->state() != State::playing) {
    [_timer invalidate];
    _timer = nil;
  } else if (!_timer) {
    __weak Playback *weakSelf = self;
    _timer = [NSTimer timerWithTimeInterval:0.1 repeats:YES block:^(NSTimer *) {
      [weakSelf tick];
    }];
    [NSRunLoop.mainRunLoop addTimer:_timer forMode:NSRunLoopCommonModes];
  }
  if (_refresh) _refresh();
}

- (void)tick {
  if (_player->pollEnd()) {
    _preview = -1;
    if (_mode == 1) _player->play();
    else if (_mode != 0 && [self canPerform:@"next"]) {
      [self perform:@"next"];
      return;
    }
  }
  [self notify];
}

- (void)setVolume:(NSInteger)volume muted:(BOOL)muted {
  _muted = muted;
  _player->volume(int(volume), muted);
}

- (void)setMode:(NSInteger)mode {
  if (_mode == mode) return;
  _mode = mode;
  [self rebuildOrder];
}

- (void)rebuildOrder {
  _order = [NSMutableArray new];
  for (NSUInteger i = 0; i < _files.count; ++i) [_order addObject:@(i)];
  if (_mode != 4 || _order.count < 2) return;
  [_order exchangeObjectAtIndex:0 withObjectAtIndex:_index];
  for (NSUInteger i = 1; i < _order.count; ++i) {
    [_order exchangeObjectAtIndex:i withObjectAtIndex:1 + arc4random_uniform(uint32_t(i))];
  }
}

- (void)error:(NSString *)text {
  if (!_window.visible || _window.attachedSheet) return;
  NSAlert *alert = [NSAlert new];
  alert.messageText = text;
  [alert beginSheetModalForWindow:_window completionHandler:nil];
}

- (BOOL)openFiles:(NSArray<NSURL *> *)files {
  if (!files.count) return NO;
  for (NSURL *file in files) if (!file.isFileURL) return NO;
  [self observeOutput];
  if (!_player->open(files.firstObject.fileSystemRepresentation)) {
    [self error:[NSString stringWithFormat:@"无法播放「%@」，请检查文件格式和音频输出设备。",
                 files.firstObject.lastPathComponent]];
    return NO;
  }
  ++_session;
  _files = [files copy];
  _index = 0;
  _preview = -1;
  [self rebuildOrder];
  [self notify];
  return YES;
}

- (void)chooseFiles {
  NSOpenPanel *picker = [NSOpenPanel openPanel];
  picker.allowsMultipleSelection = YES;
  picker.canChooseDirectories = NO;
  // OGG 等扩展名在没有第三方文件关联时可能不属于系统的音频类型。
  picker.message = @"选择一个或多个本地音频文件";
  if ([picker runModal] == NSModalResponseOK) [self openFiles:picker.URLs];
}

- (BOOL)canPerform:(NSString *)command {
  if ([command isEqual:@"open"]) return YES;
  if (!_files.count) return NO;
  if ([command isEqual:@"play"]) return _player->state() != State::playing;
  if ([command isEqual:@"pause"]) return _player->state() == State::playing;
  if ([command isEqual:@"stop"] || [command isEqual:@"progress"]) return _player->state() != State::stopped;
  if ([command isEqual:@"prev"] || [command isEqual:@"next"]) {
    if (_mode == 1 || _mode == 3 || _mode == 4) return YES;
    return [command isEqual:@"next"] ? _index + 1 < NSInteger(_files.count) : _index > 0;
  }
  return NO;
}

- (void)perform:(NSString *)command {
  if ([command isEqual:@"toggle"]) command = _player->state() == State::playing ? @"pause" : @"play";
  if (![self canPerform:command]) return;
  if ([command isEqual:@"open"]) {
    [self chooseFiles];
    return;
  }
  ++_session;
  _preview = -1;
  if ([command isEqual:@"play"]) {
    if (!_player->play()) [self error:@"无法恢复播放，请检查音频输出设备。"];
  } else if ([command isEqual:@"pause"]) {
    if (!_player->pause()) _player->stop();
  } else if ([command isEqual:@"stop"]) {
    _player->stop();
  } else if ([command isEqual:@"prev"] || [command isEqual:@"next"]) {
    NSInteger pos = [_order indexOfObject:@(_index)];
    NSInteger count = _files.count;
    NSInteger step = [command isEqual:@"next"] ? 1 : -1;
    NSInteger next = _order[(pos + step + count) % count].integerValue;
    NSURL *file = _files[next];
    if (_player->open(file.fileSystemRepresentation)) _index = next;
    else [self error:[NSString stringWithFormat:@"无法播放「%@」。", file.lastPathComponent]];
  }
  [self notify];
}

- (void)seek:(NSInteger)value final:(BOOL)final {
  if (![self canPerform:@"progress"]) return;
  _preview = _player->duration() * value / 10000.;
  if (final) {
    if (!_player->seek(_preview)) [self error:@"无法跳转到指定位置。"];
    _preview = -1;
  }
  [self notify];
}

- (void)update:(SkinPanel *)panel {
  if (!panel) return;
  for (NSString *name in @[@"play", @"pause", @"stop", @"prev", @"next", @"open", @"progress"])
    [panel setControl:name enabled:[self canPerform:name] checked:NO];
  BOOL playing = _player->state() == State::playing;
  [panel setPlaying:playing];
  double duration = _player->duration();
  double position = _preview < 0 ? _player->position() : _preview;
  [panel setControl:@"progress" value:duration ? lround(position * 10000. / duration) : 0];
  NSInteger seconds = _elapsed ? position : MAX(0., duration - position);
  NSString *clock = [NSString stringWithFormat:@"%@%02ld:%02ld", _elapsed ? @"" : @"-",
                     seconds / 60, seconds % 60];
  [panel setText:clock forControl:@"led"];
  if (!_files.count) return;
  [panel setText:@(_player->title().c_str()) forControl:@"info"];
  [panel setText:playing ? @"播放" : _player->state() == State::paused ? @"暂停" : @"停止"
      forControl:@"status"];
  [panel setText:_muted ? @"静音" : _player->channels() == 1 ? @"单声道" : @"立体声"
      forControl:@"stereo"];
}
@end
