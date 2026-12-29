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

  Library lib(root);
  CHECK(!fs::exists(xml));
  auto list = lib.active();
  list.insert(0, batch);
  CHECK(lib.save(0, list) && lib.mark(0, 2));
  list = lib.active();
  std::swap(list.rows[0], list.rows[1]);
  CHECK(lib.save(0, list));
  auto old = read(xml / "0000.xml");
  CHECK(old.find("&amp;") != old.npos);
  CHECK(lib.create("第二列表", rows) && lib.rename("默认列表"));
  CHECK(read(xml / "0000.xml") == old && lib.mark(1, 1));
  Library again(root);
  CHECK(again.index() == 1 && again.playing() == 1 && again.lists().size() == 2);
  CHECK(again.lists()[0].current == 2 && again.lists()[0].find(2) == 0);
  CHECK(again.lists()[0].rows[0].path == wav && again.lists()[0].rows[1].album == tags.album);
  CHECK(again.lists()[0].rows[2].path == root / "离线.flac");
  CHECK(again.remove() && fs::exists(xml / "0001.xml"));
  CHECK(again.create("新名单") && again.active().id == "0002");
  fs::remove(xml / "Index.xml");
  Library recovered(root);
  CHECK(recovered.lists().size() == 3 && recovered.lists()[0].rows.size() == 3);
  CHECK(recovered.select(1));
  for (auto malformed : {"<PlayList", "<PlayList version='3'/>",
         "<PlayList version='1'><Track id='1'><Path>test.wav</Path></Track></PlayList>"}) {
    std::ofstream(xml / "0000.xml") << malformed;
    Library damaged(root);
    CHECK(damaged.lists()[0].damaged && damaged.lists()[1].rows.size() == 2);
    CHECK(!damaged.save(0, list) && read(xml / "0000.xml") == malformed);
  }
  std::ofstream(xml / "Index.xml") << "<PlayLists version='9'/>";
  Library locked(root);
  CHECK(locked.locked() && !locked.create("不可写") && !locked.save(0, list));
  CHECK(read(xml / "Index.xml") == "<PlayLists version='9'/>");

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
  audio::Player player(true);
  for (const auto &track : stored.active().rows) {
    CHECK(player.open(track));
    auto len = track.subTrack ? 1 : 2;
    CHECK(std::abs(player.duration() - len) < 0.01);
    CHECK(player.seek(len - 0.2));
    for (int i = 0; i < 45 && !player.pollEnd(); ++i) std::this_thread::sleep_for(20ms);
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
