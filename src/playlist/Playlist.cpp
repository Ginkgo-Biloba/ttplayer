#include "Playlist.hpp"
#include <pugixml.hpp>
#include <algorithm>
#include <charconv>
#include <numeric>
#include <set>
#include <unistd.h>

namespace playlist {
namespace {
bool validId(std::string_view value) {
  return value.size() >= 4 && value.size() <= 12 && value.find_first_not_of("0123456789") == value.npos;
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

bool loadList(const fs::path &path, List &list) {
  pugi::xml_document doc;
  if (!read(path, doc, "PlayList")) return false;
  std::set<Id> ids;
  for (auto row : doc.document_element().children()) {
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
    t.subTrack = row.child("SubTrack").text().as_int();
    t.member = row.child_value("Member");
    if (t.duration < 0 || t.subTrack < 0) return false;
    list.next = std::max(list.next, t.id + 1);
    list.rows.push_back(std::move(t));
  }
  if (list.find(list.current) == list.rows.size()) list.current = 0;
  return true;
}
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

Library::Library(const fs::path &data) : root_(data / "PlayList") {
  try {
    auto file = root_ / "Index.xml";
    if (!fs::exists(file) && !fs::is_symlink(file)) {
      newIndex_ = true;
      if (fs::exists(root_)) {
        std::vector<fs::path> found;
        for (const auto &entry : fs::directory_iterator(root_)) {
          auto name = entry.path();
          if (name.extension() == ".xml" && validId(name.stem().string())) found.push_back(name);
        }
        std::sort(found.begin(), found.end());
        for (auto &path : found) {
          List list;
          list.id = path.stem().string();
          list.name = "恢复列表 " + list.id;
          lists_.push_back(list);
        }
      }
    } else {
      pugi::xml_document doc;
      if (!read(file, doc, "PlayLists")) throw std::runtime_error("index");
      auto root = doc.document_element();
      std::set<std::string> ids;
      for (auto n : root.children()) {
        if (n.type() != pugi::node_element) continue;
        List list;
        list.id = n.attribute("id").value();
        list.name = n.attribute("name").value();
        if (std::string_view(n.name()) != "PlayList" || !validId(list.id) || list.name.empty() ||
            !ids.insert(list.id).second) throw std::runtime_error("list");
        list.current = n.attribute("current").as_ullong();
        if (list.id == root.attribute("active").value()) active_ = lists_.size();
        if (list.id == root.attribute("playing").value()) playing_ = lists_.size();
        lists_.push_back(std::move(list));
      }
    }
    for (auto &list : lists_) {
      if (!loadList(root_ / (list.id + ".xml"), list)) {
        list.damaged = true;
        list.current = 0;
        list.rows.clear();
        warning = "部分列表无法读取，已保留原文件。";
      }
    }
  } catch (const std::exception &) {
    locked_ = true;
    warning = "无法读取列表索引，已停止写入并保留原文件。";
    lists_.clear();
    active_ = playing_ = 0;
  }
  if (lists_.empty()) {
    List list;
    list.id = "0000";
    list.name = "默认列表";
    list.damaged = locked_;
    lists_.push_back(std::move(list));
    newIndex_ = true;
  }
}

std::string Library::freeId() const {
  for (unsigned i = 0;; ++i) {
    std::string id = std::to_string(i);
    if (id.size() < 4) id.insert(0, 4 - id.size(), '0');
    std::error_code ec;
    auto path = root_ / (id + ".xml");
    if (std::none_of(lists_.begin(), lists_.end(), [&](const List &l) { return l.id == id; }) &&
        !fs::exists(path, ec) && !fs::is_symlink(path, ec)) return id;
  }
}

bool Library::writeList(const List &list) {
  if (locked_ || list.damaged) return false;
  pugi::xml_document doc;
  auto root = doc.append_child("PlayList");
  root.append_attribute("version") = 1;
  std::set<Id> ids;
  for (const auto &t : list.rows) {
    if (!t.path.is_absolute() || !t.id || t.id == UINT64_MAX || !ids.insert(t.id).second)
      return false;
    auto row = root.append_child("Track");
    row.append_attribute("id") = t.id;
    row.append_child("Path").text() = t.path.c_str();
    if (!t.member.empty()) row.append_child("Member").text() = t.member.c_str();
    if (t.subTrack) row.append_child("SubTrack").text() = t.subTrack;
    if (!t.title.empty()) row.append_child("Title").text() = t.title.c_str();
    if (!t.artist.empty()) row.append_child("Artist").text() = t.artist.c_str();
    if (!t.album.empty()) row.append_child("Album").text() = t.album.c_str();
    if (t.duration) row.append_child("DurationMs").text() = t.duration;
  }
  return write(root_ / (list.id + ".xml"), doc);
}

bool Library::writeIndex() {
  if (locked_) return false;
  pugi::xml_document doc;
  auto root = doc.append_child("PlayLists");
  root.append_attribute("version") = 1;
  root.append_attribute("active") = active().id.c_str();
  root.append_attribute("playing") = lists_[playing_].id.c_str();
  for (const auto &l : lists_) {
    if (newIndex_ && !l.damaged && access((root_ / (l.id + ".xml")).c_str(), F_OK) &&
        !writeList(l)) return false;
    auto row = root.append_child("PlayList");
    row.append_attribute("id") = l.id.c_str();
    row.append_attribute("name") = l.name.c_str();
    if (l.current) row.append_attribute("current") = l.current;
  }
  if (!write(root_ / "Index.xml", doc)) return false;
  newIndex_ = false;
  return true;
}

bool Library::select(size_t index) {
  if (index >= lists_.size()) return false;
  active_ = index;
  return writeIndex();
}

bool Library::mark(size_t list, Id id) {
  if (list >= lists_.size() || (id && lists_[list].find(id) == lists_[list].rows.size())) return false;
  playing_ = list;
  lists_[list].current = id;
  return writeIndex();
}

bool Library::save(size_t index, List value) {
  if (index >= lists_.size() || value.id != lists_[index].id || lists_[index].damaged) return false;
  if (value.find(value.current) == value.rows.size()) value.current = 0;
  bool update = newIndex_ || value.current != lists_[index].current;
  if (!writeList(value)) return false;
  lists_[index] = std::move(value);
  return !update || writeIndex();
}

bool Library::create(std::string name, std::vector<Track> rows) {
  if (locked_ || name.empty()) return false;
  List list;
  list.id = freeId();
  list.name = std::move(name);
  list.insert(0, std::move(rows));
  if (!writeList(list)) return false;
  auto old = active_;
  active_ = lists_.size();
  lists_.push_back(std::move(list));
  if (writeIndex()) return true;
  lists_.pop_back();
  active_ = old;
  return false;
}

bool Library::rename(std::string name) {
  if (locked_ || name.empty()) return false;
  auto &old = lists_[active_].name;
  old.swap(name);
  if (writeIndex()) return true;
  old.swap(name);
  return false;
}

bool Library::remove() {
  if (locked_ || lists_.size() <= 1) return false;
  auto old = active_, playing = playing_;
  auto list = std::move(lists_[old]);
  lists_.erase(lists_.begin() + old);
  active_ = std::min(old, lists_.size() - 1);
  playing_ = playing == old ? active_ : playing - (playing > old);
  if (writeIndex()) return true;
  lists_.insert(lists_.begin() + old, std::move(list));
  active_ = old;
  playing_ = playing;
  return false;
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
