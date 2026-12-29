#pragma once

#include <filesystem>
#include <string>
#include "Playlist.hpp"

namespace audio {
enum class State { stopped, playing, paused };

class Player {
public:
  explicit Player(bool silent = false) : silent_(silent) {}
  Player(const Player &) = delete;
  Player &operator=(const Player &) = delete;
  ~Player();

  bool open(const std::filesystem::path &file);
  bool open(const playlist::Track &track);
  bool play();
  bool pause();
  void stop();
  void close();
  bool seek(double seconds);
  void volume(int level, bool muted);
  // 仅在自然结束时返回一次 true，由上层选择下一首。
  bool pollEnd();
  double position() const;
  double duration() const { return duration_; }
  State state() const { return state_; }
  const std::string &format() const { return format_; }
  int channels() const { return channels_; }
  const std::string &title() const { return title_; }

private:
  bool silent_;
  bool initialized_{};
  unsigned stream_{};
  State state_{State::stopped};
  double duration_{}, start_{};
  float gain_{1};
  int channels_{};
  std::string title_, format_;
};
}
