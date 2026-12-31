#include "Lyrics.hpp"
#include "Playlist.hpp"
#include <CoreFoundation/CoreFoundation.h>
#include <fileref.h>
#include <tbytevectorstream.h>
#include <tpropertymap.h>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <optional>
#include <set>
#include <strings.h>

namespace lyrics {
namespace {
using View = std::string_view;

bool number(View s, int &out) {
  if (s.empty()) return false;
  auto [p, ec] = std::from_chars(s.data(), s.data()+s.size(), out);
  return ec == std::errc{} && p == s.data()+s.size();
}

std::optional<int64_t> timestamp(View tag) {
  auto colon = tag.find(':');
  if (colon == View::npos) return {};
  int minutes, seconds, ms = 0;
  if (!number(tag.substr(0,colon),minutes) || minutes < 0) return {};
  tag.remove_prefix(colon+1);
  auto dot = tag.find_first_of(".:");
  if (!number(tag.substr(0,dot),seconds) || seconds < 0 || seconds >= 60) return {};
  if (dot != View::npos) {
    View fraction = tag.substr(dot+1);
    if (fraction.size() > 3 || !number(fraction,ms) || ms < 0) return {};
    if (fraction.size() == 1) ms *= 100;
    if (fraction.size() == 2) ms *= 10;
  }
  return minutes*60000LL + seconds*1000 + ms;
}

std::string decode(std::string bytes) {
  if (bytes.starts_with("\xef\xbb\xbf")) bytes.erase(0,3);
  auto data = reinterpret_cast<const UInt8 *>(bytes.data());
  bool utf16 = bytes.starts_with("\xff\xfe") || bytes.starts_with("\xfe\xff");
  CFStringRef text = CFStringCreateWithBytes(nullptr,data,bytes.size(),
    utf16 ? kCFStringEncodingUTF16 : kCFStringEncodingUTF8,true);
  if (text && !utf16) {
    CFRelease(text);
    return bytes;
  }
  if (!text) text = CFStringCreateWithBytes(nullptr,data,bytes.size(),kCFStringEncodingGB_18030_2000,false);
  if (!text) return {};
  std::string result(4*CFStringGetLength(text)+1,0);
  bool ok = CFStringGetCString(text,result.data(),result.size(),kCFStringEncodingUTF8);
  CFRelease(text);
  if (!ok) return {};
  result.resize(std::char_traits<char>::length(result.c_str()));
  return result;
}

Timeline embedded(const TagLib::FileRef &file) {
  if (!file.file()) return {};
  auto tags = file.file()->properties();
  for (const auto &text : tags["LYRICS"]) {
    auto result = parse(text.to8Bit(true));
    if (!result.lines.empty()) return result;
  }
  return {};
}
}

Timeline parse(View text) {
  Timeline out;
  if (text.starts_with("\xef\xbb\xbf")) text.remove_prefix(3);
  // 限制多时间戳展开量，避免异常文件占用过多内存。
  size_t budget = 8 * 1024 * 1024;
  while (!text.empty()) {
    auto nl = text.find_first_of("\r\n");
    View row = text.substr(0,nl);
    text.remove_prefix(nl == View::npos ? text.size() : nl+1);
    while (!row.empty() && (row.front() == ' ' || row.front() == '\t')) row.remove_prefix(1);
    std::vector<Line> stamps;
    while (row.starts_with("[")) {
      auto close = row.find(']');
      if (close == View::npos) break;
      auto tag = row.substr(1,close-1);
      auto comma = tag.find(',');
      auto start = timestamp(tag.substr(0,comma));
      if (start) {
        auto end = comma == View::npos ? 0 : timestamp(tag.substr(comma+1)).value_or(0);
        stamps.push_back({*start,end > *start ? end : 0,{}});
        if (stamps.size() > 65536) return {};
      } else if (tag.size() >= 7 && !strncasecmp(tag.data(),"offset:",7)) {
        auto value = tag.substr(7);
        while (value.starts_with(" ")) value.remove_prefix(1);
        if (value.starts_with("+")) value.remove_prefix(1);
        int offset;
        if (number(value,offset)) out.offset = offset;
      } else if (!stamps.empty()) break;
      row.remove_prefix(close+1);
    }
    for (auto &line : stamps) {
      if (row.size() > budget || out.lines.size() >= 65536) return {};
      budget -= row.size();
      line.text = row;
      out.lines.push_back(std::move(line));
    }
  }
  if (std::none_of(out.lines.begin(),out.lines.end(),[](const Line &line) {
    return line.text.find_first_not_of(" \t") != std::string::npos;
  })) return {};
  std::stable_sort(out.lines.begin(),out.lines.end(),[](const Line &a,const Line &b){
    return a.start < b.start;
  });
  return out;
}

int64_t Timeline::end(int i, int64_t duration) const {
  const auto &line = lines[i];
  if (line.end) return line.end;
  if (i+1 < int(lines.size())) return lines[i+1].start;
  return duration+offset > line.start ? duration+offset : line.start+60000;
}

Cursor Timeline::at(int64_t position, int64_t duration) const {
  auto time = position+offset;
  auto it = std::upper_bound(lines.begin(),lines.end(),time,
    [](int64_t t, const Line &line){ return t < line.start; });
  if (it == lines.begin()) return {};
  int i = int(it-lines.begin())-1;
  auto start = lines[i].start;
  auto length = std::max<int64_t>(1,end(i,duration)-start);
  return {i,std::clamp(double(time-start)/length,0.,1.)};
}

int64_t Timeline::seek(double row, int64_t duration) const {
  if (lines.empty()) return 0;
  row = std::clamp(row,0.,double(lines.size()-1));
  int i = int(row);
  auto start = lines[i].start;
  auto time = start-offset+std::llround((row-i)*(end(i,duration)-start));
  return std::max<int64_t>(0,duration > 0 ? std::min<int64_t>(time,duration) : time);
}

Timeline load(const playlist::Track &track) {
  using namespace std::filesystem;
  std::vector<std::string> names;
  if (!track.member.empty()) names.push_back(path(track.member).stem().string());
  if (!track.subTrack) names.push_back(track.path.stem().string());
  if (!track.title.empty()) {
    if (!track.artist.empty()) names.push_back(track.artist+" - "+track.title);
    names.push_back(track.title);
  }
  std::set<std::string> tried;
  for (const auto &name : names) {
    if (name.empty() || name.find('/') != std::string::npos || name.find('\0') != std::string::npos ||
        !tried.insert(name).second) continue;
    for (auto ext : {".lrc",".txt"}) {
      auto file = track.path.parent_path()/(name+ext);
      std::error_code ec;
      auto size = file_size(file,ec);
      if (ec || !size || size > 4*1024*1024) continue;
      std::string bytes(size,0);
      if (!std::ifstream(file,std::ios::binary).read(bytes.data(),size)) continue;
      auto result = parse(decode(std::move(bytes)));
      if (!result.lines.empty()) return result;
    }
  }
  if (track.subTrack) return {};
  auto source = playlist::resolve(track);
  if (source.bytes.empty())
    return source.file.empty() ? Timeline{} : embedded(TagLib::FileRef(source.file.c_str(),false));
  TagLib::ByteVectorStream data(TagLib::ByteVector(
    reinterpret_cast<const char *>(source.bytes.data()),source.bytes.size()));
  return embedded(TagLib::FileRef(&data,false));
}
}
