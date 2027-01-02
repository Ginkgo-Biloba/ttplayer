#pragma once

#include "audio/audio_types.hpp"
#include "core/macros.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace tt::audio {

using TrackEndedCallback = std::function<void(std::uint64_t generation, std::uint64_t track_id)>;
using AudioErrorCallback = std::function<void(std::uint64_t generation, std::wstring const& message)>;

class BassEngine {
public:
  TT_NONCOPYABLE(BassEngine);

  BassEngine();
  ~BassEngine();

  bool initialize(void* notify_hwnd = nullptr);
  void shutdown();

  // Control commands (serialized on worker thread)
  std::uint64_t open(TrackRef const& track, bool auto_play = true, bool is_auto_switch = false);
  void pause();
  void resume();
  void stop();
  void seek(TimeUs target_us);

  void setVolume(float volume_0_to_1);
  void setMute(bool muted);
  void setBalance(float pan_neg1_to_pos1);
  void setSurround(int level_0_to_16);
  void setPlaybackRate(double rate);
  void setEq(EqSettings const& eq);
  void setChannelMixOptions(ChannelMixOptions const& opts);
  void setReplayGainOptions(ReplayGainOptions const& opts);
  void setBufferMs(int ms);
  void setThreadPriorityLevel(int level_0_to_5);
  void selectDevice(OutputMode mode, int device_id);

  // Power management
  void onPowerSuspend();
  void onPowerResume();

  // Queries (thread-safe)
  PlaybackSnapshot snapshot() const;
  float volume() const;
  bool isMuted() const;
  double playbackRate() const;
  int sampleRate() const;
  int channels() const;
  EqSettings eqSettings() const;
  ChannelMixOptions channelMixOptions() const;
  OutputMode outputMode() const;
  int currentDeviceId() const;

  std::vector<AudioDeviceInfo> enumerateDevices(OutputMode mode) const;

  // Computes spectrum magnitudes [0.0 .. 1.0] into out_bins (e.g. 64 bands, 20Hz..20kHz).
  bool getSpectrum(std::vector<float>& out_bins, int band_count);
  // Computes waveform samples [-1.0 .. 1.0] into out_samples.
  bool getWaveform(std::vector<float>& out_samples, int sample_count);
  // Computes interleaved stereo waveform samples (L, R, ...) into out_interleaved (size = frame_count * 2).
  bool getStereoWaveform(std::vector<float>& out_interleaved, int frame_count);

  void setTrackEndedCallback(TrackEndedCallback cb);
  void setErrorCallback(AudioErrorCallback cb);

private:
  enum class CmdType {
    Open,
    Pause,
    Resume,
    Stop,
    Seek,
    SetVolume,
    SetMute,
    SetBalance,
    SetSurround,
    SetPlaybackRate,
    SetEq,
    SetChannelMixOptions,
    SetReplayGainOptions,
    SetBufferMs,
    SetThreadPriority,
    SelectDevice,
    PowerSuspend,
    PowerResume,
    Shutdown
  };

  struct Command {
    CmdType type = CmdType::Stop;
    std::uint64_t generation = 0;
    TrackRef track;
    bool flag = false;
    bool flag2 = false;
    TimeUs time_us = 0;
    float value = 1.0f;
    EqSettings eq;
    OutputMode mode = OutputMode::Shared;
    ChannelMixOptions mix_opts;
    ReplayGainOptions rg_opts;
    int device_id = -1;
  };

  void workerLoop();
  void processCommand(Command const& cmd);
  void loadPlugins();
  void unloadPlugins();
  bool initOutputDevice(OutputMode mode, int device_id, int sample_rate);
  void freeOutputDevice();
  void freeStream();
  void applyVolumeLocked();
  void applyReplayGainLocked();
  void applyEqLocked();
  void applySurroundLocked();
  void applyDownmixMatrixLocked();
  void updateSnapshotLocked();
  void pollPlayback();

  static void __stdcall onBassSyncEnd(
      std::uint32_t handle,
      std::uint32_t channel,
      std::uint32_t data,
      void* user);

  static void __stdcall onSurroundDsp(
      std::uint32_t handle,
      std::uint32_t channel,
      void* buffer,
      std::uint32_t length,
      void* user);

  void* owner_hwnd = nullptr;
  bool initialized = false;
  std::vector<std::uint32_t> plugin_handles;

  std::uint32_t stream_handle = 0;
  std::uint32_t mixer_handle = 0;
  std::uint32_t source_decode_handle = 0;
  std::uint32_t eq_fx_handle = 0;
  std::uint32_t surround_dsp_handle = 0;
  bool is_tempo_stream = false;
  bool wasapi_active = false;
  TimeUs mixer_pos_origin_us = 0;
  int stream_sample_rate = 44100;
  int stream_channels = 2;

  TrackRef current_track;
  bool resume_after_power = false;

  std::atomic<std::uint64_t> generation_counter{0};
  std::atomic<std::uint64_t> active_generation{0};
  std::atomic<std::uint64_t> device_generation_counter{0};
  std::atomic<std::uint64_t> active_device_generation{0};

  mutable std::mutex state_mutex;
  PlaybackSnapshot cached_snapshot;
  float current_volume = 0.8f;
  bool current_muted = false;
  float current_balance = 0.0f;
  std::atomic<int> current_surround{0};
  std::vector<float> surround_delay_buf;
  size_t surround_delay_pos = 0;
  float surround_lp_state = 0.0f;
  double current_rate = 1.0;
  EqSettings current_eq;
  ChannelMixOptions current_mix;
  ReplayGainOptions current_rg;
  ReplayGainInfo active_rg_info;
  int active_mixer_channels = 0;
  OutputMode current_mode = OutputMode::Shared;
  int current_device_id = -1;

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
  std::unordered_map<std::uint64_t, MelFilterBank> mel_cache;

  std::mutex cmd_mutex;
  std::condition_variable cmd_cv;
  std::deque<Command> cmd_queue;
  bool stop_requested = false;
  std::thread worker_thread;

  std::mutex cb_mutex;
  TrackEndedCallback track_ended_cb;
  AudioErrorCallback error_cb;
};

} // namespace tt::audio
