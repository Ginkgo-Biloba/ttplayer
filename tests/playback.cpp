#include "SilentWav.hpp"
#include "Player.hpp"
#include "AudioSupport.hpp"
#include <chrono>
#include <fstream>
#include <iostream>
#include <thread>
#include <unistd.h>
#include <bass.h>
#include <cmath>
#include <fileref.h>
#include <tpropertymap.h>

#define CHECK(x) do { if (!(x)) { std::cerr << "失败，第 " << __LINE__ << " 行，BASS=" \
  << BASS_ErrorGetCode() << '\n'; return 1; } } while (0)

int main(int argc, char **argv) {
  using namespace std::chrono_literals;
  namespace fs = std::filesystem;
  CHECK(argc == 3 || argc == 4);
  CHECK(audio::loadDecoders(argv[2]).empty());
  auto pattern = (fs::path(argv[1]) / "play.XXXXXX").string();
  CHECK(mkdtemp(pattern.data()));
  const fs::path root(pattern);
  const auto wav = root / "静音 测试.wav";
  writeSilentWav(wav);
  std::vector<fs::path> files{wav};
  if (argc == 4) {
    for (const auto &entry : fs::directory_iterator(argv[3])) {
      const auto ext = entry.path().extension();
      if (!entry.is_symlink() && (ext == ".mp3" || ext == ".m4a" || ext == ".ogg"))
        files.push_back(entry.path());
    }
  }
  using audio::State;
  {
    audio::Player player(true);
    CHECK(!player.play() && !player.seek(0));
    // 仅给工作目录中的合成静音测试文件构造标签，音频模块自身只读。
    const auto tagged = root / "增益.wav";
    auto fixture = [&](const char *db, const char *peak) {
      writeSilentWav(tagged);
      TagLib::FileRef file(tagged.c_str(), false);
      if (file.isNull()) return false;
      TagLib::PropertyMap values;
      values.insert("REPLAYGAIN_TRACK_GAIN", TagLib::String(db));
      if (peak) values.insert("REPLAYGAIN_TRACK_PEAK", TagLib::String(peak));
      return file.setProperties(values).isEmpty() && file.save();
    };
    auto level = [&](float expected) { return std::abs(player.channelVolume() - expected) < .0001f; };
    CHECK(fixture("-6.0206 dB", "0.96"));
    const auto original = fs::last_write_time(tagged);
    CHECK(player.open(tagged) && level(1));
    player.setReplayGainOptions({1, 0});
    CHECK(level(.5));
    player.volume(50, false);
    CHECK(level(.25));
    player.volume(50, true);
    player.setReplayGainOptions({0, 0});
    CHECK(level(0));
    player.volume(50, false);
    CHECK(level(.5));
    player.setReplayGainOptions({1, 0});
    CHECK(level(.25) && player.open(wav) && level(.5));
    CHECK(fs::last_write_time(tagged) == original);
    CHECK(fixture("+6.0206 dB", "0.30") && player.open(tagged) && level(1));
    audio::ReplayGainInfo albumInfo;
    albumInfo.track_gain_db = -6.0206f;
    albumInfo.track_peak = .9f;
    albumInfo.album_gain_db = -12.0412f;
    albumInfo.album_peak = .9f;
    CHECK(std::abs(audio::replayGainScale(albumInfo, 2, 6.0206f) - .5f) < .0001f);
    CHECK(std::abs(audio::replayGainScale(albumInfo, 1, 0) - .5f) < .0001f);
    CHECK(std::abs(audio::replayGainScale(albumInfo, 0, 96) - 1.f) < .0001f);
    player.setReplayGainOptions({0, 0});
    CHECK(level(.5));
    player.close();
    CHECK(fixture("4.5", nullptr) && player.open(tagged) && level(.5));
    player.close();
    for (auto value : {"NaN", "bad", "5 db!", "1e999"}) {
      CHECK(fixture(value, "0.5") && player.open(tagged) && level(.5));
      player.close();
    }
    for (const auto &file : files) {
      std::cout << "测试 " << file.extension() << std::endl;
      CHECK(player.open(file) && BASS_GetDevice() == 0);
      CHECK(player.duration() > 1 && player.channels() && !player.title().empty());
      player.volume(32, true);
      std::this_thread::sleep_for(160ms);
      CHECK(player.position() > 0 && player.pause() && player.state() == State::paused);
      std::this_thread::sleep_for(85ms);
      const auto before = player.position();
      std::this_thread::sleep_for(45ms);
      CHECK(player.position() == before && player.pollCompletion() == audio::Completion::none);
      CHECK(player.seek(player.duration() / 2));
      CHECK(std::abs(player.position() - player.duration() / 2) < 0.3);
      CHECK(!player.open(root / "missing.mp3") && player.state() == State::paused);
      CHECK(player.play() && player.state() == State::playing);
      player.volume(50, false);
      player.stop();
      CHECK(player.position() == 0 && player.pollCompletion() == audio::Completion::none);
      CHECK(player.play() && player.seek(player.duration() - 0.15));
      auto result = audio::Completion::none;
      for (int i = 0; i < 100 && result == audio::Completion::none; ++i) {
        std::this_thread::sleep_for(20ms);
        result = player.pollCompletion();
      }
      CHECK(result == audio::Completion::ended);
      CHECK(player.state() == State::stopped && player.pollCompletion() == audio::Completion::none);
    }
  }
  fs::remove_all(root);
  std::cout << files.size() << " 个文件通过无声设备测试\n";
}
