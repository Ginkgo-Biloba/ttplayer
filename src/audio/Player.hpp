#pragma once

#include <array>
#include <bass.h>
#include <filesystem>
#include <string>
#include <vector>
#include "Playlist.hpp"
#include "AudioSupport.hpp"

namespace audio {
enum class State { stopped, playing, paused };
enum class Completion { none, ended, failed };

struct ReplayGainOptions {
  int mode{};
  float preamp_db{};
};

enum class OutputChannels { source, mono, stereo };

struct EqualizerState {
  bool enabled{};
  std::array<float, 10> bands_db{};
  float preamp_db{};
  float balance{};
  int surround{};
};

struct ChannelMixOptions {
  OutputChannels channels{OutputChannels::source};
  bool normalize_matrix{};
  int resample_rate{};
  int resample_quality{2};
};

class Player {
public:
  explicit Player(bool silent = false) : silent_(silent) {}
  Player(const Player &) = delete;
  Player &operator=(const Player &) = delete;
  ~Player();

  bool open(const std::filesystem::path &file);
  bool open(const playlist::Track &track, double resumeSeconds = 0);
  bool play();
  bool pause();
  void stop();
  void close();
  bool seek(double seconds);
  void setSpeed(double speed);
  double speed() const { return speed_; }
  void volume(int level, bool muted);
  void setReplayGainOptions(const ReplayGainOptions &options);
  void setEqualizer(const EqualizerState &state);
  void setChannelMixOptions(const ChannelMixOptions &options);
  void setOutputDevice(int device, const std::string &uid);
  void releaseOutput();
  bool outputFailed() const;
  float channelVolume() const;
  // 仅从播放流的已缓冲数据采样，不推进解码流。
  void visualSamples(std::vector<float> &samples, int frames, bool stereo) const;
  bool visualSpectrum(std::vector<float> &bins, int count);
  // 手动停止不触发切歌。每次结束或通道失效只报告一次。
  Completion pollCompletion();
  double position() const;
  double duration() const { return duration_; }
  State state() const { return state_; }
  const std::string &format() const { return format_; }
  int channels() const { return channels_; }
  const std::string &title() const { return title_; }

private:
  struct MelBandWeights {
    int start_bin = 1;
    std::vector<float> weights;
  };
  struct MelFilterBank {
    int sample_rate = 0;
    int band_count = 0;
    std::vector<MelBandWeights> bands;
  };
  static MelFilterBank buildMelFilterBank(int sample_rate, int band_count);
  MelFilterBank melBank_;
  bool silent_;
  int outputDevice_{};
  std::string outputUID_;
  bool outputFailed_{};
  bool initialized_{};
  unsigned stream_{};
  State state_{State::stopped};
  double duration_{}, start_{};
  double speed_{1.0};
  float gain_{1}, trackGain_{1};
  ReplayGainOptions replayGain_{};
  ReplayGainInfo replayGainInfo_{};
  float scaledVolume(float trackGain) const;
  int channels_{};
  std::string title_, format_;
  unsigned source_{}, mixer_{};
  unsigned eqFx_{}, preampFx_{}, surroundDsp_{};
  int outputChannels_{};
  unsigned outputRate_{};
  EqualizerState equalizer_{};
  ChannelMixOptions mixOptions_{};
  std::vector<float> surroundDelay_;
  std::size_t surroundDelayPosition_{};

  void releaseStream(unsigned stream, unsigned source);
  bool createOutput(unsigned source, const BASS_CHANNELINFO &info,
                    unsigned &stream, unsigned &mixer);
  void applyEffects();
  void applyMixMatrix();
  void applyBalance();
  static void CALLBACK surroundDsp(unsigned handle, unsigned channel,
                                   void *buffer, unsigned length, void *user);
};
}
