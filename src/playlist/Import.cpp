#include "Playlist.hpp"
#include <CoreFoundation/CoreFoundation.h>
#include <fileref.h>
#include <tag.h>
#include <miniz.h>
#include <algorithm>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <set>

namespace playlist {
namespace {
std::string extension(const fs::path &file) {
  auto s = file.extension().string();
  for (char &c : s) c = std::tolower(static_cast<unsigned char>(c));
  return s;
}

bool audioFile(const fs::path &path) {
  static const std::set<std::string> types = {".mp3", ".mp2", ".mp1", ".ogg", ".wav",
    ".aif", ".aiff", ".m4a", ".mp4", ".aac", ".alac", ".flac", ".ape", ".opus", ".wv", ".caf"};
  return types.contains(extension(path));
}

void metadata(Track &t) {
  TagLib::FileRef file(t.path.c_str());
  if (file.isNull()) return;
  if (auto tag = file.tag()) {
    t.title = tag->title().to8Bit(true);
    t.artist = tag->artist().to8Bit(true);
    t.album = tag->album().to8Bit(true);
  }
  if (auto props = file.audioProperties()) t.duration = props->lengthInMilliseconds();
}

std::string text(std::string s) {
  if (s.starts_with("\xef\xbb\xbf")) return s.substr(3);
  auto data = reinterpret_cast<const UInt8 *>(s.data());
  CFStringRef str = CFStringCreateWithBytes(nullptr, data, s.size(), kCFStringEncodingUTF8, false);
  if (str) {
    CFRelease(str);
    return s;
  }
  str = CFStringCreateWithBytes(nullptr, data, s.size(), kCFStringEncodingGB_18030_2000, false);
  if (!str) return {};
  std::vector<char> buf(4 * CFStringGetLength(str) + 1);
  bool ok = CFStringGetCString(str, buf.data(), buf.size(), kCFStringEncodingUTF8);
  CFRelease(str);
  return ok ? std::string(buf.data()) : std::string{};
}

struct Cue {
  Track row;
  fs::path file;
  int64_t start{}, end{};
};

std::vector<Cue> cue(const fs::path &path) {
  std::error_code ec;
  if (fs::file_size(path, ec) > 4 * 1024 * 1024 || ec) return {};
  std::ifstream input(path);
  std::string data((std::istreambuf_iterator<char>(input)), {});
  std::istringstream lines(text(data));
  std::vector<Cue> result;
  fs::path source;
  std::string line, artist, title, album, performer;
  int number = 0;
  std::set<int> ids;
  while (std::getline(lines, line)) {
    std::istringstream in(line);
    std::string word, arg;
    in >> word;
    for (auto &c : word) c = std::toupper(static_cast<unsigned char>(c));
    if (word == "FILE") {
      in >> std::quoted(arg, '"', '\0');
      std::replace(arg.begin(), arg.end(), '\\', '/');
      fs::path ref(arg);
      source = (path.parent_path() / ref).lexically_normal();
      number = 0;
    } else if (word == "TRACK") {
      in >> number >> arg;
      if (arg != "AUDIO" && arg != "audio") number = 0;
      title.clear();
      performer.clear();
    } else if (word == "TITLE" || word == "PERFORMER") {
      in >> std::quoted(arg);
      if (word == "TITLE") (number ? title : album) = arg;
      else (number ? performer : artist) = arg;
    } else if (word == "INDEX" && number > 0 && audioFile(source)) {
      int index, m, s, f;
      char a, b;
      if (!(in >> index >> m >> a >> s >> b >> f) || index != 1 || a != ':' || b != ':' ||
          m < 0 || s < 0 || s >= 60 || f < 0 || f >= 75 || !ids.insert(number).second) continue;
      Cue entry;
      entry.file = source;
      entry.start = (60LL * m + s) * 75 + f;
      entry.row.path = path;
      entry.row.subTrack = number;
      entry.row.title = title.empty() ? "音轨 " + std::to_string(number) : title;
      entry.row.artist = performer.empty() ? artist : performer;
      entry.row.album = album;
      if (!result.empty() && result.back().file == source) {
        auto &prev = result.back();
        if (entry.start <= prev.start) return {};
        prev.end = entry.start;
        prev.row.duration = (prev.end - prev.start) * 1000 / 75;
      }
      result.push_back(std::move(entry));
    }
  }
  return result;
}

struct Archive {
  mz_zip_archive zip{};
  ~Archive() { mz_zip_reader_end(&zip); }
  template<class F> void each(const fs::path &file, F callback) {
    if (!mz_zip_reader_init_file(&zip, file.c_str(), 0)) return;
    for (unsigned i = 0; i < mz_zip_reader_get_num_files(&zip); ++i) {
      mz_zip_archive_file_stat stat{};
      if (!mz_zip_reader_file_stat(&zip, i, &stat) || stat.m_is_directory || stat.m_is_encrypted ||
          !stat.m_uncomp_size || stat.m_uncomp_size > 512ULL * 1024 * 1024) continue;
      auto member = text(stat.m_filename);
      if (audioFile(member) && callback(member, stat)) break;
    }
  }
};

void append(std::vector<Track> &rows, const fs::path &path, bool recursive, bool direct) {
  std::error_code ec;
  if (!path.is_absolute() || fs::is_symlink(path, ec)) return;
  if (fs::is_directory(path, ec)) {
    if (!direct && !recursive) return;
    fs::directory_iterator it(path, fs::directory_options::skip_permission_denied, ec), end;
    for (; !ec && it != end; it.increment(ec)) append(rows, it->path(), recursive, false);
    return;
  }
  if (!fs::is_regular_file(path, ec)) {
    if (direct && !fs::exists(path, ec)) {
      Track t;
      t.path = path;
      rows.push_back(std::move(t));
    }
    return;
  }
  if (extension(path) == ".cue") {
    for (auto &entry : cue(path)) {
      if (!entry.end && fs::is_regular_file(entry.file, ec)) {
        Track source;
        source.path = entry.file;
        metadata(source);
        entry.row.duration = std::max<int64_t>(0, source.duration - entry.start * 1000 / 75);
      }
      rows.push_back(std::move(entry.row));
    }
  } else if (extension(path) == ".zip") {
    Archive archive;
    archive.each(path, [&](const std::string &member, const auto &) {
      Track t;
      t.path = path;
      t.member = member;
      rows.push_back(std::move(t));
      return false;
    });
  } else if (direct || audioFile(path)) {
    Track t;
    t.path = path;
    rows.push_back(std::move(t));
  }
}
}

void readTags(Track &t) {
  if (!t.subTrack && t.member.empty()) {
    std::error_code ec;
    if (fs::is_regular_file(t.path, ec)) metadata(t);
  }
}

std::vector<Track> collect(const std::vector<fs::path> &paths, bool recursive, bool deferLarge) {
  std::vector<Track> rows;
  for (const auto &path : paths) append(rows, path, recursive, true);
  if (!deferLarge || rows.size() <= 5)
    for (auto &track : rows) readTags(track);
  return rows;
}

Source resolve(const Track &t) {
  Source s;
  if (t.subTrack) {
    for (const auto &entry : cue(t.path)) {
      if (entry.row.subTrack != t.subTrack) continue;
      s.file = entry.file;
      s.start = entry.start / 75.;
      s.end = entry.end / 75.;
      break;
    }
  } else if (!t.member.empty()) {
    Archive archive;
    archive.each(t.path, [&](const std::string &member, const auto &stat) {
      if (member != t.member) return false;
      s.bytes.resize(stat.m_uncomp_size);
      if (!mz_zip_reader_extract_to_mem(&archive.zip, stat.m_file_index, s.bytes.data(), s.bytes.size(), 0))
        s.bytes.clear();
      return true;
    });
  } else s.file = t.path;
  return s;
}

bool updateTags(Track &t) {
  if (t.subTrack || !t.member.empty() || !audioFile(t.path)) return false;
  TagLib::FileRef file(t.path.c_str(), false);
  if (file.isNull() || !file.tag()) return false;
  file.tag()->setTitle(TagLib::String(t.title, TagLib::String::UTF8));
  file.tag()->setArtist(TagLib::String(t.artist, TagLib::String::UTF8));
  file.tag()->setAlbum(TagLib::String(t.album, TagLib::String::UTF8));
  return file.save();
}
}
