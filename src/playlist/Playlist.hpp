#pragma once
#include <filesystem>
#include <string>
#include <map>
#include <set>
#include <vector>
#include <random>

namespace playlist {
namespace fs = std::filesystem;
using Id = uint64_t;
struct Track {
  Id id{};
  fs::path path;
  std::string title, artist, album, member;
  int64_t duration{};
  int subTrack{};
  int sampleRate{}, bitrate{}, channels{};
  std::string revision;
  std::map<std::string, std::string> extraTags;
  bool operator==(const Track &) const = default;
  std::string label() const;
  std::string display(const std::string &pattern, const std::string &fallback) const;
  std::string fileType() const;
};

struct List {
  std::string id, name; // id 仅标识本次会话中的列表，整理文件编号时保持不变。
  int slot{};
  std::vector<Track> rows;
  Id current{}, next{1};
  bool damaged{};
  Id caret{}; // 仅本次会话保留的文件焦点，不写入播放历史。
  size_t find(Id id) const;
  void insert(size_t at, std::vector<Track> tracks);
};

class Library {
public:
  explicit Library(const fs::path &data, int scanHint = 100, int activeSlot = 0,
                   const fs::path &lastFile = {}, int subTrack = 0, const std::string &member = {},
                   bool ignoreBadFiles = false);
  bool flush();
  const std::vector<List> &lists() const { return lists_; }
  const List &active() const { return lists_[active_]; }
  size_t index() const { return active_; }
  size_t playing() const { return playing_; }
  bool select(size_t index);
  bool mark(size_t list, Id id);
  void rememberRow(size_t row);
  bool save(size_t list, List value);
  bool create(std::string name, std::vector<Track> rows = {});
  bool rename(size_t index, std::string name);
  bool sortByName(bool ascending);
  bool remove(size_t index);
  bool locked() const { return locked_; }
  std::string warning;
private:
  fs::path root_;
  std::vector<List> lists_;
  size_t active_{}, playing_{};
  bool locked_{};
  size_t nextIdentity_{};
  int freeSlot(int start) const;
  bool writeList(const List &value);
};

class Shuffle {
public:
  void reset(size_t count, size_t anchor);
  size_t move(int step);
  bool last() const { return pos_ + 1 == current_.size(); }
private:
  std::vector<size_t> previous_, current_, next_;
  std::mt19937 rng_{std::random_device{}()};
  size_t pos_{};
  std::vector<size_t> round(bool forward);
};

struct Source {
  fs::path file;
  double start{}, end{};
  std::vector<unsigned char> bytes;
};
bool audioFile(const fs::path &path);
std::vector<Track> collect(const std::vector<fs::path> &paths, bool recursive, bool deferTags = false);
std::set<std::string> formatFields(const std::string &format);
bool refreshTags(Track &track, const std::set<std::string> &fields = {});
void readTags(Track &track);
std::string channelLabel(int channels);
std::string formatInfo(std::string type, int rate, int kbps, int channels);
Source resolve(const Track &track);
bool updateTags(Track &track);
}
