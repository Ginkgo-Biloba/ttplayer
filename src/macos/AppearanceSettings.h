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
- (instancetype)initWithFile:(NSURL *)file;
- (NSInteger)playerValue:(NSString *)field fallback:(NSInteger)fallback;
- (void)savePlayerValue:(NSInteger)value field:(NSString *)field;
- (NSString *)history:(NSString *)field;
- (BOOL)recursive;
- (void)saveHistory:(NSString *)path folder:(BOOL)folder recursive:(BOOL)recursive;
@end
