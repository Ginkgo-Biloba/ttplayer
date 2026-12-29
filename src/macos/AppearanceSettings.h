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
- (void)saveSkin:(NSString *)name playerValues:(NSDictionary *)values;
@property(nonatomic, readonly, copy) NSString *warning;
- (void)saveMode:(PlayerAppearance)mode;
- (instancetype)initWithFile:(NSURL *)file;
- (NSString *)playerString:(NSString *)field;
- (BOOL)savePlayerValues:(NSDictionary<NSString *, id> *)values;
- (NSInteger)playerValue:(NSString *)field fallback:(NSInteger)fallback;
- (void)savePlayerValue:(NSInteger)value field:(NSString *)field;
- (NSDictionary<NSString *, NSString *> *)valuesInSection:(NSString *)section;
- (BOOL)saveValues:(NSDictionary *)values inSection:(NSString *)section;
- (NSString *)history:(NSString *)field;
@property(nonatomic, readonly) NSInteger snapOption, titleSlideOption;
@property(nonatomic, readonly) BOOL trayIcon;
- (BOOL)recursive;
- (void)saveHistory:(NSString *)path folder:(BOOL)folder recursive:(BOOL)recursive;
@end
