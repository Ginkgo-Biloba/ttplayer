#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace tt::audio {

using TimeUs = std::int64_t;

enum class AudioState {
  Idle,
  Opening,
  Playing,
  Paused,
  Seeking,
  Recovering,
  Failed
};

enum class OutputMode {
  Shared,
  WasapiExclusive
};

enum class OutputChannels {
  Source, // Keep original channel count
  Mono,   // Downmix to 1 channel
  Stereo  // Downmix/upmix to 2 channels
};

struct ChannelMixOptions {
  OutputChannels channels = OutputChannels::Source;
  bool normalize_matrix = false;
  int resample_rate = 0;     // 0 = source sample rate
  int resample_quality = 2;  // 0..4 (0=linear, 1=8pt, 2=16pt, 3=32pt, 4=64pt sinc)
};

struct ReplayGainInfo {
  std::optional<float> track_gain_db;
  std::optional<float> track_peak;
  std::optional<float> album_gain_db;
  std::optional<float> album_peak;
};

struct ReplayGainOptions {
  int mode = 0;            // 0 = off, 1 = track, 2 = album
  float preamp_db = 0.0f;  // -96.0 .. +96.0 dB
};

struct TrackRef {
  std::uint64_t id = 0;
  std::filesystem::path file;
  TimeUs begin_us = 0;
  std::optional<TimeUs> end_us; // Exclusive upper bound on file timeline
};

struct PlaybackSnapshot {
  std::uint64_t generation = 0;
  std::uint64_t track_id = 0;
  AudioState state = AudioState::Idle;
  TimeUs audible_us = 0;
  std::optional<TimeUs> duration_us;
  std::chrono::steady_clock::time_point sampled_at;
  double rate = 1.0;
};

struct AudioDeviceInfo {
  int id = -1; // -1 means system default
  std::wstring name;
  std::wstring driver;
  bool is_default = false;
  bool is_wasapi = false;
  int mix_freq = 0;   // Native mix/output sample rate (Hz)
  int mix_chans = 0;  // Native mix/output channel count
  int speakers = 0;   // Number of speakers reported by BASS_GetInfo
  int latency_ms = 0; // Average output latency (ms)
  int min_buf_ms = 0; // Recommended minimum buffer length (ms)
  bool certified = false; // DSCAPS_CERTIFIED
};

constexpr int kEqBandCount = 10;
constexpr float kEqCenterFreqs[kEqBandCount] = {
    31.0f, 62.0f, 125.0f, 250.0f, 500.0f,
    1000.0f, 2000.0f, 4000.0f, 8000.0f, 16000.0f};

struct EqSettings {
  bool enabled = false;
  float preamp_db = 0.0f;          // -15.0 .. +15.0 dB
  float bands_db[kEqBandCount]{};  // -15.0 .. +15.0 dB
};

struct TrackMetadata {
  std::wstring title;
  std::wstring artist;
  std::wstring album;
  std::wstring genre;
  std::wstring comment;
  std::uint32_t year = 0;
  std::uint32_t track_number = 0;
  TimeUs duration_us = 0;
  int sample_rate = 0;
  int channels = 0;
  int bitrate_kbps = 0;
  bool has_embedded_cover = false;
  std::vector<std::pair<std::wstring, std::wstring>> extra_tags;
};

struct EmbeddedCover {
  std::vector<std::uint8_t> data;
  std::wstring mime_type;
};

} // namespace tt::audio
