#import "Playback.h"
#import "PlaylistFile.h"
#import "AppearanceSettings.h"
#import "SkinPanel.h"
#import <CoreAudio/CoreAudio.h>
#include "Player.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <unordered_map>
#include <set>

NSNotificationName const PlaybackOutputsChanged = @"PlaybackOutputsChanged";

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

const AudioObjectPropertyAddress deviceAlive = {
  kAudioDevicePropertyDeviceIsAlive, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain
};

using EqPreset = std::array<float, 10>;
constexpr std::array<EqPreset, 13> eqPresets{{
  {{4, 2, 0, -3, -6, -6, -3, 0, 3, 5}},
  {{3, 1, 0, -2, -4, -4, -2, 0, 1, 2}},
  {{-2, 0, 2, 4, -2, -2, 0, 0, 4, 4}},
  {{-6, 0, 0, 0, 0, 0, 4, 0, 4, 0}},
  {{-2, 3, 4, 1, -2, -2, 0, 0, 4, 4}},
  {{-6, 1, 4, -2, -2, -4, 0, 0, 6, 6}},
  {{-2, 0, 0, 2, 2, 0, 0, 0, 4, 4}},
  {{0, 0, 0, 4, 4, 4, 0, 2, 3, 4}},
  {{0, 8, 8, 4, 0, 0, 0, 0, 2, 2}},
  {{-2, 0, 2, 1, 0, 0, 0, 0, -2, -4}},
  {{-4, 0, 2, 1, 0, 0, 0, 0, -4, -6}},
  {{0, 0, 0, 4, 5, 3, 6, 3, 0, 0}},
  {{-4, 0, 2, 1, 0, 0, 0, 0, -4, -6}}
}};

bool parseNumber(NSString *text, float &value) {
  NSScanner *scanner = [NSScanner scannerWithString:text ?: @""];
  double number = 0;
  if (![scanner scanDouble:&number] || !scanner.isAtEnd || !std::isfinite(number)) return NO;
  value = static_cast<float>(number);
  return YES;
}

audio::EqualizerState parseCurve(NSString *text, const audio::EqualizerState &fallback) {
  audio::EqualizerState result = fallback;
  NSArray<NSString *> *parts = [text componentsSeparatedByString:@":"];
  if (parts.count != 2) return result;
  float preamp = 0;
  if (!parseNumber(parts[0], preamp)) return result;
  NSArray<NSString *> *bands = [parts[1] componentsSeparatedByString:@","];
  if (bands.count != 10) return result;
  std::array<float, 10> values{};
  for (NSUInteger i = 0; i < bands.count; ++i)
    if (!parseNumber(bands[i], values[i])) return result;
  result.preamp_db = std::clamp(preamp, -12.f, 12.f);
  result.bands_db = values;
  return result;
}

NSString *curveString(const audio::EqualizerState &state) {
  NSMutableString *result = [NSMutableString stringWithFormat:@"%.3g:", state.preamp_db];
  for (NSUInteger i = 0; i < state.bands_db.size(); ++i) {
    if (i) [result appendString:@","];
    [result appendFormat:@"%.3g", state.bands_db[i]];
  }
  return result;
}
}

@implementation Playback {
  std::unique_ptr<audio::Player> _player;
  std::unique_ptr<playlist::Library> _library;
  AppearanceSettings *_settings;
  playlist::Shuffle _shuffle;
  dispatch_queue_t _tags;
  NSInteger _readInfoMode;
  std::string _tagFormat, _defaultFormat;
  std::set<std::string> _fields;
  NSUInteger _formatRevision;
  std::set<std::pair<std::string, playlist::Id>> _pendingTags;
  std::string _sourceList;
  NSString *_lastPath, *_lastMember;
  BOOL _stopWhenFail;
  NSInteger _tracksInterval;
  NSTimer *_transition;
  std::set<std::pair<std::string, playlist::Id>> _failed;
  NSString *_failureMessage;
  NSInteger _lastSubTrack, _lastTime;
  playlist::Id _sourceRow;
  NSUInteger _session;
  NSTimer *_timer;
  AudioObjectPropertyListenerBlock _listener;
  AudioOutput *_output;
  audio::ChannelMixOptions _mixOptions;
  BOOL _followRate;
  NSUInteger _outputRevision;
  BOOL _muted, _silent;
  double _preview;
  audio::EqualizerState _equalizer, _equalizerCustom;
  NSInteger _equalizerProfile, _equalizerProfileLast;
  BOOL _locateAfterOpen;
}

- (instancetype)initSilent:(BOOL)silent {
  if (!(self = [super init])) return nil;
  _silent = silent;
  _tags = dispatch_queue_create("TTPlayer.tags", DISPATCH_QUEUE_SERIAL);
  _elapsed = YES;
  _preview = -1;
  _player = std::make_unique<audio::Player>(silent);
  return self;
}

- (void)dealloc {
  [_timer invalidate];
  [_transition invalidate];
  if (_listener) {
    if (_output.deviceID)
      AudioObjectRemovePropertyListenerBlock(_output.deviceID, &deviceAlive, dispatch_get_main_queue(), _listener);
    for (const auto &address : {output, devices})
      AudioObjectRemovePropertyListenerBlock(kAudioObjectSystemObject, &address,
        dispatch_get_main_queue(), _listener);
  }
}

- (void)observeOutput {
  if (_silent || _listener) return;
  __weak Playback *weakSelf = self;
  _listener = ^(UInt32, const AudioObjectPropertyAddress *) {
    [weakSelf outputChanged];
  };
  for (const auto &address : {output, devices})
    AudioObjectAddPropertyListenerBlock(kAudioObjectSystemObject, &address,
      dispatch_get_main_queue(), _listener);
}

- (NSArray<AudioOutput *> *)availableOutputs {
  return [AudioOutput available];
}

- (AudioDeviceID)defaultOutputID {
  return property(kAudioObjectSystemObject, output);
}

