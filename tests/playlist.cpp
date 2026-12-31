#include "Playlist.hpp"
#include "Player.hpp"
#include "SilentWav.hpp"
#include <miniz.h>
#include <chrono>
#include <iostream>
#include <thread>
#include <set>
#include <unistd.h>
#include <cmath>

#define CHECK(x) do { if (!(x)) { std::cerr << "失败，第 " << __LINE__ << " 行：" #x << '\n'; return 1; } } while (0)
using namespace playlist;
using namespace std::chrono_literals;
static std::string read(const fs::path &p) {
  std::ifstream in(p);
  return std::string(std::istreambuf_iterator<char>(in), {});
}

int main(int argc, char **argv) {
  CHECK(argc == 2);
  auto pattern = (fs::path(argv[1]) / "queue.XXXXXX").string();
  CHECK(mkdtemp(pattern.data()));
  const fs::path root(pattern), folder = root / "音乐 & 空格", xml = root / "PlayList";
  fs::create_directories(folder / "子目录");
  fs::create_directory_symlink(folder, folder / "子目录/循环");
  const auto wav = folder / "声音 & 🌲.wav";
  writeSilentWav(wav);
  writeSilentWav(folder / "子目录/声音.WAV");
  std::ofstream(folder / "声音.lrc") << "忽略";
  CHECK(collect({folder}, false).size() == 1);
  auto rows = collect({folder}, true);
  CHECK(rows.size() == 2 && rows[0].duration == 2000);
  CHECK(collect({"relative.mp3"}, true).empty());
  auto tags = collect({wav}, true)[0];
  tags.title = "示例 <1> & 艺术家";
  tags.artist = "测试甲";
  tags.album = "中文专辑";
  CHECK(updateTags(tags));
  auto batch = collect({wav, wav, root / "离线.flac"}, true);
  CHECK(batch.size() == 3 && batch[1].artist == tags.artist && batch[0].title == tags.title);

  CHECK(formatInfo("FLAC", 44100, 830, 6) == "FLAC 44.1kHz 830Kbps 6 声道");
  CHECK(formatInfo("WAV", 48000, 0, 2) == "WAV 48kHz 立体声");
  CHECK(formatInfo("", 0, 0, 0).empty());
  {
    auto track = batch.front();
    CHECK(track.channels == 1 && track.sampleRate == 8000);
    CHECK(track.extraTags.contains("TRACKNUMBER") && track.extraTags.contains("DATE"));
    CHECK(!refreshTags(track, formatFields("%A %T %L %G %I %Y %D %R")));
    auto fields = formatFields("%(Conductor) %T");
    CHECK(refreshTags(track, fields) && track.extraTags.contains("CONDUCTOR"));
    CHECK(!refreshTags(track, fields));
    CHECK(track.display("%(Conductor)", "%F%E") == wav.filename().string());
    track.extraTags["TRACKNUMBER"] = "07";
    track.extraTags["DATE"] = "2025";
    track.extraTags["CONDUCTOR"] = "指挥";
    CHECK(track.display("%Y / %I / %(conductor)", "%F") == "2025 / 07 / 指挥");
    CHECK(track.display("%(Album)", "%F") == tags.album);
    CHECK(track.display("%(没有闭合", "%P") == folder.filename().string());
    auto cache = root / "缓存";
    Library db(cache);
    auto saved = db.active();
    saved.insert(0, {track});
    CHECK(db.save(0, saved));
    auto xmlFile = cache / "PlayList/0000.xml";
    auto loaded = Library(cache).active().rows.front();
    CHECK(loaded == saved.rows.front() && !refreshTags(loaded, fields));
    // 模拟修改格式后未保存列表，以及老版本只写入部分字段的情况。
    CHECK(refreshTags(loaded, formatFields("%(Arranger)")));
    auto data = read(xmlFile);
    auto begin = data.find("<Album>");
    CHECK(begin != data.npos);
    data.erase(begin, data.find("</Album>") + 8 - begin);
    std::ofstream(xmlFile) << data;
    loaded = Library(cache).active().rows.front();
    CHECK(loaded.album.empty() && loaded.duration > 0 && refreshTags(loaded));
    CHECK(loaded.album == tags.album && !refreshTags(loaded));
    auto external = tags;
    external.artist = "测试乙";
    CHECK(updateTags(external) && refreshTags(loaded) && loaded.artist == "测试乙");
    fs::rename(wav, root / "暂离.wav");
    CHECK(!refreshTags(loaded) && loaded.artist == "测试乙");
    fs::rename(root / "暂离.wav", wav);
    CHECK(updateTags(tags));
  }
  Library lib(root);
  CHECK(!fs::exists(xml));
  auto list = lib.active();
  list.insert(0, batch);
  CHECK(lib.save(0, list) && lib.mark(0, 2));
  lib.rememberRow(0);
  list = lib.active();
  std::swap(list.rows[0], list.rows[1]);
  CHECK(lib.save(0, list));
  CHECK(lib.active().caret == 1 && lib.active().find(lib.active().caret) == 1);
  auto old = read(xml / "0000.xml");
  CHECK(old.find("&amp;") != old.npos);
  CHECK(lib.create("第二列表", rows) && lib.rename(1, "默认列表"));
  CHECK(read(xml / "0000.xml") == old && lib.mark(1, 1));
  CHECK(!fs::exists(xml / "Index.xml"));
  Library again(root, 2, 1, rows[0].path);
  CHECK(again.index() == 1 && again.playing() == 1 && again.lists().size() == 2);
  CHECK(!again.lists()[0].caret);
  CHECK(again.lists()[0].current == 2 && again.lists()[0].find(2) == 0);
  CHECK(again.lists()[0].rows[0].path == wav && again.lists()[0].rows[1].album == tags.album);
  CHECK(again.lists()[0].rows[2].path == root / "离线.flac");
  CHECK(again.active().name == "默认列表" && again.active().current == 1);
  CHECK(!again.rename(0, "") && !again.rename(2, "越界"));
  CHECK(again.rename(0, "中文 & 🎵") && again.index() == 1 && again.playing() == 1);
  CHECK(Library(root, 2, 1).lists()[0].name == "中文 & 🎵");
  {
    Library sorted(root / "列表排序");
    CHECK(sorted.create("乙列表") && sorted.create("甲列表"));
    CHECK(sorted.select(2) && sorted.sortByName(true));
    CHECK(sorted.lists()[0].name == "默认列表" && sorted.lists()[1].name == "乙列表" &&
          sorted.lists()[2].name == "甲列表" && sorted.index() == 2);
    CHECK(sorted.sortByName(false));
    CHECK(sorted.lists()[1].name == "甲列表" && sorted.lists()[2].name == "乙列表" &&
          sorted.index() == 1);
    CHECK(sorted.select(2) && sorted.remove(1) && sorted.index() == 1 && sorted.active().name == "乙列表");
    CHECK(sorted.select(0) && sorted.remove(1) && sorted.index() == 0 && sorted.active().name == "默认列表");
  }
  CHECK(!again.remove(0) && !again.remove(2) && again.index() == 1);
  CHECK(again.remove(1) && !fs::exists(xml / "0001.xml"));
  CHECK(again.create("新名单", rows) && again.active().slot == 1);
  CHECK(again.create("第三张", rows) && again.active().slot == 2);
  auto third = again.active().id;
  CHECK(again.mark(2, 1) && again.select(1) && again.remove(1));
  CHECK(again.playing() == 1 && again.active().id == third && again.active().slot == 1);
  CHECK(!fs::exists(xml / "0002.xml") && fs::exists(wav));
  Library recovered(root, 2, 1);
  CHECK(recovered.lists().size() == 2 && recovered.lists()[0].rows.size() == 3);
  CHECK(recovered.active().name == "第三张" && recovered.active().current == 1);
  fs::rename(xml / "0001.xml", xml / "0099.xml");
  std::ofstream(xml / "other.xml") << "保留";
  Library gap(root, 2, 99);
  CHECK(gap.index() == 1 && gap.active().slot == 99 && gap.flush());
  CHECK(gap.active().slot == 1 && !fs::exists(xml / "0099.xml"));
  CHECK(read(xml / "other.xml") == "保留");
  for (auto malformed : {"<PlayList", "<PlayList version='3'/>",
         "<PlayList version='1'><Track id='1'><Path>test.wav</Path></Track></PlayList>"}) {
    std::ofstream(xml / "0000.xml") << malformed;
    Library damaged(root);
    CHECK(!damaged.warning.empty() && damaged.lists().size() == 1 && damaged.active().slot == 1);
    CHECK(damaged.active().rows.size() == 2 && damaged.flush() && read(xml / "0000.xml") == malformed);
  }
  fs::remove(xml / "0001.xml");
  Library fresh(root);
  CHECK(fresh.active().slot == 1 && fresh.flush() && fs::exists(xml / "0001.xml"));
  CHECK(read(xml / "0000.xml").find("test.wav") != std::string::npos);
  CHECK(!fs::exists(xml / "Index.xml"));

  const auto cue = root / "分段.cue";
  std::ofstream(cue) << "TITLE \"专辑\"\nFILE \"" << wav.lexically_relative(root).string()
    << "\" WAVE\nTRACK 01 AUDIO\n TITLE \"第一段\"\n INDEX 01 00:00:00\n"
       "TRACK 02 AUDIO\n TITLE \"第二段\"\n INDEX 01 00:01:00\n";
  auto parts = collect({cue}, true);
  CHECK(parts.size() == 2 && parts[1].subTrack == 2 && parts[1].duration == 1000);
  CHECK(resolve(parts[0]).file == wav && resolve(parts[1]).start == 1);
  const auto archive = root / "压缩文件.zip";
  mz_zip_archive zip{};
  CHECK(mz_zip_writer_init_file(&zip, archive.c_str(), 0));
  CHECK(mz_zip_writer_add_file(&zip, "子目录/曲目.wav", wav.c_str(), nullptr, 0, 1));
  CHECK(mz_zip_writer_add_mem(&zip, "notes.txt", "x", 1, 1));
  CHECK(mz_zip_writer_finalize_archive(&zip) && mz_zip_writer_end(&zip));
  auto members = collect({archive}, true);
  CHECK(members.size() == 1 && members[0].member == "子目录/曲目.wav");
  Library extra(root / "子曲目");
  list = extra.active();
  list.insert(0, parts);
  list.insert(2, members);
  CHECK(extra.save(0, list));
  Library stored(root / "子曲目");
  CHECK(stored.active().rows[1].subTrack == 2 && stored.active().rows[2].member == members[0].member);
  Library remembered(root / "子曲目", 100, 0, archive, 0, members[0].member);
  CHECK(remembered.active().current == stored.active().rows[2].id);
  Library missingMember(root / "子曲目", 100, 0, archive, 0, "另一个.wav");
  CHECK(!missingMember.active().current);
  {
    const auto data = root / "忽略缺失";
    Library db(data);
    auto mixed = db.active();
    Track directory, member = members[0];
    directory.path = folder;
    member.member = "不存在.wav";
    mixed.insert(0, {batch[2], batch[0], batch[1], parts[0], member, directory, batch[2]});
    mixed.current = 3;
    CHECK(db.save(0, mixed));
    CHECK(db.create("全部离线", {batch[2]}) && db.mark(1, 1));
    const auto file = data / "PlayList/0000.xml";
    const auto before = read(file);
    Library filtered(data, 100, 0, wav, 0, {}, true);
    CHECK(filtered.warning.empty() && filtered.lists().size() == 2);
    const auto &live = filtered.active();
    CHECK(live.rows.size() == 4 && live.next == 8 && live.current == 3);
    CHECK(live.rows[0].id == 2 && live.rows[1].id == 3);
    CHECK(live.rows[2].path == cue && live.rows[3].member == member.member);
    CHECK(filtered.lists()[1].rows.empty() && !filtered.lists()[1].current);
    CHECK(filtered.flush() && read(file) == before);
    CHECK(Library(data).active().rows.size() == 7);
    CHECK(filtered.rename(0, "写回") && Library(data).active().rows.size() == 4);
  }
  audio::Player player(true);
  player.setReplayGainOptions({1, 0});
  for (const auto &track : stored.active().rows) {
    CHECK(player.open(track, 1000) && player.position() < .2);
    CHECK(player.open(track, .45) && std::abs(player.position() - .45) < .15);
    auto len = track.subTrack ? 1 : 2;
    CHECK(std::abs(player.duration() - len) < 0.01);
    CHECK(player.seek(len - 0.2));
    for (int i = 0; i < 45 && player.pollCompletion() == audio::Completion::none; ++i) std::this_thread::sleep_for(20ms);
    CHECK(player.state() == audio::State::stopped && player.play());
    CHECK(player.position() < .2);
    player.stop();
  }

  for (size_t n : {0, 1, 2, 3, 13, 5000, 5001}) {
    Shuffle order;
    order.reset(n, 0);
    if (!n) continue;
    std::set<size_t> seen{0};
    size_t last = 0;
    for (size_t i = 1; i < n; ++i) {
      last = order.move(1);
      seen.insert(last);
    }
    CHECK(order.last() && seen.size() == n);
    auto next = order.move(1);
    if (n > 1) CHECK(next != last);
    if (n > 5000) CHECK(next == 0);
    CHECK(order.move(-1) == last && order.move(1) == next);
  }
  fs::remove_all(root);
}
