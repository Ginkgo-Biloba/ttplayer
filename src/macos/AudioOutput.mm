#import "AudioOutput.h"
#include <bass.h>
#include <cmath>

@implementation AudioOutput
+ (NSArray<AudioOutput *> *)available {
  NSMutableArray *outputs = [NSMutableArray array];
  const AudioObjectPropertyAddress translate = {
    kAudioHardwarePropertyTranslateUIDToDevice, kAudioObjectPropertyScopeGlobal,
    kAudioObjectPropertyElementMain
  };
  const AudioObjectPropertyAddress alive = {
    kAudioDevicePropertyDeviceIsAlive, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain
  };
  for (int index = 1;; ++index) {
    BASS_DEVICEINFO info{};
    if (!BASS_GetDeviceInfo(index, &info)) break;
    // 跳过 BASS 的虚拟 Default。系统默认输出也显式绑定当次解析出的物理设备。
    if (!(info.flags & BASS_DEVICE_ENABLED) || !info.driver || !*info.driver) continue;
    NSString *uid = [NSString stringWithUTF8String:info.driver];
    if (!uid) continue;
    CFStringRef key = (__bridge CFStringRef)uid;
    AudioDeviceID device = kAudioObjectUnknown;
    UInt32 size = sizeof(device);
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &translate, sizeof(key), &key,
                                   &size, &device) != noErr || !device) continue;
    UInt32 online = 0;
    size = sizeof(online);
    if (AudioObjectGetPropertyData(device, &alive, 0, nullptr, &size, &online) != noErr || !online)
      continue;
    AudioOutput *item = [AudioOutput new];
    item.uid = uid;
    item.name = info.name ? [NSString stringWithUTF8String:info.name] : nil;
    if (!item.name.length) item.name = uid;
    item.deviceID = device;
    item.bassIndex = index;
    [outputs addObject:item];
  }
  return outputs;
}

- (BOOL)selectable {
  return _followSystem || _deviceID != kAudioObjectUnknown;
}

- (NSString *)selectionUID {
  return _followSystem ? @"" : _uid;
}

- (int)sampleRate {
  Float64 rate = 0;
  UInt32 size = sizeof(rate);
  const AudioObjectPropertyAddress address = {
    kAudioDevicePropertyNominalSampleRate, kAudioObjectPropertyScopeGlobal,
    kAudioObjectPropertyElementMain
  };
  if (!_deviceID || AudioObjectGetPropertyData(_deviceID, &address, 0, nullptr, &size, &rate) != noErr ||
      !std::isfinite(rate) || rate < 1000 || rate > 768000) return 0;
  return static_cast<int>(std::lround(rate));
}
@end