- (NSArray<AudioOutput *> *)outputChoices {
  AudioOutput *system = [AudioOutput new];
  system.name = @"跟随系统默认设备";
  system.followSystem = YES;
  AudioDeviceID defaultID = self.defaultOutputID;
  NSMutableArray *items = [NSMutableArray arrayWithObject:system];
  system.selected = [_outputUID isEqual:@""];
  BOOL found = system.selected;
  for (AudioOutput *item in self.availableOutputs) {
    if (item.deviceID == defaultID) {
      system.deviceID = item.deviceID;
      system.bassIndex = item.bassIndex;
      system.uid = item.uid;
    }
    item.selected = [item.uid isEqual:_outputUID];
    if (item.selected) found = YES;
    [items addObject:item];
  }
  if (!found) {
    AudioOutput *missing = [AudioOutput new];
    missing.uid = _outputUID;
    missing.selected = YES;
    missing.name = _outputUID ? @"所选设备不可用" : @"旧设备编号，请重新选择";
    [items addObject:missing];
  }
  return items;
}

- (AudioOutput *)selectedOutput {
  for (AudioOutput *item in self.outputChoices)
    if (item.selected) return item;
  return nil;
}

- (BOOL)selectOutputUID:(NSString *)uid {
  if (!uid || ![_settings saveValues:@{@"OutputDeviceUID":uid} inSection:@"Device"]) return NO;
  [self reloadDeviceOptions];
  [NSNotificationCenter.defaultCenter postNotificationName:PlaybackOutputsChanged object:self];
  return YES;
}

- (void)stopForUnavailableOutput {
  if (_sourceRow && _player->state() != State::stopped)
    _lastTime = lround(_player->position() * 1000);
  [self cancelTransition];
  ++_session;
  _preview = -1;
  _player->releaseOutput();
  _sourceRow = 0;
  _sourceList.clear();
  _failureMessage = @"音频输出设备不可用，已停止播放";
  [self rebuildInfo];
  if (_changed) _changed();
  [self notify];
}

- (void)outputChanged {
  NSUInteger revision = ++_outputRevision;
  [NSNotificationCenter.defaultCenter postNotificationName:PlaybackOutputsChanged object:self];
  AudioOutput *next = self.selectedOutput;
  if (_output.deviceID && next.followSystem && next.deviceID != _output.deviceID &&
      (_player->state() != State::stopped || _transition)) {
    // 部分蓝牙设备先改变系统默认输出，稍后才离线。复查前保持绑定原设备。
    AudioDeviceID previous = _output.deviceID;
    if (!property(previous, deviceAlive) || !next.deviceID) {
      [self stopForUnavailableOutput];
    } else {
      __weak Playback *weakSelf = self;
      dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 300 * NSEC_PER_MSEC),
        dispatch_get_main_queue(), ^{
          Playback *host = weakSelf;
          if (!host || revision != host->_outputRevision) return;
          if (!property(previous, deviceAlive)) [host stopForUnavailableOutput];
          [host applyOutput:host.selectedOutput reopen:YES];
        });
      return;
    }
  }
  [self applyOutput:next reopen:YES];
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
  if (_refreshStatus) _refreshStatus();
}

- (void)configure:(NSURL *)data settings:(AppearanceSettings *)settings {
  _settings = settings;
  _titleSlideOption = settings.titleSlideOption;
  _lastPath = [settings playerString:@"PlayingFileName"];
  _lastMember = [settings playerString:@"PlayingFileMember"];
  _lastSubTrack = [settings playerValue:@"PlayingFileSubTrack" fallback:0];
  _lastTime = [settings playerValue:@"PlayingTime" fallback:0];
  _library = std::make_unique<playlist::Library>(data.fileSystemRepresentation,
    [settings playerValue:@"PlayLists" fallback:100], [settings playerValue:@"ActiveList" fallback:0],
    _lastPath.UTF8String, _lastSubTrack, _lastMember.UTF8String,
    [[settings valuesInSection:@"PlayList"][@"IgnoreBadFiles"] boolValue]);
  [self reloadPlaybackOptions];
  [self observeOutput];
  [self reloadDeviceOptions];
  [self reloadEqualizerOptions];
  [self reloadListOptions];
  _playFollowCursor = [settings playerValue:@"PlayFollowCursor" fallback:0] != 0;
  _autoSwitch = [settings playerValue:@"AutoSwitchList" fallback:0] != 0;
  [self rebuildOrder];
}

- (audio::State)visualState { return _player->state(); }
- (int64_t)positionMs { return std::llround((_preview < 0 ? _player->position() : _preview)*1000); }
- (int64_t)durationMs { return std::llround(_player->duration()*1000); }
- (void)seekToMs:(int64_t)time {
  if (![self canPerform:@"progress"]) return;
  _preview = -1;
  if (!_player->seek(std::clamp(time/1000.,0.,_player->duration()))) [self error:@"无法跳转到指定位置。"];
  [self notify];
}

- (void)readVisual:(NSInteger)mode count:(int)count samples:(std::vector<float> &)data {
  if (mode == 2) _player->visualSpectrum(data, count);
  else _player->visualSamples(data, mode == 1 ? 512 : count, mode == 1);
}

- (void)reloadPlaybackOptions {
  NSDictionary *values = [_settings valuesInSection:@"Playback"];
  _stopWhenFail = [values[@"StopWhenFail"] boolValue];
  _tracksInterval = std::clamp<NSInteger>([values[@"TracksInterval"] integerValue], 0, 10);
  double speed = [values[@"Speed"] doubleValue];
  if (!(speed > 0) || !std::isfinite(speed)) speed = 1.;
  _player->setSpeed(speed);
  NSInteger mode = [values[@"ReplayGainMode"] integerValue];
  float preamp = [values[@"ReplayGainPreamp"] floatValue];
  _player->setReplayGainOptions({static_cast<int>(std::clamp(mode, 0L, 2L)),
                                 std::clamp(preamp, -96.f, 96.f)});
  if (_stopWhenFail && _transition && !_failed.empty()) {
    [self cancelTransition];
    [self notify];
  }
}

