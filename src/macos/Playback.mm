#import "Playback.h"
#import "AppearanceSettings.h"
#import "SkinPanel.h"
#import <CoreAudio/CoreAudio.h>
#include "Player.hpp"
#include <algorithm>
#include <memory>
#include <unordered_map>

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
  std::unique_ptr<playlist::Library> _library;
  AppearanceSettings *_settings;
  playlist::Shuffle _shuffle;
  dispatch_queue_t _tags;
  std::string _sourceList;
  NSString *_lastPath;
  NSInteger _lastSubTrack, _lastTime;
  playlist::Id _sourceRow;
  NSUInteger _session;
  NSTimer *_timer;
  AudioObjectPropertyListenerBlock _listener;
  AudioObjectID _output;
  BOOL _muted, _silent;
  double _preview;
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
  if (_refreshStatus) _refreshStatus();
}

- (void)configure:(NSURL *)data settings:(AppearanceSettings *)settings {
  _settings = settings;
  _titleSlideOption = settings.titleSlideOption;
  _lastPath = [settings playerString:@"PlayingFileName"];
  _lastSubTrack = [settings playerValue:@"PlayingFileSubTrack" fallback:0];
  _lastTime = [settings playerValue:@"PlayingTime" fallback:0];
  _library = std::make_unique<playlist::Library>(data.fileSystemRepresentation,
    [settings playerValue:@"PlayLists" fallback:100], [settings playerValue:@"ActiveList" fallback:0],
    _lastPath.UTF8String, _lastSubTrack);
  _playFollowCursor = [settings playerValue:@"PlayFollowCursor" fallback:0] != 0;
  _autoSwitch = [settings playerValue:@"AutoSwitchList" fallback:0] != 0;
  [self rebuildOrder];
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

// 与原版一致，消费一次选中焦点。选中的正是当前曲目时继续正常切歌。
- (BOOL)followCursor {
  if (!_playFollowCursor || !_takeSelectedCursor) return NO;
  NSUInteger row = _takeSelectedCursor();
  const auto &list = _library->active();
  if (row >= list.rows.size() || list.rows[row].id == list.current) return NO;
  [self playRow:row];
  return YES;
}

- (void)tick {
  if (_player->pollEnd()) {
    _preview = -1;
    if (_mode != 0 && [self followCursor]) return;
    const auto &list = _library->active();
    auto count = list.rows.size();
    bool last = _mode == 4 ? _shuffle.last() :
      list.current && list.find(list.current) + 1 == count;
    if (_mode == 1) _player->play();
    else if (_mode >= 2 && _autoSwitch && (!count || last)) {
      size_t next = _library->index() + 1;
      if (next < _library->lists().size() || _mode != 2) {
        [self selectList:next % _library->lists().size()];
        if (!_library->active().rows.empty()) [self playRow:0];
      }
    } else if (_mode >= 2 && [self canPerform:@"next"]) {
      [self perform:@"next"];
      return;
    }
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
    @"PlayingFileName":_lastPath, @"PlayingFileSubTrack":@(_lastSubTrack), @"PlayingTime":@(_lastTime),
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
- (void)rebuildInfo {
  if (!_sourceRow) {
    _infoItems = nil;
    return;
  }
  const auto *track = self.currentTrack;
  if (!track) return;
  NSString *name = @(track->label().c_str()) ?: @(_player->title().c_str());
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

- (void)removeList {
  [self persisted:_library->remove()];
  [self reload];
}

- (BOOL)saveList:(playlist::List)list {
  BOOL ok = [self persisted:_library->save(_library->index(), std::move(list))];
  [self reload];
  return ok;
}

- (BOOL)startList:(NSUInteger)index row:(NSUInteger)row resetOrder:(BOOL)reset {
  if (index >= _library->lists().size()) return NO;
  const auto &list = _library->lists()[index];
  if (row >= list.rows.size()) return NO;
  const auto &track = list.rows[row];
  [self observeOutput];
  if (!_player->open(track)) {
    [self error:[NSString stringWithFormat:@"无法播放「%@」，请检查文件和音频输出设备。",
                 @(track.label().c_str())]];
    [self notify];
    return NO;
  }
  _lastPath = @(track.path.c_str());
  _lastSubTrack = track.subTrack;
  _sourceRow = track.id;
  _sourceList = list.id;
  ++_session;
  _preview = -1;
  [self persisted:_library->mark(index, track.id)];
  _infoItems = nil;
  [self rebuildInfo];
  if (reset) [self rebuildOrder];
  if (_changed) _changed();
  [self notify];
  return YES;
}

- (BOOL)playRow:(NSUInteger)row {
  return [self startList:_library->index() row:row resetOrder:YES];
}

- (BOOL)openFiles:(NSArray<NSURL *> *)files {
  return [self importFiles:files list:_library->index() at:0 replace:YES];
}

// 标签回到主线程时，用户可能已排序、删行、改标签或切换列表。
- (void)readBatch:(NSUInteger)index start:(size_t)start count:(size_t)count {
  if (count <= 5) return;
  const auto &list = _library->lists()[index];
  auto listID = list.id;
  auto batch = std::make_shared<std::vector<playlist::Track>>(
    list.rows.begin() + start, list.rows.begin() + start + count);
  __weak Playback *weakSelf = self;
  dispatch_async(_tags, ^{
    for (auto &track : *batch) playlist::readTags(track);
    dispatch_async(dispatch_get_main_queue(), ^{
      Playback *host = weakSelf;
      if (!host) return;
      const auto &lists = host->_library->lists();
      auto it = std::find_if(lists.begin(), lists.end(), [&](const auto &l) { return l.id == listID; });
      if (it == lists.end()) return;
      std::unordered_map<playlist::Id, const playlist::Track *> tags;
      for (const auto &track : *batch) tags.emplace(track.id, &track);
      auto updated = *it;
      bool changed = false;
      for (auto &row : updated.rows) {
        auto result = tags.find(row.id);
        if (result == tags.end() || row.path != result->second->path || row.duration ||
            !row.artist.empty() || !row.album.empty() || !row.title.empty()) continue;
        row = *result->second;
        changed = true;
      }
      if (!changed) return;
      [host persisted:host->_library->save(it - lists.begin(), std::move(updated))];
      [host rebuildInfo];
      if (host.refresh) host.refresh();
      if (host.changed) host.changed();
    });
  });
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
    if (ok) [self readBatch:_library->index() start:0 count:count];
    [self reload];
    return ok;
  }
  if (index >= _library->lists().size()) return NO;
  auto list = _library->lists()[index];
  bool play = replace || (!list.current && _player->state() == State::stopped);
  if (replace) {
    list.rows.clear();
    list.current = 0;
  }
  auto at = std::min<size_t>(row, list.rows.size());
  auto count = rows.size();
  list.insert(at, std::move(rows));
  if (!_library->save(index, std::move(list))) return [self persisted:NO];
  [self readBatch:index start:at count:count];
  if (replace) {
    _player->stop();
    _lastPath = @"";
    _lastSubTrack = _lastTime = 0;
    _sourceList.clear();
    _sourceRow = 0;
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
  ++_session;
  _preview = -1;
  const auto &list = _library->active();
  if ([command isEqual:@"closeFile"]) {
    _player->close();
    bool cleared = !self.currentTrack || _library->mark(_library->playing(), 0);
    _lastPath = @"";
    _lastSubTrack = _lastTime = 0;
    _sourceRow = 0;
    _infoItems = nil;
    _sourceList.clear();
    [self persisted:cleared];
  } else if ([command isEqual:@"back5"] || [command isEqual:@"forward5"]) {
    double target = _player->position() + ([command isEqual:@"back5"] ? -5 : 5);
    if (target > 0 && !_player->seek(target)) [self error:@"无法跳转到指定位置。"];
  } else if ([command isEqual:@"play"]) {
    if (_player->state() == State::stopped) {
      [self playRow:list.current ? list.find(list.current) : 0];
      return;
    }
    if (!_player->play()) [self error:@"无法恢复播放，请检查音频输出设备。"];
  } else if ([command isEqual:@"pause"]) {
    if (!_player->pause()) _player->stop();
  } else if ([command isEqual:@"stop"]) {
    _player->stop();
  } else if ([command isEqual:@"prev"] || [command isEqual:@"next"]) {
    int step = [command isEqual:@"next"] ? 1 : -1;
    if (step > 0 && [self followCursor]) return;
    auto count = list.rows.size();
    auto pos = list.current ? list.find(list.current) : (step > 0 ? count - 1 : 0);
    auto next = _mode == 4 ? _shuffle.move(step) : (pos + count + step) % count;
    if (![self startList:_library->index() row:next resetOrder:NO] && _mode == 4)
      _shuffle.move(-step);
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
  [panel setText:_muted ? @"静音" : _player->channels() == 1 ? @"单声道" : @"立体声"
      forControl:@"stereo"];
}
@end
