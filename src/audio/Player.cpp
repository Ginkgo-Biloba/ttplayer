#include "Player.hpp"
#include "AudioSupport.hpp"

#include <algorithm>
#include <array>
#include <bass.h>
#include <bass_fx.h>
#include <bassmix.h>
#include <cmath>
#include <cctype>
#include <cstdint>
#include <vector>

namespace audio {
namespace {
constexpr std::array<float, 10> kEqCenterFrequencies{
  31.f, 62.f, 125.f, 250.f, 500.f,
  1000.f, 2000.f, 4000.f, 8000.f, 16000.f
};

bool deviceError(int code) {
  return code == BASS_ERROR_START || code == BASS_ERROR_DEVICE ||
         code == BASS_ERROR_DRIVER || code == BASS_ERROR_INIT;
}

int quality(int value) {
  return std::clamp(value, 0, 4);
}

QWORD positionBytes(unsigned source, unsigned mixer) {
  if (!source) return QWORD(-1);
  return mixer ? BASS_Mixer_ChannelGetPosition(source, BASS_POS_BYTE)
               : BASS_ChannelGetPosition(source, BASS_POS_BYTE);
}

bool setPositionBytes(unsigned source, unsigned mixer, QWORD bytes) {
  if (!source || bytes == QWORD(-1)) return false;
  if (mixer) return BASS_Mixer_ChannelSetPosition(source, bytes, BASS_POS_BYTE);
  return BASS_ChannelSetPosition(source, bytes, BASS_POS_BYTE);
}

float decibelsToLinear(float db) {
  const float value = std::pow(10.f, db / 20.f);
  return std::isfinite(value) ? value : 1.f;
}
}

Player::~Player() {
  releaseOutput();
}

void Player::releaseOutput() {
  close();
  if (initialized_) BASS_Free();
  initialized_ = false;
  outputFailed_ = false;
}

bool Player::outputFailed() const {
  return outputFailed_ || (initialized_ && !silent_ && !BASS_IsStarted());
}

void Player::releaseStream(unsigned stream, unsigned source) {
  if (!stream) return;
  BASS_ChannelStop(stream);
  if (surroundDsp_) {
    BASS_ChannelRemoveDSP(stream, surroundDsp_);
    surroundDsp_ = 0;
  }
  if (preampFx_) {
    BASS_ChannelRemoveFX(stream, preampFx_);
    preampFx_ = 0;
  }
  if (eqFx_) {
    BASS_ChannelRemoveFX(stream, eqFx_);
    eqFx_ = 0;
  }
  if (stream != source) BASS_StreamFree(stream);
  if (source) BASS_StreamFree(source);
}

void Player::close() {
  releaseStream(stream_, source_);
  stream_ = 0;
  source_ = 0;
  mixer_ = 0;
  state_ = State::stopped;
  replayGainInfo_ = {};
  start_ = duration_ = 0;
  channels_ = 0;
  outputChannels_ = 0;
  outputRate_ = 0;
  title_.clear();
  format_.clear();
  surroundDelay_.clear();
  surroundDelayPosition_ = 0;
}

bool Player::open(const std::filesystem::path &file) {
  playlist::Track track;
  track.path = file;
  return open(track);
}

bool Player::createOutput(unsigned source, const BASS_CHANNELINFO &info,
                          unsigned &stream, unsigned &mixer) {
  const unsigned targetRate = mixOptions_.resample_rate > 0
    ? static_cast<unsigned>(mixOptions_.resample_rate)
    : info.freq;
  int targetChannels = static_cast<int>(info.chans);
  if (mixOptions_.channels == OutputChannels::mono) targetChannels = 1;
  if (mixOptions_.channels == OutputChannels::stereo) targetChannels = 2;
  if (targetChannels <= 0 || targetChannels > 8) return false;

  const unsigned sourceForQuality = BASS_FX_TempoGetSource(source) ?: source;
  BASS_ChannelSetAttribute(sourceForQuality, BASS_ATTRIB_SRC,
                           static_cast<float>(quality(mixOptions_.resample_quality)));
  if (info.chans == 0 || info.chans > 8) return false;
  BASS_SetConfig(BASS_CONFIG_SRC, static_cast<DWORD>(quality(mixOptions_.resample_quality)));
  const DWORD flags = BASS_SAMPLE_FLOAT | BASS_MIXER_END;
  const auto mixed = BASS_Mixer_StreamCreate(targetRate, static_cast<DWORD>(targetChannels), flags);
  if (!mixed) {
    outputFailed_ = deviceError(BASS_ErrorGetCode());
    return false;
  }
  const DWORD addFlags = targetChannels == info.chans
    ? BASS_MIXER_CHAN_NORAMPIN
    : BASS_MIXER_CHAN_MATRIX | BASS_MIXER_CHAN_NORAMPIN;
  if (!BASS_Mixer_StreamAddChannel(mixed, source, addFlags)) {
    BASS_StreamFree(mixed);
    return false;
  }
  stream = mixed;
  mixer = mixed;
  outputRate_ = targetRate;
  outputChannels_ = targetChannels;
  return true;
}

bool Player::open(const playlist::Track &track, double resumeSeconds) {
  outputFailed_ = false;
  auto source = playlist::resolve(track);
  const auto &file = source.file;
  std::error_code error;
  if (source.bytes.empty() &&
      (!file.is_absolute() || !std::filesystem::is_regular_file(file, error))) return false;

  if (!initialized_) {
    if (!silent_ && (outputDevice_ <= 0 || outputUID_.empty())) {
      outputFailed_ = true;
      return false;
    }
    BASS_SetConfig(BASS_CONFIG_FLOATDSP, 1);
    const int device = silent_ ? 0 : outputDevice_;
    if (!BASS_Init(device, 44100, 0, nullptr, nullptr)) {
      outputFailed_ = true;
      return false;
    }
    initialized_ = true;
  }

  // 枚举与初始化之间设备可能重新编号。播放前核对实际绑定，绝不改用默认输出。
  if (!silent_) {
    BASS_DEVICEINFO info{};
    if (BASS_GetDevice() != static_cast<DWORD>(outputDevice_) ||
        !BASS_GetDeviceInfo(outputDevice_, &info) || !(info.flags & BASS_DEVICE_ENABLED) ||
        !info.driver || outputUID_ != info.driver || !BASS_IsStarted()) {
      outputFailed_ = true;
      return false;
    }
  }

  const DWORD flags = BASS_SAMPLE_FLOAT | BASS_STREAM_PRESCAN | BASS_STREAM_DECODE;
  auto candidateSource = source.bytes.empty()
    ? BASS_StreamCreateFile(BASS_FILE_NAME, file.c_str(), 0, 0, flags)
    : BASS_StreamCreateFile(BASS_FILE_MEMCOPY, source.bytes.data(), 0, source.bytes.size(), flags);
  if (!candidateSource) return false;

  const ReplayGainInfo candidateGainInfo = readReplayGainInfo(source);
  const float trackGain = replayGainScale(candidateGainInfo, replayGain_.mode,
                                          replayGain_.preamp_db);
  const auto length = BASS_ChannelGetLength(candidateSource, BASS_POS_BYTE);
  const double duration = BASS_ChannelBytes2Seconds(candidateSource, length);
  BASS_CHANNELINFO info{};
  if (length == QWORD(-1) || !(duration > 0) || !std::isfinite(duration) ||
      !BASS_ChannelGetInfo(candidateSource, &info)) {
    BASS_StreamFree(candidateSource);
    return false;
  }

  const double end = source.end > 0 ? std::min(duration, source.end) : duration;
  if (source.start >= end ||
      (source.start &&
       !BASS_ChannelSetPosition(candidateSource,
                                BASS_ChannelSeconds2Bytes(candidateSource, source.start),
                                BASS_POS_BYTE)) ||
      (end < duration &&
       !BASS_ChannelSetPosition(candidateSource,
                                BASS_ChannelSeconds2Bytes(candidateSource, end),
                                BASS_POS_BYTE | BASS_POS_END))) {
    BASS_StreamFree(candidateSource);
    return false;
  }

  if (resumeSeconds > 0 && resumeSeconds < end - source.start) {
    const auto offset = BASS_ChannelSeconds2Bytes(candidateSource, source.start + resumeSeconds);
    if (!BASS_ChannelSetPosition(candidateSource, offset, BASS_POS_BYTE)) {
      BASS_ChannelSetPosition(candidateSource,
                              BASS_ChannelSeconds2Bytes(candidateSource, source.start),
                              BASS_POS_BYTE);
    }
  }

  // BASS_FX 的 Tempo 流使用时间伸缩算法，改变播放速度时保持音高不变。
  // 让 Tempo 流拥有解码源，后面的混音器、均衡器和环绕处理保持原有链路。
  auto tempoSource = BASS_FX_TempoCreate(candidateSource, BASS_STREAM_DECODE | BASS_FX_FREESOURCE);
  if (!tempoSource) {
    BASS_StreamFree(candidateSource);
    return false;
  }
  candidateSource = tempoSource;
  if (!BASS_ChannelSetAttribute(candidateSource, BASS_ATTRIB_TEMPO,
                                static_cast<float>((speed_ - 1.) * 100.)) ||
      !BASS_ChannelSetAttribute(candidateSource, BASS_ATTRIB_TEMPO_PITCH, 0.f)) {
    BASS_StreamFree(candidateSource);
    return false;
  }

  unsigned candidateStream = 0;
  unsigned candidateMixer = 0;
  if (!createOutput(candidateSource, info, candidateStream, candidateMixer)) {
    BASS_StreamFree(candidateSource);
    return false;
  }

  const float volume = scaledVolume(trackGain);
  if (!BASS_ChannelSetAttribute(candidateStream, BASS_ATTRIB_VOL, volume)) {
    if (candidateStream != candidateSource) BASS_StreamFree(candidateStream);
    BASS_StreamFree(candidateSource);
    return false;
  }

  const auto title = track.title.empty() && track.revision.empty() && !file.empty()
    ? readTitle(file)
    : track.title;
  const auto resolvedTitle = title.empty() ? track.label() : title;

  const unsigned oldStream = stream_;
  const unsigned oldSource = source_ && source_ != oldStream ? source_ : 0;
  const State oldState = state_;
  if (oldStream && oldState == State::playing) BASS_ChannelPause(oldStream);
  if (!BASS_ChannelPlay(candidateStream, false)) {
    outputFailed_ = deviceError(BASS_ErrorGetCode());
    if (oldStream && oldState == State::playing) BASS_ChannelPlay(oldStream, false);
    if (candidateStream != candidateSource) BASS_StreamFree(candidateStream);
    BASS_StreamFree(candidateSource);
    return false;
  }

  if (oldStream) releaseStream(oldStream, oldSource);
  stream_ = candidateStream;
  source_ = candidateSource;
  mixer_ = candidateMixer;
  replayGainInfo_ = candidateGainInfo;
  trackGain_ = trackGain;
  title_ = resolvedTitle;
  start_ = source.start;
  duration_ = end - start_;
  channels_ = static_cast<int>(info.chans);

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
  BASS_ChannelGetAttribute(stream_, BASS_ATTRIB_BITRATE, &kbps);
  format_ = playlist::formatInfo(format_, info.freq,
                                 std::isfinite(kbps) ? int(std::round(kbps)) : 0,
                                 channels_);
  applyEffects();
  applyMixMatrix();
  applyBalance();
  state_ = State::playing;
  return true;
}

bool Player::play() {
  if (!stream_) return false;
  if (state_ == State::stopped &&
      !setPositionBytes(source_, mixer_,
                        BASS_ChannelSeconds2Bytes(source_, start_))) return false;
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

void Player::setSpeed(double speed) {
  if (!std::isfinite(speed)) return;
  speed_ = std::clamp(speed, .25, 4.);
  if (source_) BASS_ChannelSetAttribute(source_, BASS_ATTRIB_TEMPO,
                                        static_cast<float>((speed_ - 1.) * 100.));
}

bool Player::seek(double seconds) {
  if (state_ == State::stopped || !std::isfinite(seconds)) return false;
  const auto offset = BASS_ChannelSeconds2Bytes(source_,
                                                start_ + std::clamp(seconds, 0., duration_));
  if (!setPositionBytes(source_, mixer_, offset)) return false;
  if (mixer_) BASS_ChannelSetPosition(stream_, 0, BASS_POS_BYTE);
  return true;
}

void Player::applyEffects() {
  if (!stream_) return;
  if (surroundDsp_) {
    BASS_ChannelRemoveDSP(stream_, surroundDsp_);
    surroundDsp_ = 0;
  }
  if (preampFx_) {
    BASS_ChannelRemoveFX(stream_, preampFx_);
    preampFx_ = 0;
  }
  if (eqFx_) {
    BASS_ChannelRemoveFX(stream_, eqFx_);
    eqFx_ = 0;
  }

  if (equalizer_.enabled) {
    eqFx_ = BASS_ChannelSetFX(stream_, BASS_FX_BFX_PEAKEQ, 0);
    if (eqFx_) {
      const float nyquist = static_cast<float>(outputRate_) * 0.5f;
      for (int i = 0; i < static_cast<int>(kEqCenterFrequencies.size()); ++i) {
        BASS_BFX_PEAKEQ band{};
        band.lBand = i;
        band.fBandwidth = 1.f;
        band.fQ = 0.f;
        band.fCenter = std::min(kEqCenterFrequencies[static_cast<size_t>(i)],
                               std::max(1.f, nyquist * 0.9f));
        band.fGain = kEqCenterFrequencies[static_cast<size_t>(i)] < nyquist * 0.95f
          ? std::clamp(equalizer_.bands_db[static_cast<size_t>(i)], -15.f, 15.f)
          : 0.f;
        band.lChannel = BASS_BFX_CHANALL;
        if (!BASS_FXSetParameters(eqFx_, &band)) {
          BASS_ChannelRemoveFX(stream_, eqFx_);
          eqFx_ = 0;
          break;
        }
      }
    }

    if (std::abs(equalizer_.preamp_db) > 0.0001f) {
      BASS_BFX_VOLUME preamp{};
      preamp.lChannel = 0;
      preamp.fVolume = decibelsToLinear(equalizer_.preamp_db);
      preampFx_ = BASS_ChannelSetFX(stream_, BASS_FX_BFX_VOLUME, 0);
      if (!preampFx_ || !BASS_FXSetParameters(preampFx_, &preamp)) {
        if (preampFx_) BASS_ChannelRemoveFX(stream_, preampFx_);
        preampFx_ = 0;
      }
    }
  }

  if (equalizer_.surround > 0 && outputChannels_ == 2) {
    const auto samples = std::max<std::size_t>(64, outputRate_ * 8 / 1000);
    surroundDelay_.assign(samples, 0.f);
    surroundDelayPosition_ = 0;
    surroundDsp_ = BASS_ChannelSetDSP(stream_, &Player::surroundDsp, this, 1);
  }
}

void Player::applyMixMatrix() {
  if (!mixer_ || !source_ || outputChannels_ == channels_) return;
  const int in = channels_;
  if (in < 1 || in > 8) return;

  constexpr float halfRoot = 0.70710678f;
  std::vector<float> left(static_cast<std::size_t>(in), 0.f);
  std::vector<float> right(static_cast<std::size_t>(in), 0.f);
  switch (in) {
    case 1:
      left[0] = right[0] = 1.f;
      break;
    case 2:
      left[0] = right[1] = 1.f;
      break;
    case 3:
      left[0] = 1.f; right[1] = 1.f;
      left[2] = right[2] = halfRoot;
      break;
    case 4:
      left[0] = 1.f; right[1] = 1.f;
      left[2] = right[3] = halfRoot;
      break;
    case 5:
      left[0] = 1.f; right[1] = 1.f;
      left[2] = right[2] = halfRoot;
      left[3] = right[4] = halfRoot;
      break;
    case 6:
      left[0] = 1.f; right[1] = 1.f;
      left[2] = right[2] = halfRoot;
      left[4] = right[5] = halfRoot;
      break;
    case 7:
      left[0] = 1.f; right[1] = 1.f;
      left[2] = right[2] = halfRoot;
      left[4] = right[4] = .5f;
      left[5] = right[6] = halfRoot;
      break;
    default:
      left[0] = 1.f; right[1] = 1.f;
      left[2] = right[2] = halfRoot;
      left[4] = right[5] = halfRoot;
      left[6] = right[7] = halfRoot;
      break;
  }

  std::vector<float> matrix(static_cast<std::size_t>(outputChannels_) * in, 0.f);
  if (outputChannels_ == 1) {
    float sum = 0.f;
    for (int i = 0; i < in; ++i) {
      matrix[static_cast<std::size_t>(i)] = .5f * (left[i] + right[i]);
      sum += matrix[static_cast<std::size_t>(i)];
    }
    if (mixOptions_.normalize_matrix && sum > 1.f) {
      for (int i = 0; i < in; ++i) matrix[static_cast<std::size_t>(i)] /= sum;
    }
  } else if (outputChannels_ == 2) {
    float leftSum = 0.f;
    float rightSum = 0.f;
    for (int i = 0; i < in; ++i) {
      matrix[static_cast<std::size_t>(i)] = left[i];
      matrix[static_cast<std::size_t>(in + i)] = right[i];
      leftSum += left[i];
      rightSum += right[i];
    }
    if (mixOptions_.normalize_matrix) {
      const float divisor = std::max(1.f, std::max(leftSum, rightSum));
      for (auto &value : matrix) value /= divisor;
    }
  }
  BASS_Mixer_ChannelSetMatrix(source_, matrix.data());
}

void Player::applyBalance() {
  if (stream_) BASS_ChannelSetAttribute(stream_, BASS_ATTRIB_PAN,
                                        outputChannels_ == 2 ? equalizer_.balance : 0.f);
}

void Player::setEqualizer(const EqualizerState &state) {
  equalizer_ = state;
  equalizer_.surround = std::clamp(equalizer_.surround, 0, 16);
  equalizer_.balance = std::clamp(equalizer_.balance, -1.f, 1.f);
  if (stream_) {
    applyEffects();
    applyBalance();
  }
}

void Player::setChannelMixOptions(const ChannelMixOptions &options) {
  mixOptions_ = options;
  mixOptions_.resample_quality = quality(mixOptions_.resample_quality);
}

void Player::setOutputDevice(int device, const std::string &uid) {
  releaseOutput();
  outputDevice_ = device;
  outputUID_ = uid;
}

void Player::volume(int level, bool muted) {
  gain_ = muted ? 0.f : std::clamp(level, 0, 100) / 100.f;
  if (stream_) BASS_ChannelSetAttribute(stream_, BASS_ATTRIB_VOL, scaledVolume(trackGain_));
}

void Player::setReplayGainOptions(const ReplayGainOptions &options) {
  replayGain_.mode = std::clamp(options.mode, 0, 2);
  replayGain_.preamp_db = std::clamp(options.preamp_db, -96.f, 96.f);
  trackGain_ = replayGainScale(replayGainInfo_, replayGain_.mode, replayGain_.preamp_db);
  if (stream_) BASS_ChannelSetAttribute(stream_, BASS_ATTRIB_VOL, scaledVolume(trackGain_));
}

void Player::visualSamples(std::vector<float> &samples, int frames, bool stereo) const {
  frames = std::clamp(frames, 0, 1024);
  samples.clear();
  if (!stream_ || state_ != State::playing || !outputChannels_ || !frames) return;
  float raw[1024 * 8];
  DWORD bytes = BASS_ChannelGetData(stream_, raw, BASS_DATA_FLOAT |
    static_cast<DWORD>(frames * outputChannels_ * sizeof(float)));
  if (bytes == DWORD(-1) || bytes < outputChannels_ * sizeof(float)) return;
  samples.assign(frames * (stereo ? 2 : 1), 0.f);
  frames = std::min(frames, int(bytes / sizeof(float)) / outputChannels_);
  for (int i = 0; i < frames; ++i) {
    const float *frame = raw + i * outputChannels_;
    if (stereo) {
      samples[2*i] = std::clamp(frame[0], -1.f, 1.f);
      samples[2*i+1] = std::clamp(frame[outputChannels_ > 1 ? 1 : 0], -1.f, 1.f);
    } else {
      float sum = 0;
      for (int c = 0; c < outputChannels_; ++c) sum += frame[c];
      samples[i] = std::clamp(sum / outputChannels_, -1.f, 1.f);
    }
  }
}

// 与 dev 的 FFT8192、Mel 三角滤波器和分贝映射保持一致。
Player::MelFilterBank Player::buildMelFilterBank(int sample_rate, int band_count)
{
  MelFilterBank bank;
  bank.sample_rate = sample_rate;
  bank.band_count = band_count;
  bank.bands.resize(static_cast<size_t>(band_count));

  double const nyquist = std::max(1000.0, static_cast<double>(sample_rate) * 0.5);
  double const min_freq = 20.0;
  double const max_freq = std::min(20000.0, nyquist);
  auto hzToMel = [](double hz) {
    return 2595.0 * std::log10(1.0 + hz / 700.0);
  };
  auto melToHz = [](double mel) {
    return 700.0 * (std::pow(10.0, mel / 2595.0) - 1.0);
  };
  double const mel_min = hzToMel(min_freq);
  double const mel_max = hzToMel(max_freq);

  std::vector<double> bin_pos(static_cast<size_t>(band_count + 2), 1.0);
  for (int k = 0; k < band_count + 2; ++k)
  {
    double const mel = mel_min + (mel_max - mel_min) * (static_cast<double>(k) / static_cast<double>(band_count + 1));
    double const hz = melToHz(mel);
    bin_pos[static_cast<size_t>(k)] = hz * 4096.0 / nyquist;
  }

  for (int b = 0; b < band_count; ++b)
  {
    double const left = bin_pos[static_cast<size_t>(b)];
    double const center = bin_pos[static_cast<size_t>(b + 1)];
    double const right = bin_pos[static_cast<size_t>(b + 2)];

    int const k_start = std::clamp(static_cast<int>(std::ceil(left)), 1, 4095);
    int const k_end = std::clamp(static_cast<int>(std::floor(right)), 1, 4095);

    MelBandWeights bw;
    float weight_sum = 0.0f;
    if (k_end >= k_start)
    {
      bw.start_bin = k_start;
      for (int k = k_start; k <= k_end; ++k)
      {
        double w = 0.0;
        if (static_cast<double>(k) <= center)
          w = (static_cast<double>(k) - left) / std::max(1e-6, center - left);
        else
          w = (right - static_cast<double>(k)) / std::max(1e-6, right - center);
        float const wf = static_cast<float>(std::max(0.0, w));
        bw.weights.push_back(wf);
        weight_sum += wf;
      }
    }

    if (weight_sum <= 1e-6f)
    {
      int const i0 = std::clamp(static_cast<int>(std::floor(center)), 1, 4094);
      float const frac = static_cast<float>(std::clamp(center - static_cast<double>(i0), 0.0, 1.0));
      bw.start_bin = i0;
      bw.weights = {1.0f - frac, frac};
    }
    else
    {
      float const inv = 1.0f / weight_sum;
      for (float& w : bw.weights)
        w *= inv;
    }

    bank.bands[static_cast<size_t>(b)] = std::move(bw);
  }
  return bank;
}

bool Player::visualSpectrum(std::vector<float>& out_bins, int band_count)
{
  if (band_count <= 0)
    return false;
  out_bins.assign(static_cast<size_t>(band_count), 0.0f);

  if (!stream_ || state_ != State::playing) return false;
  float fft[4096]{};
  if (BASS_ChannelGetData(stream_, fft, BASS_DATA_FFT8192) == DWORD(-1)) return false;
  int sr = std::max(8000, static_cast<int>(outputRate_));
  if (melBank_.sample_rate != sr || melBank_.band_count != band_count)
    melBank_ = buildMelFilterBank(sr, band_count);
  const auto &bank = melBank_;

  for (int b = 0; b < band_count; ++b)
  {
    MelBandWeights const& bw = bank.bands[static_cast<size_t>(b)];
    float mag = 0.0f;
    size_t const w_count = bw.weights.size();
    for (size_t j = 0; j < w_count; ++j)
      mag += fft[bw.start_bin + static_cast<int>(j)] * bw.weights[j];

    // Map linear magnitude to [-68 dB .. -2 dB] -> [0.0 .. 1.0]
    float const db = (mag > 1e-6f) ? (20.0f * std::log10(mag)) : -80.0f;
    out_bins[static_cast<size_t>(b)] = std::clamp((db + 68.0f) / 66.0f, 0.0f, 1.0f);
  }

  if (band_count >= 64)
  {
    std::vector<float> smoothed = out_bins;
    for (int b = 0; b < band_count; ++b)
    {
      float const left = (b > 0) ? out_bins[static_cast<size_t>(b - 1)] : out_bins[0];
      float const cur = out_bins[static_cast<size_t>(b)];
      float const right = (b + 1 < band_count) ? out_bins[static_cast<size_t>(b + 1)] : out_bins[static_cast<size_t>(b)];
      smoothed[static_cast<size_t>(b)] = (left + cur * 2.0f + right) * 0.25f;
    }
    out_bins.swap(smoothed);
  }
  return true;
}

float Player::channelVolume() const {
  float value = 0;
  if (stream_) BASS_ChannelGetAttribute(stream_, BASS_ATTRIB_VOL, &value);
  return value;
}

double Player::position() const {
  if (state_ == State::stopped || !source_) return 0;
  const auto bytes = positionBytes(source_, mixer_);
  if (bytes == QWORD(-1)) return 0;
  return std::clamp(BASS_ChannelBytes2Seconds(source_, bytes) - start_, 0., duration_);
}

Completion Player::pollCompletion() {
  if (state_ != State::playing || !stream_ ||
      BASS_ChannelIsActive(stream_) != BASS_ACTIVE_STOPPED) return Completion::none;
  state_ = State::stopped;
  return BASS_ErrorGetCode() == BASS_OK ? Completion::ended : Completion::failed;
}

void CALLBACK Player::surroundDsp(unsigned, unsigned, void *buffer,
                                  unsigned length, void *user) {
  auto *self = static_cast<Player *>(user);
  if (!self || !buffer || self->outputChannels_ != 2 ||
      self->surroundDelay_.empty()) return;

  const float strength = static_cast<float>(self->equalizer_.surround) / 16.f;
  const float width = 1.f + strength * .65f;
  const float delayMix = strength * .28f;
  auto *samples = static_cast<float *>(buffer);
  const std::size_t frames = length / (sizeof(float) * 2);
  const std::size_t delayLength = self->surroundDelay_.size();
  std::size_t position = self->surroundDelayPosition_;

  for (std::size_t i = 0; i < frames; ++i) {
    const float left = samples[i * 2];
    const float right = samples[i * 2 + 1];
    const float mid = .5f * (left + right);
    const float side = .5f * (left - right) * width;
    const float delayed = self->surroundDelay_[position];
    self->surroundDelay_[position] = side;
    if (++position >= delayLength) position = 0;
    samples[i * 2] = std::clamp(mid + side + delayed * delayMix, -1.f, 1.f);
    samples[i * 2 + 1] = std::clamp(mid - side - delayed * delayMix, -1.f, 1.f);
  }
  self->surroundDelayPosition_ = position;
}

float Player::scaledVolume(float trackGain) const {
  return gain_ * (replayGain_.mode > 0 ? trackGain : 1);
}
}