- (void)reloadDeviceOptions {
  ++_outputRevision;
  NSDictionary *values = [_settings valuesInSection:@"Device"];
  // 空 UID 跟随系统。旧版仅有正整数编号时无法确认身份，保留未选择状态。
  _outputUID = values[@"OutputDeviceUID"];
  if (!_outputUID && (!values[@"OutputDevice"] || [values[@"OutputDevice"] isEqual:@"0"]))
    _outputUID = @"";
  const NSInteger buffer = std::clamp<NSInteger>(
    [values[@"BufferDuration"] integerValue] ?: 500, 100, 5000);
  BASS_SetConfig(BASS_CONFIG_BUFFER, static_cast<DWORD>(buffer));
  _mixOptions.channels = static_cast<audio::OutputChannels>(
    std::clamp<NSInteger>([values[@"OutputChannels"] integerValue], 0, 2));
  _mixOptions.normalize_matrix = [values[@"NormalizeMatrix"] boolValue];
  NSInteger rate = [values[@"ResampleRate"] integerValue];
  _followRate = rate == -1;
  _mixOptions.resample_rate = static_cast<int>(std::max<NSInteger>(0, rate));
  _mixOptions.resample_quality = std::clamp<NSInteger>(
    [values[@"ResampleQuality"] integerValue], 0, 4);
  [self applyOutput:self.selectedOutput reopen:YES];
}

- (BOOL)applyOutput:(AudioOutput *)next reopen:(BOOL)reopen {
  const BOOL changed = next.deviceID != _output.deviceID || next.bassIndex != _output.bassIndex ||
    ![next.uid isEqual:_output.uid];
  if (_listener && next.deviceID != _output.deviceID) {
    if (_output.deviceID)
      AudioObjectRemovePropertyListenerBlock(_output.deviceID, &deviceAlive, dispatch_get_main_queue(), _listener);
    if (next.deviceID)
      AudioObjectAddPropertyListenerBlock(next.deviceID, &deviceAlive, dispatch_get_main_queue(), _listener);
  }
  _output = next;
  if (!next.deviceID && !(_silent && next.followSystem)) {
    if (!reopen || _player->state() != State::stopped || _transition)
      [self stopForUnavailableOutput];
    else
      _player->releaseOutput();
    return NO;
  }
  State state = _player->state();
  const auto *track = changed && reopen && state != State::stopped ? self.currentTrack : nullptr;
  double position = track ? _player->position() : 0;
  if (changed) _player->setOutputDevice(next.bassIndex, next.uid.UTF8String ?: "");
  if (_followRate) _mixOptions.resample_rate = next.sampleRate;
  _player->setChannelMixOptions(_mixOptions);
  if (track) {
    if (!_player->open(*track, position) || (state == State::paused && !_player->pause())) {
      _lastTime = lround(position * 1000);
      [self stopForUnavailableOutput];
      return NO;
    }
    [self rebuildInfo];
    if (_changed) _changed();
    [self notify];
  }
  return YES;
}

- (void)reloadEqualizerOptions {
  NSDictionary *values = [_settings valuesInSection:@"Equalizer"];
  _equalizerProfile = values[@"Profile"] ? [values[@"Profile"] integerValue] : -2;
  if (_equalizerProfile < -2 || _equalizerProfile > 12) _equalizerProfile = -2;
  _equalizerProfileLast = values[@"ProfileLast"] ? [values[@"ProfileLast"] integerValue] : 0;
  if (_equalizerProfileLast < -1 || _equalizerProfileLast > 12) _equalizerProfileLast = 0;

  audio::EqualizerState fallback;
  fallback.bands_db = eqPresets[0];
  if (_equalizerProfile >= 0)
    fallback.bands_db = eqPresets[static_cast<size_t>(_equalizerProfile)];
  _equalizer = parseCurve(values[@"Current"], fallback);
  _equalizerCustom = parseCurve(values[@"Custom"], _equalizer);
  _equalizer.surround = std::clamp<NSInteger>([values[@"Surround"] integerValue], 0, 16);
  _equalizer.balance = std::clamp<NSInteger>([_settings playerValue:@"Balance" fallback:0],
                                             -100, 100) / 100.f;
  _equalizer.enabled = _equalizerProfile != -2;
  _equalizerCustom.surround = _equalizer.surround;
  _equalizerCustom.balance = _equalizer.balance;
  _player->setEqualizer(_equalizer);
}

- (BOOL)equalizerEnabled { return _equalizerProfile != -2; }
- (NSInteger)equalizerProfile { return _equalizerProfile; }
- (NSInteger)equalizerBand:(NSInteger)band {
  return band >= 0 && band < 10 ? lround(_equalizer.bands_db[static_cast<size_t>(band)]) : 0;
}
- (NSInteger)equalizerPreamp { return lround(_equalizer.preamp_db); }
- (NSInteger)equalizerBalance { return lround(_equalizer.balance * 10); }
- (NSInteger)equalizerSurround { return _equalizer.surround; }

- (void)saveEqualizer {
  BOOL ok = [_settings saveValues:@{
    @"Profile":@(_equalizerProfile), @"ProfileLast":@(_equalizerProfileLast),
    @"Current":curveString(_equalizer), @"Custom":curveString(_equalizerCustom),
    @"Surround":@(_equalizer.surround)
  } inSection:@"Equalizer"];
  [_settings savePlayerValue:lround(_equalizer.balance * 100) field:@"Balance"];
  ok = ok && !_settings.warning.length;
  if (!ok && _settings.warning.length) [self error:_settings.warning];
}

- (void)applyEqualizer:(BOOL)save {
  _equalizer.enabled = _equalizerProfile != -2;
  _player->setEqualizer(_equalizer);
  if (save) [self saveEqualizer];
  if (_refresh) _refresh();
  if (_changed) _changed();
}

- (void)setEqualizerEnabled:(BOOL)enabled {
  if (enabled == self.equalizerEnabled) return;
  if (enabled) {
    _equalizerProfile = _equalizerProfileLast == -2 ? -1 : _equalizerProfileLast;
    if (_equalizerProfile < -1 || _equalizerProfile > 12) _equalizerProfile = -1;
  } else {
    _equalizerProfileLast = _equalizerProfile;
    _equalizerProfile = -2;
  }
  [self applyEqualizer:YES];
}

