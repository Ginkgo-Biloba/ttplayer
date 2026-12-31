#include "Playlist.hpp"
#include <pugixml.hpp>
#include <algorithm>
#include <charconv>
#include <numeric>
#include <set>
#include <unistd.h>

namespace playlist {
namespace {
constexpr int maxSlots = 1000;

fs::path slotPath(const fs::path &root, int slot) {
  auto number = std::to_string(slot);
  return root / (std::string(4 - number.size(), '0') + number + ".xml");
}

bool read(const fs::path &file, pugi::xml_document &doc, std::string_view tag) {
  std::error_code ec;
  if (fs::is_symlink(file, ec) || !doc.load_file(file.c_str(), pugi::parse_full)) return false;
  auto root = doc.document_element();
  if (tag != root.name() || std::string_view(root.attribute("version").value()) != "1") return false;
  for (auto node : doc.children())
    if (node.type() == pugi::node_doctype || (node.type() == pugi::node_element && node != root)) return false;
  return true;
}

bool write(const fs::path &file, pugi::xml_document &doc) {
  std::error_code ec;
  fs::create_directories(file.parent_path(), ec);
  if (ec || fs::is_symlink(file, ec) || (access(file.c_str(), F_OK) == 0 && access(file.c_str(), W_OK))) return false;
  auto temp = file.string() + ".XXXXXX";
  int fd = mkstemp(temp.data());
  if (fd < 0) return false;
  close(fd);
  if (doc.save_file(temp.c_str(), "  ", pugi::format_default, pugi::encoding_utf8) &&
      rename(temp.c_str(), file.c_str()) == 0) return true;
  unlink(temp.c_str());
  return false;
}

bool loadList(const fs::path &path, List &list, bool ignoreBadFiles) {
  pugi::xml_document doc;
  if (!read(path, doc, "PlayList")) return false;
  auto root = doc.document_element();
  list.name = root.attribute("name").as_string("默认列表");
  list.current = root.attribute("current").as_ullong();
  std::set<Id> ids;
  for (auto row : root.children()) {
    if (row.type() != pugi::node_element) continue;
    if (std::string_view(row.name()) != "Track") return false;
    Track t;
    std::string_view key = row.attribute("id").value();
    auto result = std::from_chars(key.data(), key.data() + key.size(), t.id);
    if (result.ec != std::errc() || result.ptr != key.data() + key.size() || !t.id ||
        t.id == UINT64_MAX || !ids.insert(t.id).second) return false;
    t.path = row.child_value("Path");
    if (!t.path.is_absolute()) return false;
    t.title = row.child_value("Title");
    t.artist = row.child_value("Artist");
    t.album = row.child_value("Album");
    t.duration = row.child("DurationMs").text().as_llong();
    t.sampleRate = row.child("SampleRate").text().as_int();
    t.bitrate = row.child("Bitrate").text().as_int();
    t.channels = row.child("Channels").text().as_int();
    // 旧版或不完整的缓存仍能先显示，缺少任何基础字段都需要重新读取。
    if (row.child("Title") && row.child("Artist") && row.child("Album") && row.child("DurationMs") &&
        row.child("SampleRate") && row.child("Bitrate") && row.child("Channels"))
      t.revision = row.attribute("revision").value();
    for (auto field : row.children("Tag"))
      t.extraTags[field.attribute("name").value()] = field.child_value();
    t.subTrack = row.child("SubTrack").text().as_int();
    t.member = row.child_value("Member");
    if (t.duration < 0 || t.subTrack < 0) return false;
    list.next = std::max(list.next, t.id + 1);
    if (ignoreBadFiles) {
      // 只检查外层路径。权限不足等错误不能证明文件已丢失。
      std::error_code ec;
      const auto status = fs::status(t.path, ec);
      if (status.type() == fs::file_type::not_found || (!ec && !fs::is_regular_file(status))) continue;
    }
    list.rows.push_back(std::move(t));
  }
  if (list.find(list.current) == list.rows.size()) list.current = 0;
  return true;
}
}

std::string channelLabel(int channels) {
  if (channels == 1) return "单声道";
  if (channels == 2) return "立体声";
  return channels > 2 ? std::to_string(channels) + " 声道" : "";
}

std::string formatInfo(std::string type, int rate, int kbps, int channels) {
  auto append = [&](const std::string &part) {
    if (!part.empty()) type += (type.empty() ? "" : " ") + part;
  };
  if (rate > 0) {
    auto khz = std::to_string(rate / 1000);
    if (rate % 1000) {
      khz += "." + std::to_string(1000 + rate % 1000).substr(1);
      while (khz.back() == '0') khz.pop_back();
    }
    append(khz + "kHz");
  }
  if (kbps > 0) append(std::to_string(kbps) + "Kbps");
  append(channelLabel(channels));
  return type;
}

std::string Track::label() const {
  std::string text = title.empty() ? (member.empty() ? path : fs::path(member)).stem().string() : title;
  return artist.empty() ? text : artist + " - " + text;
}

size_t List::find(Id key) const {
  auto it = std::find_if(rows.begin(), rows.end(), [=](const auto &t) { return t.id == key; });
  return it - rows.begin();
}

void List::insert(size_t at, std::vector<Track> tracks) {
  for (auto &t : tracks) t.id = next++;
  rows.insert(rows.begin() + std::min(at, rows.size()), std::make_move_iterator(tracks.begin()),
              std::make_move_iterator(tracks.end()));
}

Library::Library(const fs::path &data, int scanHint, int activeSlot,
                 const fs::path &lastFile, int subTrack, const std::string &member, bool ignoreBadFiles)
    : root_(data / "PlayList") {
  try {
    int limit = std::clamp(scanHint, 100, maxSlots);
    for (int slot = 0; slot < limit; ++slot) {
      const auto file = slotPath(root_, slot);
      if (!fs::exists(file)) continue;
      List list;
      if (!fs::is_regular_file(file) || !loadList(file, list, ignoreBadFiles)) {
        warning = "部分列表无法读取，已跳过并保留原文件。";
        continue;
      }
      list.id = std::to_string(nextIdentity_++);
      list.slot = slot;
      if (slot == activeSlot) active_ = lists_.size();
      lists_.push_back(std::move(list));
    }
    if (lists_.empty()) {
      List list;
      list.slot = freeSlot(0);
      if (list.slot < 0) throw std::runtime_error("slots");
      list.id = std::to_string(nextIdentity_++);
      list.name = "默认列表";
      lists_.push_back(std::move(list));
    }
    playing_ = active_;
    if (!lastFile.empty()) {
      // 先检查当前列表，再按目录顺序查找。重复项优先使用列表内保存的行。
      for (size_t pass = 0; pass < lists_.size(); ++pass) {
        size_t index = !pass ? active_ : pass <= active_ ? pass - 1 : pass;
        auto &list = lists_[index];
        auto matches = [&](const Track &t) { return t.path == lastFile && t.subTrack == subTrack && t.member == member; };
        size_t row = list.find(list.current);
        if (row == list.rows.size() || !matches(list.rows[row])) {
          auto it = std::find_if(list.rows.begin(), list.rows.end(), matches);
          if (it == list.rows.end()) continue;
          list.current = it->id;
        }
        playing_ = index;
        break;
      }
    }
  } catch (const std::exception &) {
    locked_ = true;
    warning = "无法读取播放列表目录，已停止写入并保留原文件。";
    if (lists_.empty()) {
      List list;
      list.damaged = true;
      list.name = "默认列表";
      lists_.push_back(std::move(list));
    }
  }
}

int Library::freeSlot(int start) const {
  for (int slot = start; slot < maxSlots; ++slot) {
    std::error_code ec;
    auto status = fs::symlink_status(slotPath(root_, slot), ec);
    if (status.type() == fs::file_type::not_found) return slot;
    if (ec) break;
  }
  return -1;
}

// 列表按槽号递增。只向前移动到空位，不覆盖无法读取的文件。
bool Library::flush() {
  if (locked_) return false;
  int target = 0;
  for (auto &list : lists_) {
    auto file = slotPath(root_, list.slot);
    std::error_code ec;
    if (!fs::exists(file, ec) && (ec || !writeList(list))) return false;
    if (target < list.slot) {
      int slot = freeSlot(target);
      if (slot >= 0 && slot < list.slot) {
        if (renamex_np(file.c_str(), slotPath(root_, slot).c_str(), RENAME_EXCL)) return false;
        list.slot = slot;
      }
    }
    target = list.slot + 1;
  }
  return true;
}

bool Library::writeList(const List &list) {
  if (locked_ || list.damaged) return false;
  pugi::xml_document doc;
  auto root = doc.append_child("PlayList");
  root.append_attribute("version") = 1;
  root.append_attribute("name") = list.name.c_str();
  if (list.current) root.append_attribute("current") = list.current;
  std::set<Id> ids;
  for (const auto &t : list.rows) {
    if (!t.path.is_absolute() || !t.id || t.id == UINT64_MAX || !ids.insert(t.id).second)
      return false;
    auto row = root.append_child("Track");
    row.append_attribute("id") = t.id;
    row.append_child("Path").text() = t.path.c_str();
    if (!t.member.empty()) row.append_child("Member").text() = t.member.c_str();
    if (t.subTrack) row.append_child("SubTrack").text() = t.subTrack;
    bool cached = !t.revision.empty();
    if (cached) {
      row.append_attribute("revision") = t.revision.c_str();
      row.append_child("SampleRate").text() = t.sampleRate;
      row.append_child("Bitrate").text() = t.bitrate;
      row.append_child("Channels").text() = t.channels;
      for (const auto &[key, value] : t.extraTags) {
        auto tag = row.append_child("Tag");
        tag.append_attribute("name") = key.c_str();
        tag.text() = value.c_str();
      }
    }
    if (cached || !t.title.empty()) row.append_child("Title").text() = t.title.c_str();
    if (cached || !t.artist.empty()) row.append_child("Artist").text() = t.artist.c_str();
    if (cached || !t.album.empty()) row.append_child("Album").text() = t.album.c_str();
    if (cached || t.duration) row.append_child("DurationMs").text() = t.duration;
  }
  return write(slotPath(root_, list.slot), doc);
}

bool Library::select(size_t index) {
  if (index >= lists_.size()) return false;
  active_ = index;
  return true;
}

void Library::rememberRow(size_t row) {
  auto &list = lists_[active_];
  list.caret = row < list.rows.size() ? list.rows[row].id : 0;
}

bool Library::mark(size_t list, Id id) {
  if (list >= lists_.size() || (id && lists_[list].find(id) == lists_[list].rows.size())) return false;
  playing_ = list;
  if (lists_[list].current == id) return true;
  lists_[list].current = id;
  return writeList(lists_[list]);
}

bool Library::save(size_t index, List value) {
  if (index >= lists_.size() || value.id != lists_[index].id || lists_[index].damaged) return false;
  if (value.find(value.current) == value.rows.size()) value.current = 0;
  if (value.caret && value.find(value.caret) == value.rows.size()) value.caret = 0;
  value.slot = lists_[index].slot;
  if (!writeList(value)) return false;
  lists_[index] = std::move(value);
  return true;
}

bool Library::create(std::string name, std::vector<Track> rows) {
  if (name.empty() || !flush()) return false;
  List list;
  list.slot = freeSlot(lists_.back().slot + 1);
  if (list.slot < 0) return false;
  list.id = std::to_string(nextIdentity_++);
  list.name = std::move(name);
  list.insert(0, std::move(rows));
  if (!writeList(list)) return false;
  active_ = lists_.size();
  lists_.push_back(std::move(list));
  return true;
}

bool Library::rename(size_t index, std::string name) {
  if (locked_ || index >= lists_.size() || name.empty()) return false;
  auto &old = lists_[index].name;
  if (old == name) return true;
  old.swap(name);
  if (writeList(lists_[index])) return true;
  old.swap(name);
  return false;
}

bool Library::sortByName(bool ascending) {
  if (locked_ || lists_.size() <= 2) return false;
  const auto activeId = active().id;
  const auto playingId = lists_[playing_].id;
  std::sort(lists_.begin() + 1, lists_.end(), [ascending](const List &a, const List &b) {
    return ascending ? a.name < b.name : b.name < a.name;
  });
  const auto findIndex = [&](const std::string &id) {
    return static_cast<size_t>(std::find_if(lists_.begin(), lists_.end(),
      [&](const List &list) { return list.id == id; }) - lists_.begin());
  };
  active_ = findIndex(activeId);
  playing_ = findIndex(playingId);
  return true;
}

bool Library::remove(size_t index) {
  if (locked_ || !index || index >= lists_.size()) return false;
  const auto file = slotPath(root_, lists_[index].slot);
  std::error_code ec;
  if (fs::is_symlink(file, ec) || !fs::is_regular_file(file, ec) || !fs::remove(file, ec)) return false;
  lists_.erase(lists_.begin() + index);
  if (active_ > index || active_ == lists_.size()) --active_;
  playing_ = playing_ == index ? active_ : playing_ - (playing_ > index);
  return flush();
}

std::vector<size_t> Shuffle::round(bool forward) {
  auto result = current_;
  if (result.size() < 2) return result;
  for (int attempt = 0; attempt < 32; ++attempt) {
    std::shuffle(result.begin(), result.end(), rng_);
    if (forward && result.front() == current_.back()) std::swap(result[0], result[1]);
    if (!forward && result.back() == current_.front()) std::iter_swap(result.rbegin(), result.rbegin()+1);
    if (result.size() == 2 || (result != current_ && result != previous_ && result != next_)) return result;
  }
  // 仅枚举三个位置。小列表在不同轮次和首尾约束下也要能稳定生成。
  auto begin = result.begin() + (forward && result.size() > 3 ? 1 : 0);
  std::sort(begin, begin + 3);
  do {
    if ((forward ? result.front() != current_.back() : result.back() != current_.front()) &&
        result != current_ && result != previous_ && result != next_) return result;
  } while (std::next_permutation(begin, begin + 3));
  return result;
}

void Shuffle::reset(size_t count, size_t anchor) {
  pos_ = 0;
  previous_.clear();
  next_.clear();
  current_.resize(count);
  std::iota(current_.begin(), current_.end(), 0);
  if (!count) return;
  std::shuffle(current_.begin(), current_.end(), rng_);
  std::iter_swap(current_.begin(), std::find(current_.begin(), current_.end(), anchor % count));
  if (count <= 5000) {
    previous_ = round(false);
    next_ = round(true);
  }
}

size_t Shuffle::move(int step) {
  if (current_.empty()) return 0;
  if (step > 0 && ++pos_ == current_.size()) {
    pos_ = 0;
    if (!next_.empty()) {
      previous_ = std::move(current_);
      current_ = std::move(next_);
      next_ = round(true);
    }
  } else if (step < 0) {
    if (!pos_) {
      pos_ = current_.size();
      if (!previous_.empty()) {
        next_ = std::move(current_);
        current_ = std::move(previous_);
        previous_ = round(false);
      }
    }
    --pos_;
  }
  return current_[pos_];
}
}
