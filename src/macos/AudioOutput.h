#pragma once
#import <Foundation/Foundation.h>
#import <CoreAudio/CoreAudio.h>

// 一次枚举的快照。只有 UID 可跨进程保存。
@interface AudioOutput : NSObject
@property(nonatomic, copy) NSString *uid, *name;
@property(nonatomic) BOOL followSystem, selected;
@property(nonatomic, readonly) BOOL selectable;
@property(nonatomic, readonly) NSString *selectionUID;
@property(nonatomic) AudioDeviceID deviceID;
@property(nonatomic) int bassIndex;
@property(nonatomic, readonly) int sampleRate;
+ (NSArray<AudioOutput *> *)available;
@end