- (void)selectEqualizerProfile:(NSInteger)profile {
  if (profile < 0 || profile >= NSInteger(eqPresets.size())) return;
  _equalizer.bands_db = eqPresets[static_cast<size_t>(profile)];
  _equalizerProfile = profile;
  [self applyEqualizer:YES];
}

- (void)selectEqualizerCustom {
  _equalizer.preamp_db = _equalizerCustom.preamp_db;
  _equalizer.bands_db = _equalizerCustom.bands_db;
  _equalizerProfile = -1;
  [self applyEqualizer:YES];
}

- (void)resetEqualizer {
  _equalizer.preamp_db = 0;
  _equalizer.bands_db.fill(0);
  if (self.equalizerEnabled) {
    _equalizerProfileLast = _equalizerProfile;
    _equalizerProfile = -1;
  }
  [self applyEqualizer:YES];
}

- (void)toggleEqualizerSurround {
  _equalizer.surround = _equalizer.surround ? 0 : 8;
  [self applyEqualizer:YES];
}

- (void)changeEqualizerControl:(NSString *)control value:(NSInteger)value final:(BOOL)final {
  NSInteger number = 0;
  NSScanner *scanner = [NSScanner scannerWithString:[control substringFromIndex:
    [control hasPrefix:@"eqfactor"] ? 8 : control.length]];
  if ([control hasPrefix:@"eqfactor"] && [scanner scanInteger:&number] &&
      number >= 0 && number < 10) {
    if (!self.equalizerEnabled) return;
    _equalizer.bands_db[static_cast<size_t>(number)] =
      std::clamp<NSInteger>(value - 12, -12, 12);
    if (_equalizerProfile != -1) {
      _equalizerProfileLast = _equalizerProfile;
      _equalizerProfile = -1;
    }
    _equalizerCustom = _equalizer;
  } else if ([control isEqual:@"preamp"]) {
    if (!self.equalizerEnabled) return;
    _equalizer.preamp_db = std::clamp<NSInteger>(value - 12, -12, 12);
    if (_equalizerProfile != -1) {
      _equalizerProfileLast = _equalizerProfile;
      _equalizerProfile = -1;
    }
    _equalizerCustom = _equalizer;
  } else if ([control isEqual:@"balance"]) {
    _equalizer.balance = std::clamp<NSInteger>(value - 10, -10, 10) / 10.f;
  } else if ([control isEqual:@"surround"]) {
    _equalizer.surround = std::clamp<NSInteger>(value, 0, 16);
  } else {
    return;
  }
  [self applyEqualizer:final];
}

- (void)restoreStartupPlayback {
  NSDictionary *values = [_settings valuesInSection:@"Playback"];
  if (![values[@"AutoPlay"] boolValue] || !_lastPath.length || _sourceRow || _transition) return;
  size_t index = _library->playing();
  const auto &list = _library->lists()[index];
  size_t row = list.find(list.current);
  if (row == list.rows.size() || list.rows[row].path != _lastPath.UTF8String ||
      list.rows[row].subTrack != _lastSubTrack || list.rows[row].member != _lastMember.UTF8String) {
    [self clearLastTrack];
    return;
  }
  double seconds = [values[@"ContinuePlay"] boolValue] ? _lastTime / 1000. : 0;
  [self openList:index row:row resetOrder:YES resume:seconds];
}

- (AppearanceSettings *)settings { return _settings; }

- (const playlist::Library &)library { return *_library; }

- (void)rememberRow:(NSUInteger)row { _library->rememberRow(row); }

- (BOOL)marked:(NSUInteger)row {
  auto &list = _library->active();
  return _player->state() != State::stopped && _sourceList == list.id &&
         row < list.rows.size() && list.rows[row].id == _sourceRow;
}

- (void)setAutoSwitch:(BOOL)enabled {
  _autoSwitch = enabled;
  [_settings savePlayerValue:enabled field:@"AutoSwitchList"];
}

- (void)setPlayFollowCursor:(BOOL)enabled {
  _playFollowCursor = enabled;
  [_settings savePlayerValue:enabled field:@"PlayFollowCursor"];
  if (_changed) _changed();
}

// 焦点只消费一次。选中的正是当前曲目时继续按模式切歌。
- (NSUInteger)followRow {
  if (!_playFollowCursor || !_takeSelectedCursor) return NSNotFound;
  NSUInteger row = _takeSelectedCursor();
  const auto &list = _library->active();
  return row < list.rows.size() && list.rows[row].id != list.current ? row : NSNotFound;
}

- (void)cancelTransition {
  [_transition invalidate];
  _transition = nil;
  _failed.clear();
}

// 两类等待共用一个可取消的计时器。错误只等三秒，不再叠加曲间间隔。
- (void)waitSeconds:(NSInteger)seconds action:(void (^)(Playback *))action {
  [_transition invalidate];
  __weak Playback *weakSelf = self;
  _transition = [NSTimer timerWithTimeInterval:seconds repeats:NO block:^(NSTimer *timer) {
    Playback *host = weakSelf;
    if (!host || timer != host->_transition) return;
    host->_transition = nil;
    action(host);
  }];
  [NSRunLoop.mainRunLoop addTimer:_transition forMode:NSRunLoopCommonModes];
}

