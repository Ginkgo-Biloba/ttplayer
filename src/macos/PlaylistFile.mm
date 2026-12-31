#import "PlaylistFile.h"
#include <cmath>
#include <utility>

namespace playlist {
namespace {
NSString *localPath(NSString *line, NSURL *file) {
  if ([line.lowercaseString hasPrefix:@"file:"]) {
    NSURL *url = [NSURL URLWithString:line];
    if (!url.isFileURL || (url.host.length && ![url.host.lowercaseString isEqual:@"localhost"])) return nil;
    return url.path;
  }
  if ([line hasPrefix:@"/"]) return line;
  if ([line containsString:@"://"] || [line hasPrefix:@"\\\\"] ||
      (line.length > 1 && [line characterAtIndex:1] == ':')) return nil;
  // 外部 M3U 可能来自其他播放器，入库前按列表所在目录转成绝对路径。
  line = [line stringByReplacingOccurrencesOfString:@"\\" withString:@"/"];
  return [file.URLByDeletingLastPathComponent.path stringByAppendingPathComponent:line];
}
}

std::optional<std::vector<Track>> readM3U(NSURL *file, bool ignoreMissing) {
  if (!file.isFileURL) return std::nullopt;
  NSData *data = [NSData dataWithContentsOfURL:file];
  if (!data.length) return std::nullopt;
  NSString *text = [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];
  if (!text && [file.pathExtension.lowercaseString isEqual:@"m3u"]) {
    auto encoding = CFStringConvertEncodingToNSStringEncoding(kCFStringEncodingGB_18030_2000);
    text = [[NSString alloc] initWithData:data encoding:encoding];
  }
  if (!text || [text containsString:@"\0"]) return std::nullopt;
  if ([text hasPrefix:@"\uFEFF"]) text = [text substringFromIndex:1];
  std::vector<Track> rows;
  Track pending;
  bool header = false, hasEntries = false;
  for (NSString *raw in [text componentsSeparatedByCharactersInSet:NSCharacterSet.newlineCharacterSet]) {
    NSString *line = [raw stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
    if (!line.length) continue;
    if ([line isEqual:@"#EXTM3U"]) header = true;
    if ([line hasPrefix:@"#EXT-X-"]) return std::nullopt;
    if ([line hasPrefix:@"#EXTINF:"]) {
      pending = {};
      NSRange comma = [line rangeOfString:@","];
      if (comma.location != NSNotFound) {
        double seconds = [[line substringFromIndex:8] doubleValue];
        if (seconds > 0 && seconds < INT32_MAX) pending.duration = llround(seconds * 1000);
        pending.title = [line substringFromIndex:NSMaxRange(comma)].UTF8String;
      }
    } else if ([line hasPrefix:@"#TTPLAYER-SUBTRACK:"]) {
      NSInteger number = [line substringFromIndex:@"#TTPLAYER-SUBTRACK:".length].integerValue;
      if (number > 0 && number <= INT32_MAX) pending.subTrack = int(number);
    } else if ([line hasPrefix:@"#TTPLAYER-MEMBER:"]) {
      NSString *member = [line substringFromIndex:@"#TTPLAYER-MEMBER:".length].stringByRemovingPercentEncoding;
      if (member.length && ![member containsString:@"\0"]) pending.member = member.UTF8String;
    }
    if ([line hasPrefix:@"#"]) continue;
    hasEntries = true;
    Track row = std::exchange(pending, Track{});
    NSString *path = localPath(line, file);
    if (![path hasPrefix:@"/"]) continue;
    row.path = fs::path(path.fileSystemRepresentation).lexically_normal();
    if (![path.pathExtension.lowercaseString isEqual:@"cue"]) row.subTrack = 0;
    if (![path.pathExtension.lowercaseString isEqual:@"zip"]) row.member.clear();
    if (ignoreMissing) {
      std::error_code ec;
      auto status = fs::status(row.path, ec);
      if (status.type() == fs::file_type::not_found || (!ec && !fs::is_regular_file(status))) continue;
    }
    rows.push_back(std::move(row));
  }
  if (rows.empty() && (!header || hasEntries)) return std::nullopt;
  return rows;
}

bool writeM3U8(NSURL *file, const List &list) {
  if (!file.isFileURL || ![file.pathExtension.lowercaseString isEqual:@"m3u8"]) return false;
  std::string text = "\xef\xbb\xbf#EXTM3U\n";
  for (const auto &row : list.rows) {
    const auto &path = row.path.native();
    if (!row.path.is_absolute() || path.find_first_of("\r\n") != path.npos) return false;
    auto title = row.label();
    for (char &c : title) if (c == '\r' || c == '\n') c = ' ';
    text += "#EXTINF:" + std::to_string(row.duration / 1000) + "," + title + "\n";
    // 标准 M3U 只有外层路径。附加注释使本播放器能恢复 CUE 音轨和 ZIP 成员。
    if (row.subTrack) text += "#TTPLAYER-SUBTRACK:" + std::to_string(row.subTrack) + "\n";
    if (!row.member.empty()) {
      NSString *member = [@(row.member.c_str()) stringByAddingPercentEncodingWithAllowedCharacters:
        NSCharacterSet.URLPathAllowedCharacterSet];
      if (!member) return false;
      text += "#TTPLAYER-MEMBER:";
      text += member.UTF8String;
      text += "\n";
    }
    text += path + "\n";
  }
  NSData *data = [NSData dataWithBytes:text.data() length:text.size()];
  return [data writeToURL:file options:NSDataWritingAtomic error:nil];
}
}
