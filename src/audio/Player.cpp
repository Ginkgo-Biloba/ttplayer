#include "Player.hpp"
#include "AudioSupport.hpp"
#include <algorithm>
#include <bass.h>
#include <cmath>

namespace audio {
Player::~Player() {
  if (stream_) BASS_StreamFree(stream_);
  if (initialized_) BASS_Free();
}

bool Player::open(const std::filesystem::path &file) {
  std::error_code error;
  if (!file.is_absolute() || !std::filesystem::is_regular_file(file, error)) return false;
  if (!initialized_) {
    if (!silent_) BASS_SetConfig(BASS_CONFIG_DEV_DEFAULT, 1);
    if (!BASS_Init(silent_ ? 0 : -1, 44100, 0, nullptr, nullptr)) return false;
    initialized_ = true;
  }
  auto candidate = BASS_StreamCreateFile(BASS_FILE_NAME, file.c_str(), 0, 0, BASS_SAMPLE_FLOAT);
  if (!candidate) return false;
  const auto length = BASS_ChannelGetLength(candidate, BASS_POS_BYTE);
  const double duration = BASS_ChannelBytes2Seconds(candidate, length);
  BASS_CHANNELINFO info{};
  if (length == QWORD(-1) || !(duration > 0) || !std::isfinite(duration) ||
      !BASS_ChannelGetInfo(candidate, &info) ||
      !BASS_ChannelSetAttribute(candidate, BASS_ATTRIB_VOL, gain_)) {
    BASS_StreamFree(candidate);
    return false;
  }
  auto title = readTitle(file);
  if (title.empty()) title = file.stem().string();
  // 确认新文件能播放后再释放原有通道，打开坏文件时保留当前曲目。
  if (state_ == State::playing) BASS_ChannelPause(stream_);
  if (!BASS_ChannelPlay(candidate, false)) {
    if (state_ == State::playing) BASS_ChannelPlay(stream_, false);
    BASS_StreamFree(candidate);
    return false;
  }
  if (stream_) BASS_StreamFree(stream_);
  stream_ = candidate;
  title_ = std::move(title);
  duration_ = duration;
  channels_ = int(info.chans);
  state_ = State::playing;
  return true;
}

bool Player::play() {
  if (!stream_ || !BASS_ChannelPlay(stream_, state_ == State::stopped)) return false;
  state_ = State::playing;
  return true;
}

bool Player::pause() {
  if (state_ != State::playing || !BASS_ChannelPause(stream_)) return false;
  state_ = State::paused;
  return true;
}

void Player::stop() {
  if (stream_) BASS_ChannelStop(stream_);
  state_ = State::stopped;
}

bool Player::seek(double seconds) {
  if (state_ == State::stopped || !std::isfinite(seconds)) return false;
  const auto offset = BASS_ChannelSeconds2Bytes(stream_, std::clamp(seconds, 0., duration_));
  return offset != QWORD(-1) && BASS_ChannelSetPosition(stream_, offset, BASS_POS_BYTE);
}

double Player::position() const {
  if (state_ == State::stopped) return 0;
  const auto bytes = BASS_ChannelGetPosition(stream_, BASS_POS_BYTE);
  if (bytes == QWORD(-1)) return 0;
  return std::clamp(BASS_ChannelBytes2Seconds(stream_, bytes), 0., duration_);
}

bool Player::pollEnd() {
  if (state_ != State::playing || BASS_ChannelIsActive(stream_) != BASS_ACTIVE_STOPPED) return false;
  state_ = State::stopped;
  return true;
}

void Player::volume(int level, bool muted) {
  gain_ = muted ? 0.f : std::clamp(level, 0, 100) / 100.f;
  if (stream_) BASS_ChannelSetAttribute(stream_, BASS_ATTRIB_VOL, gain_);
}
}