// 先确定目标行，让等待期间的「下一首」从该行继续。到时按行标识重新查找，防止排序后播错。
- (void)advanceAfterFailure:(BOOL)failed {
  const auto &list = _library->active();
  auto count = list.rows.size();
  size_t index = _library->index();
  size_t row = _mode ? [self followRow] : NSNotFound;
  BOOL reset = YES;
  if (row == NSNotFound) {
    if (!_mode) return;
    if (_mode == 1) {
      if (failed || !self.currentTrack) return;
      index = _library->playing();
      row = _library->lists()[index].find(_sourceRow);
    } else {
      size_t next = list.current ? list.find(list.current) + 1 : 0;
      bool last = _mode == 4 ? _shuffle.last() : next >= count;
      if (_autoSwitch && (!count || last)) {
        if (++index == _library->lists().size()) {
          if (_mode == 2) return;
          index = 0;
        }
        [self selectList:index];
        if (_library->active().rows.empty()) return;
        row = 0;
      } else {
        if (!count || (_mode == 2 && last)) return;
        reset = NO;
        row = _mode == 4 ? _shuffle.move(1) : next % count;
      }
    }
  }
  const auto &target = _library->lists()[index];
  auto id = target.rows[row].id;
  if (_failed.contains({target.id, id})) return;
  if (failed || !_tracksInterval) {
    [self openList:index row:row resetOrder:reset resume:0];
    return;
  }
  auto listID = target.id;
  [self persisted:_library->mark(index, id)];
  if (reset) [self rebuildOrder];
  [self waitSeconds:_tracksInterval action:^(Playback *host) {
    const auto &lists = host->_library->lists();
    auto it = std::find_if(lists.begin(), lists.end(), [&](const auto &l) { return l.id == listID; });
    if (it != lists.end()) {
      auto pos = it->find(id);
      if (pos < it->rows.size()) {
        [host openList:it - lists.begin() row:pos resetOrder:NO resume:0];
        return;
      }
    }
    [host notify];
  }];
}

