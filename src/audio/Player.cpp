#include "Player.hpp"
#include "AudioSupport.hpp"
#include <algorithm>
#include <bass.h>
#include <cmath>
#include <cctype>

namespace audio {
Player::~Player() {
  close();
  if (initialized_) BASS_Free();
}

void Player::close() {
  if (stream_) BASS_StreamFree(stream_);
  stream_ = 0;
  state_ = State::stopped;
  start_ = duration_ = 0;
  channels_ = 0;
  title_.clear();
  format_.clear();
}

bool Player::open(const std::filesystem::path &file) {
  playlist::Track track;
  track.path = file;
  return open(track);
}

bool Player::open(const playlist::Track &track) {
  auto source = playlist::resolve(track);
  const auto &file = source.file;
  std::error_code error;
  if (source.bytes.empty() && (!file.is_absolute() || !std::filesystem::is_regular_file(file, error))) return false;
  if (!initialized_) {
    if (!silent_) BASS_SetConfig(BASS_CONFIG_DEV_DEFAULT, 1);
    if (!BASS_Init(silent_ ? 0 : -1, 44100, 0, nullptr, nullptr)) return false;
    initialized_ = true;
  }
  auto candidate = source.bytes.empty()
    ? BASS_StreamCreateFile(BASS_FILE_NAME, file.c_str(), 0, 0, BASS_SAMPLE_FLOAT)
    : BASS_StreamCreateFile(BASS_FILE_MEMCOPY, source.bytes.data(), 0, source.bytes.size(), BASS_SAMPLE_FLOAT);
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
  const double end = source.end > 0 ? std::min(duration, source.end) : duration;
  if (source.start >= end ||
      (source.start && !BASS_ChannelSetPosition(candidate, BASS_ChannelSeconds2Bytes(candidate, source.start), BASS_POS_BYTE)) ||
      (end < duration && !BASS_ChannelSetPosition(candidate, BASS_ChannelSeconds2Bytes(candidate, end),
                                                   BASS_POS_BYTE | BASS_POS_END))) {
    BASS_StreamFree(candidate);
    return false;
  }
  auto title = track.title;
  if (title.empty() && !file.empty()) title = readTitle(file);
  if (title.empty()) title = track.label();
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
  start_ = source.start;
  duration_ = end - start_;
  channels_ = int(info.chans);
  switch (info.ctype) {
    case BASS_CTYPE_STREAM_WAV_PCM: format_ = "PCM"; break;
    case BASS_CTYPE_STREAM_WAV_FLOAT: format_ = "IEEE Float"; break;
    case BASS_CTYPE_STREAM_MP3: format_ = "MP3"; break;
    case BASS_CTYPE_STREAM_OGG: format_ = "Ogg Vorbis"; break;
    case BASS_CTYPE_STREAM_AIFF: format_ = "AIFF"; break;
    default: {
      auto ext = (file.empty() ? std::filesystem::path(track.member) : file).extension().string();
      format_ = ext.empty() ? "" : ext.substr(1);
      for (auto &ch : format_) ch = char(std::toupper(static_cast<unsigned char>(ch)));
    }
  }
  float kbps = 0;
  if (info.freq && BASS_ChannelGetAttribute(stream_, BASS_ATTRIB_BITRATE, &kbps) && kbps >= 1) {
    if (!format_.empty()) format_ += " ";
    format_ += std::to_string(info.freq / 1000) + "kHz " + std::to_string(int(kbps)) + "K";
  }
  state_ = State::playing;
  return true;
}

bool Player::play() {
  if (!stream_) return false;
  if (state_ == State::stopped &&
      !BASS_ChannelSetPosition(stream_, BASS_ChannelSeconds2Bytes(stream_, start_), BASS_POS_BYTE)) return false;
  if (!BASS_ChannelPlay(stream_, false)) return false;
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
  const auto offset = BASS_ChannelSeconds2Bytes(stream_, start_ + std::clamp(seconds, 0., duration_));
  return offset != QWORD(-1) && BASS_ChannelSetPosition(stream_, offset, BASS_POS_BYTE);
}

double Player::position() const {
  if (state_ == State::stopped) return 0;
  const auto bytes = BASS_ChannelGetPosition(stream_, BASS_POS_BYTE);
  if (bytes == QWORD(-1)) return 0;
  return std::clamp(BASS_ChannelBytes2Seconds(stream_, bytes) - start_, 0., duration_);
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
