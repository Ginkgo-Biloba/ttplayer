#pragma once

#import <Foundation/Foundation.h>

typedef NS_ENUM(NSInteger, PlayerAppearance) {
  PlayerAppearanceSystem,
  PlayerAppearanceLight,
  PlayerAppearanceDark
};

@interface AppearanceSettings : NSObject
- (instancetype)initWithDirectory:(NSURL *)directory;
@property(nonatomic, readonly) PlayerAppearance mode;
@property(nonatomic, readonly, copy) NSString *skin;
- (void)saveSkin:(NSString *)name;
@property(nonatomic, readonly, copy) NSString *warning;
- (void)saveMode:(PlayerAppearance)mode;
@end