- (void)tick {
  if (_player->outputFailed()) {
    [self stopForUnavailableOutput];
    return;
  }
  auto completion = _player->pollCompletion();
  if (completion != audio::Completion::none && !_silent &&
      (!property(_output.deviceID, deviceAlive) || _player->outputFailed())) {
    [self stopForUnavailableOutput];
    return;
  }
  if (completion != audio::Completion::none) {
    _preview = -1;
    if (completion == audio::Completion::failed && self.currentTrack) {
      auto index = _library->playing();
      [self playbackFailedInList:index row:_library->lists()[index].find(_sourceRow) resetOrder:NO];
      return;
    }
    if (completion == audio::Completion::ended) [self advanceAfterFailure:NO];
    if (_changed) _changed();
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
  if (!_library || _mode != 4) return;
  const auto &list = _library->active();
  _shuffle.reset(list.rows.size(), list.find(list.current));
}

- (void)error:(NSString *)text {
  if (!_window.visible || _window.attachedSheet) return;
  NSAlert *alert = [NSAlert new];
  alert.messageText = text;
  [alert beginSheetModalForWindow:_window completionHandler:nil];
}

- (BOOL)savePlayerState:(NSDictionary *)windowValues {
  if (_sourceRow) _lastTime = lround(_player->position() * 1000);
  NSMutableDictionary *values = [@{
    @"ActiveList":@(_library->active().slot), @"PlayLists":@(_library->lists().size()),
    @"PlayingFileName":_lastPath, @"PlayingFileMember":_lastMember, @"PlayingFileSubTrack":@(_lastSubTrack), @"PlayingTime":@(_lastTime),
    @"AutoSwitchList":@(_autoSwitch), @"PlayFollowCursor":@(_playFollowCursor),
    @"PlayMode":@(_mode), @"ShowElapsedTime":@(_elapsed)
  } mutableCopy];
  [values addEntriesFromDictionary:windowValues];
  return [_settings savePlayerValues:values];
}

- (BOOL)saveSession:(NSDictionary *)windowValues {
  return _library->flush() && [self savePlayerState:windowValues];
}

- (BOOL)persisted:(BOOL)ok {
  if (!ok) [self error:@"无法保存播放列表，请检查写入权限或列表文件格式。"];
  else if (![self savePlayerState:@{}]) [self error:_settings.warning];
  return ok;
}

- (void)setTitleSlideOption:(NSInteger)option {
  _titleSlideOption = option;
  if (_refresh) _refresh();
}

// 只在曲目、标签或列表顺序变化时重建，播放进度刷新不会重置滚动。
- (void)reloadListOptions {
  NSDictionary *options = [_settings valuesInSection:@"PlayList"];
  _readInfoMode = std::clamp<NSInteger>([options[@"ReadInfoMode"] integerValue], 0, 2);
  _tagFormat = [options[@"TagFormat"] isEqual:@"0"] ? "" : [options[@"TagTitleFormat"] ?: @"%A - %T" UTF8String];
  _defaultFormat = [options[@"DefTitleFormat"] ?: @"%F" UTF8String];
  _fields = playlist::formatFields(_tagFormat);
  _fields.merge(playlist::formatFields(_defaultFormat));
  ++_formatRevision;
  _pendingTags.clear();
  if (self.currentTrack) {
    size_t index = _library->playing();
    if (_library->lists()[index].id == _sourceList)
      [self readBatch:index start:_library->lists()[index].find(_sourceRow) count:1];
  }
  [self rebuildInfo];
  if (_refresh) _refresh();
  if (_refreshStatus) _refreshStatus();
}

- (NSString *)displayTitle:(const playlist::Track &)row {
  return @(row.display(_tagFormat, _defaultFormat).c_str()) ?: @"";
}

- (NSString *)trackTip:(NSUInteger)index {
  const auto &rows = _library->active().rows;
  if (index >= rows.size()) return nil;
  const auto &row = rows[index];
  NSString *title = row.title.empty() ? [self displayTitle:row] : @(row.title.c_str());
  NSMutableString *tip = [NSMutableString stringWithFormat:@"标　题：%@", title];
  if (!row.artist.empty()) [tip appendFormat:@"\n艺术家：%@", @(row.artist.c_str())];
  if (!row.album.empty()) [tip appendFormat:@"\n专　辑：%@", @(row.album.c_str())];
  auto info = &row == self.currentTrack ? _player->format() :
    playlist::formatInfo(row.fileType(), row.sampleRate, row.bitrate, row.channels);
  if (!info.empty()) [tip appendFormat:@"\n格　式：%@", @(info.c_str())];
  NSInteger seconds = row.duration / 1000;
  if (&row == self.currentTrack) seconds = _player->duration();
  if (seconds) [tip appendFormat:@"\n长　度：%ld:%02ld", seconds / 60, seconds % 60];
  [tip appendFormat:@"\n文件名：%@", @(row.path.c_str())];
  if (!row.member.empty()) [tip appendFormat:@"\n压缩包成员：%@", @(row.member.c_str())];
  return tip;
}

- (void)rebuildInfo {
  if (!_sourceRow) {
    _infoItems = _failureMessage ? @[_failureMessage] : nil;
    return;
  }
  const auto *track = self.currentTrack;
  if (!track) return;
  NSString *name = [self displayTitle:*track];
  for (const auto &list : _library->lists()) {
    if (list.id == _sourceList) {
      name = [NSString stringWithFormat:@"%zu.%@", list.find(_sourceRow) + 1, name];
      break;
    }
  }
  NSMutableArray *items = [NSMutableArray arrayWithObject:name];
  auto append = ^(NSString *label, NSString *value) {
    if ([value stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet].length)
      [items addObject:[NSString stringWithFormat:@"%@：%@", label, value]];
  };
  append(@"标题", @(track->title.c_str()));
  append(@"艺术家", @(track->artist.c_str()));
  append(@"专辑", @(track->album.c_str()));
  append(@"格式", @(_player->format().c_str()));
  NSInteger seconds = _player->duration();
  if (_player->duration() > 0)
    append(@"长度", seconds >= 3600
      ? [NSString stringWithFormat:@"%ld:%02ld:%02ld", seconds / 3600, seconds / 60 % 60, seconds % 60]
      : [NSString stringWithFormat:@"%ld:%02ld", seconds / 60, seconds % 60]);
  if (![_infoItems isEqual:items]) _infoItems = [items copy];
}

- (void)reload {
  [self rebuildInfo];
  [self rebuildOrder];
  if (_changed) _changed();
  [self notify];
}

- (void)selectList:(NSUInteger)index {
  if (index == _library->index()) return;
  [self persisted:_library->select(index)];
  [self reload];
}

- (BOOL)createList:(NSString *)name {
  BOOL ok = [self persisted:_library->create(name.UTF8String)];
  [self reload];
  return ok;
}

- (void)renameList:(NSUInteger)index to:(NSString *)name {
  [self persisted:_library->rename(index, name.UTF8String)];
  if (_changed) _changed();
}

- (BOOL)sortListsByName:(BOOL)ascending {
  BOOL ok = _library->sortByName(ascending);
  if (ok) {
    [self persisted:YES];
    [self reload];
  }
  return ok;
}

- (BOOL)importPlaylist:(NSURL *)file {
  BOOL ignore = [[_settings valuesInSection:@"PlayList"][@"IgnoreBadFiles"] boolValue];
  auto rows = playlist::readM3U(file, ignore);
  if (!rows) return NO;
  NSString *name = file.lastPathComponent.stringByDeletingPathExtension;
  size_t count = rows->size();
  if (![self persisted:_library->create(name.UTF8String, std::move(*rows))]) return NO;
  if (_readInfoMode == 1) [self readBatch:_library->index() start:0 count:count];
  [self reload];
  return YES;
}

- (void)closeRemovedSource {
  [self cancelTransition];
  ++_session;
  _preview = -1;
  _player->close();
  [self clearLastTrack];
}

- (void)removeListAtIndex:(NSUInteger)index {
  if (!index || index >= _library->lists().size()) return;
  bool removesSource = _library->lists()[index].id == _sourceList;
  auto count = _library->lists().size();
  BOOL ok = _library->remove(index);
  // 删除文件成功后，剩余列表整理编号仍可能失败。
  if (removesSource && _library->lists().size() < count) [self closeRemovedSource];
  [self persisted:ok];
  [self reload];
}

- (BOOL)saveList:(playlist::List)list {
  // 先写入列表。只有本次确实移除了正在播放的行，才关闭对应音频。
  const bool removesSource = _sourceRow && list.id == _sourceList &&
    list.find(_sourceRow) == list.rows.size();
  BOOL ok = _library->save(_library->index(), std::move(list));
  if (ok && removesSource) [self closeRemovedSource];
  [self persisted:ok];
  [self reload];
  return ok;
}

- (void)clearLastTrack {
  _lastPath = _lastMember = @"";
  _lastSubTrack = _lastTime = 0;
  _sourceList.clear();
  _sourceRow = 0;
  _failureMessage = nil;
  _infoItems = nil;
}

- (BOOL)startList:(NSUInteger)index row:(NSUInteger)row resetOrder:(BOOL)reset {
  [self cancelTransition];
  return [self openList:index row:row resetOrder:reset resume:0];
}

- (void)playbackFailedInList:(NSUInteger)index row:(NSUInteger)row resetOrder:(BOOL)reset {
  const auto &list = _library->lists()[index];
  const auto &track = list.rows[row];
  _player->close();
  [self clearLastTrack];
  _failureMessage = [NSString stringWithFormat:@"无法播放「%@」", @(track.label().c_str())];
  _infoItems = @[_failureMessage];
  [self persisted:_library->mark(index, track.id)];
  if (reset) [self rebuildOrder];
  // 单曲模式不自动重试，同一轮失败不能在循环列表间无限往复。
  if (!_stopWhenFail && _mode >= 2) {
    _failed.emplace(list.id, track.id);
    [self waitSeconds:3 action:^(Playback *host) {
      [host advanceAfterFailure:YES];
      if (!host->_transition) host->_failed.clear();
      [host notify];
    }];
  }
  if (_changed) _changed();
  [self notify];
}

- (BOOL)openList:(NSUInteger)index row:(NSUInteger)row resetOrder:(BOOL)reset resume:(double)seconds {
  if (index >= _library->lists().size()) return NO;
  const auto &list = _library->lists()[index];
  if (row >= list.rows.size()) return NO;
  const auto &track = list.rows[row];
  ++_outputRevision;
  if (![self applyOutput:self.selectedOutput reopen:NO]) return NO;
  ++_session;
  _preview = -1;
  if (!_player->open(track, seconds)) {
    if (_player->outputFailed() || (!_silent && !self.selectedOutput.deviceID)) {
      [self stopForUnavailableOutput];
      return NO;
    }
    [self playbackFailedInList:index row:row resetOrder:reset];
    return NO;
  }
  _failed.clear();
  _failureMessage = nil;
  _lastPath = @(track.path.c_str());
  _lastMember = @(track.member.c_str());
  _lastSubTrack = track.subTrack;
  ++_trackRevision;
  _sourceRow = track.id;
  _sourceList = list.id;
  [self persisted:_library->mark(index, track.id)];
  [self readBatch:index start:row count:1];
  _infoItems = nil;
  [self rebuildInfo];
  if (reset) [self rebuildOrder];
  if (_changed) _changed();
  if (_locateAfterOpen && _currentChanged) _currentChanged();
  [self notify];
  return YES;
}

- (BOOL)playRow:(NSUInteger)row {
  const auto &list = _library->active();
  const bool sameItem = row < list.rows.size() && list.current &&
    list.rows[row].id == list.current && _sourceList == list.id &&
    _sourceRow == list.current && _player->state() != State::stopped;
  return [self startList:_library->index() row:row resetOrder:!sameItem];
}

- (BOOL)openFiles:(NSArray<NSURL *> *)files {
  return [self importFiles:files list:_library->index() at:0 replace:YES];
}

// 标签回到主线程时，用户可能已排序、删行、改标签或切换列表。
- (void)readBatch:(NSUInteger)index start:(size_t)start count:(size_t)count {
  if (!count) return;
  const auto &list = _library->lists()[index];
  auto listID = list.id;
  auto initial = std::make_shared<std::vector<playlist::Track>>();
  for (size_t i = start; i < start + count && i < list.rows.size(); ++i) {
    const auto &row = list.rows[i];
    if (!row.subTrack && row.member.empty() && _pendingTags.emplace(listID, row.id).second)
      initial->push_back(row);
  }
  if (initial->empty()) return;
  auto fields = _fields;
  NSUInteger revision = _formatRevision;
  __weak Playback *weakSelf = self;
  dispatch_async(_tags, ^{
    using Result = std::pair<size_t, playlist::Track>;
    auto changes = std::make_shared<std::unordered_map<playlist::Id, Result>>();
    for (size_t i = 0; i < initial->size(); ++i) {
      auto track = (*initial)[i];
      if (playlist::refreshTags(track, fields))
        changes->emplace(track.id, Result{i, std::move(track)});
    }
    dispatch_async(dispatch_get_main_queue(), ^{
      Playback *host = weakSelf;
      if (!host || revision != host->_formatRevision) return;
      for (const auto &row : *initial) host->_pendingTags.erase({listID, row.id});
      if (changes->empty()) return;
      const auto &lists = host->_library->lists();
      auto it = std::find_if(lists.begin(), lists.end(), [&](const auto &l) { return l.id == listID; });
      if (it == lists.end()) return;
      auto updated = *it;
      bool changed = false;
      for (auto &row : updated.rows) {
        auto result = changes->find(row.id);
        if (result == changes->end() || row != (*initial)[result->second.first]) continue;
        row = std::move(result->second.second);
        changed = true;
      }
      if (!changed) return;
      if (!host->_library->save(it - lists.begin(), std::move(updated))) {
        [host error:@"无法保存播放列表中的文件信息。"];
        return;
      }
      [host rebuildInfo];
      if (host.refresh) host.refresh();
      if (host.refreshStatus) host.refreshStatus();
      if (host.changed) host.changed();
    });
  });
}

- (void)refreshVisibleRows:(NSRange)range {
  if (_readInfoMode == 2) return;
  size_t count = _library->active().rows.size();
  if (range.location < count)
    [self readBatch:_library->index() start:range.location count:MIN(range.length, count - range.location)];
}

- (BOOL)importFiles:(NSArray<NSURL *> *)files list:(NSUInteger)index
                 at:(NSUInteger)row replace:(BOOL)replace {
  std::vector<playlist::fs::path> paths;
  NSString *newName = @"新建列表";
  for (NSURL *file in files) {
    if (!file.isFileURL || !file.path.isAbsolutePath) return NO;
    paths.emplace_back(file.fileSystemRepresentation);
    BOOL directory = NO;
    if ([NSFileManager.defaultManager fileExistsAtPath:file.path isDirectory:&directory] && directory)
      newName = file.lastPathComponent;
  }
  auto rows = playlist::collect(paths, _settings.recursive, true);
  if (rows.empty()) return NO;
  if (index == NSNotFound) {
    size_t count = rows.size();
    BOOL ok = [self persisted:_library->create(newName.UTF8String, std::move(rows))];
    if (ok && _readInfoMode == 1) [self readBatch:_library->index() start:0 count:count];
    [self reload];
    return ok;
  }
  if (index >= _library->lists().size()) return NO;
  auto list = _library->lists()[index];
  // 外部拖放只负责添加文件。Sonic 的拖放路径不会因为播放器处于停止状态
  // 就自动播放第一首，只有「打开文件」这种明确的替换操作才会起播。
  bool play = replace;
  if (replace) {
    list.rows.clear();
    list.current = 0;
  }
  auto at = std::min<size_t>(row, list.rows.size());
  auto count = rows.size();
  list.insert(at, std::move(rows));
  if (!_library->save(index, std::move(list))) return [self persisted:NO];
  if (_readInfoMode == 1) [self readBatch:index start:at count:count];
  if (replace) {
    _player->stop();
    [self cancelTransition];
    [self clearLastTrack];
  }
  [self reload];
  if (index == _library->index() && _selected) _selected(NSMakeRange(at, replace ? 1 : count));
  if (play && [self startList:index row:at resetOrder:YES]) return YES;
  [self persisted:YES];
  return !play;
}

- (void)chooseFiles:(NSString *)command {
  BOOL folders = [command isEqual:@"folder"];
  NSOpenPanel *picker = [NSOpenPanel openPanel];
  picker.allowsMultipleSelection = !folders;
  picker.canChooseDirectories = folders;
  picker.canChooseFiles = !folders;
  picker.message = folders ? @"选择要添加到播放列表的文件夹" : @"选择一个或多个本地音频文件";
  NSString *last = [_settings history:folders ? @"Folder" : @"SoundPath"];
  if (last.isAbsolutePath) {
    NSURL *url = [NSURL fileURLWithPath:last];
    picker.directoryURL = url.hasDirectoryPath ? url : url.URLByDeletingLastPathComponent;
  }
  NSButton *check = [NSButton checkboxWithTitle:@"包括子目录" target:nil action:nil];
  if (folders) {
    check.state = _settings.recursive;
    [check sizeToFit];
    picker.accessoryView = check;
    picker.accessoryViewDisclosed = YES;
  }
  if ([picker runModal] != NSModalResponseOK) return;
  NSURL *first = picker.URLs.firstObject;
  NSString *path = picker.URLs.count > 1 ? first.URLByDeletingLastPathComponent.path : first.path;
  [_settings saveHistory:path folder:folders recursive:check.state == NSControlStateValueOn];
  BOOL replace = [command isEqual:@"open"];
  [self importFiles:picker.URLs list:_library->index() at:replace ? 0 : NSNotFound replace:replace];
}

- (const playlist::Track *)currentTrack {
  if (!_library || !_sourceRow) return nullptr;
  for (const auto &list : _library->lists()) {
    if (list.id != _sourceList) continue;
    size_t row = list.find(_sourceRow);
    return row < list.rows.size() ? &list.rows[row] : nullptr;
  }
  return nullptr;
}

- (BOOL)canPerform:(NSString *)command {
  if ([@[@"open", @"add", @"folder"] containsObject:command]) return YES;
  if (!_library) return NO;
  if ([command isEqual:@"closeFile"]) return _sourceRow != 0;
  if ([command isEqual:@"back5"] || [command isEqual:@"forward5"])
    return _player->state() != State::stopped && _player->duration() > 0;
  const auto &list = _library->active();
  auto count = list.rows.size();
  if ([command isEqual:@"play"]) return (count || _player->state() == State::paused) && _player->state() != State::playing;
  if ([command isEqual:@"pause"]) return _player->state() == State::playing;
  if ([command isEqual:@"stop"] && _transition) return YES;
  if ([command isEqual:@"stop"] || [command isEqual:@"progress"]) return _player->state() != State::stopped;
  if (count && ([command isEqual:@"prev"] || [command isEqual:@"next"])) {
    if (_mode == 1 || _mode == 3 || _mode == 4) return YES;
    auto pos = list.find(list.current);
    return [command isEqual:@"next"] ? !list.current || pos + 1 < count : list.current && pos > 0;
  }
  return NO;
}

- (void)perform:(NSString *)command {
  if ([command isEqual:@"toggle"]) command = _player->state() == State::playing ? @"pause" : @"play";
  if (![self canPerform:command]) return;
  if ([@[@"open", @"add", @"folder"] containsObject:command]) {
    [self chooseFiles:command];
    return;
  }
  [self cancelTransition];
  ++_session;
  _preview = -1;
  const auto &list = _library->active();
  if ([command isEqual:@"closeFile"]) {
    _player->close();
    bool cleared = !self.currentTrack || _library->mark(_library->playing(), 0);
    [self clearLastTrack];
    [self persisted:cleared];
  } else if ([command isEqual:@"back5"] || [command isEqual:@"forward5"]) {
    double target = _player->position() + ([command isEqual:@"back5"] ? -5 : 5);
    if (target > 0 && !_player->seek(target)) [self error:@"无法跳转到指定位置。"];
  } else if ([command isEqual:@"play"]) {
    if (_player->state() == State::stopped) {
      [self playRow:list.current ? list.find(list.current) : 0];
      return;
    }
    if (_player->outputFailed() || !_player->play()) {
      [self stopForUnavailableOutput];
      return;
    }
  } else if ([command isEqual:@"pause"]) {
    if (_player->outputFailed() || !_player->pause()) {
      [self stopForUnavailableOutput];
      return;
    }
  } else if ([command isEqual:@"stop"]) {
    _player->stop();
    if (_failureMessage) [self clearLastTrack];
  } else if ([command isEqual:@"prev"] || [command isEqual:@"next"]) {
    int step = [command isEqual:@"next"] ? 1 : -1;
    NSUInteger cursor = step > 0 ? [self followRow] : NSNotFound;
    if (cursor != NSNotFound) {
      _locateAfterOpen = YES;
      [self playRow:cursor];
      _locateAfterOpen = NO;
      return;
    }
    auto count = list.rows.size();
    auto pos = list.current ? list.find(list.current) : (step > 0 ? count - 1 : 0);
    auto next = _mode == 4 ? _shuffle.move(step) : (pos + count + step) % count;
    _locateAfterOpen = YES;
    [self startList:_library->index() row:next resetOrder:NO];
    _locateAfterOpen = NO;
    return;
  }
  if (_changed) _changed();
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
  double duration = _sourceRow ? _player->duration() : 0;
  double position = _preview < 0 ? _player->position() : _preview;
  [panel setControl:@"progress" value:duration ? lround(position * 10000. / duration) : 0];
  NSInteger seconds = _elapsed ? position : MAX(0., duration - position);
  NSString *clock = [NSString stringWithFormat:@"%@%02ld:%02ld", _elapsed ? @"" : @"-",
                     seconds / 60, seconds % 60];
  [panel setText:clock forControl:@"led"];
  [panel setInfoItems:_infoItems option:_titleSlideOption];
  if (!_sourceRow) {
    for (NSString *field in @[@"status", @"stereo"]) [panel setText:@"" forControl:field];
    return;
  }
  [panel setText:playing ? @"播放" : _player->state() == State::paused ? @"暂停" : @"停止"
      forControl:@"status"];
  [panel setText:_muted ? @"静音" : @(playlist::channelLabel(_player->channels()).c_str())
      forControl:@"stereo"];
}
@end
