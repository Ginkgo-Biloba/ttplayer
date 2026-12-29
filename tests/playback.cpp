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
      CHECK(player.position() == before && !player.pollEnd());
      CHECK(player.seek(player.duration() / 2));
      CHECK(std::abs(player.position() - player.duration() / 2) < 0.3);
      CHECK(!player.open(root / "missing.mp3") && player.state() == State::paused);
      CHECK(player.play() && player.state() == State::playing);
      player.volume(50, false);
      player.stop();
      CHECK(player.position() == 0 && !player.pollEnd());
      CHECK(player.play() && player.seek(player.duration() - 0.15));
      for (int i = 0; i < 100 && !player.pollEnd(); ++i) std::this_thread::sleep_for(20ms);
      CHECK(player.state() == State::stopped && !player.pollEnd());
    }
  }
  fs::remove_all(root);
  std::cout << files.size() << " 个文件通过无声设备测试\n";
}
