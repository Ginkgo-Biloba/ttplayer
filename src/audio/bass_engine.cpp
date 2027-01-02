#include "audio/bass_engine.hpp"
#include "audio/tag_reader.hpp"
#include "core/logger.hpp"
#include "core/text.hpp"

#include <bass/bass.h>
#include <bass/bass_fx.h>
#include <bass/bassmix.h>
#include <bass/basswasapi.h>

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace tt::audio {

namespace detail {

std::wstring getExeDirectory()
{
  wchar_t buf[MAX_PATH]{};
  DWORD const len = GetModuleFileNameW(nullptr, buf, MAX_PATH);
  if (len == 0 || len >= MAX_PATH)
    return {};
  std::filesystem::path p(buf);
  return p.parent_path().wstring();
}

std::wstring bassErrorMessage(int err_code)
{
  switch (err_code)
  {
    case BASS_OK: return L"OK";
    case BASS_ERROR_MEM: return L"内存不足";
    case BASS_ERROR_FILEOPEN: return L"无法打开音频文件";
    case BASS_ERROR_DRIVER: return L"音频驱动不可用";
    case BASS_ERROR_BUFLOST: return L"音频缓冲区丢失";
    case BASS_ERROR_HANDLE: return L"无效的音频句柄";
    case BASS_ERROR_FORMAT: return L"不支持的音频格式";
    case BASS_ERROR_POSITION: return L"无效的跳转位置";
    case BASS_ERROR_INIT: return L"音频设备未初始化";
    case BASS_ERROR_ALREADY: return L"音频设备已初始化";
    case BASS_ERROR_NOTAUDIO: return L"非音频文件";
    case BASS_ERROR_NOCHAN: return L"无可用通道";
    case BASS_ERROR_ILLTYPE: return L"非法参数类型";
    case BASS_ERROR_ILLPARAM: return L"非法参数";
    case BASS_ERROR_NO3D: return L"无 3D 支持";
    case BASS_ERROR_NOEAX: return L"无 EAX 支持";
    case BASS_ERROR_DEVICE: return L"无效的音频设备";
    case BASS_ERROR_NOPLAY: return L"未在播放";
    case BASS_ERROR_FREQ: return L"不支持的采样率";
    case BASS_ERROR_NOTFILE: return L"非文件流";
    case BASS_ERROR_NOHW: return L"无硬件加速";
    case BASS_ERROR_EMPTY: return L"空数据";
    case BASS_ERROR_NONET: return L"无网络连接";
    case BASS_ERROR_CREATE: return L"无法创建文件";
    case BASS_ERROR_NOFX: return L"音效不可用";
    case BASS_ERROR_NOTAVAIL: return L"请求的数据不可用";
    case BASS_ERROR_DECODE: return L"解码通道无法直接播放";
    case BASS_ERROR_DX: return L"DirectX 版本过低";
    case BASS_ERROR_TIMEOUT: return L"操作超时";
    case BASS_ERROR_FILEFORM: return L"无法识别的文件格式";
    case BASS_ERROR_SPEAKER: return L"不支持的扬声器配置";
    case BASS_ERROR_VERSION: return L"BASS 版本不匹配";
    case BASS_ERROR_CODEC: return L"缺少解码器";
    case BASS_ERROR_ENDED: return L"已到达流末尾";
    case BASS_ERROR_BUSY: return L"设备正忙";
    default: return tt::core::formatString(L"BASS 错误 (%d)", err_code);
  }
}

DWORD CALLBACK wasapiProc(void* buffer, DWORD length, void* user)
{
  auto const stream = static_cast<HSTREAM>(reinterpret_cast<std::uintptr_t>(user));
  if (!stream)
    return 0;
  DWORD const got = BASS_ChannelGetData(stream, buffer, length);
  if (got == static_cast<DWORD>(-1))
    return 0;
  return got;
}

} // namespace detail

BassEngine::BassEngine()
{
  cached_snapshot.sampled_at = std::chrono::steady_clock::now();
}

BassEngine::~BassEngine()
{
  shutdown();
}

bool BassEngine::initialize(void* notify_hwnd)
{
  if (initialized)
    return true;

  owner_hwnd = notify_hwnd;
  // Follow Windows default output device automatically when using device -1 (e.g. headphone plug/unplug).
  BASS_SetConfig(BASS_CONFIG_DEV_DEFAULT, TRUE);
  // Default BASS update period is 100 ms, which starves a 100 ms playback buffer; keep it responsive.
  BASS_SetConfig(BASS_CONFIG_UPDATEPERIOD, 50);
  if (!initOutputDevice(OutputMode::Shared, -1, 44100))
  {
    TT_LOG_ERROR(L"Failed to initialize BASS output device: %ls",
                 detail::bassErrorMessage(BASS_ErrorGetCode()).c_str());
    return false;
  }

  // Ensure bass_fx.dll is loaded
  DWORD const fx_ver = BASS_FX_GetVersion();
  TT_LOG_INFO(L"BASS initialized (version=0x%08X, fx=0x%08X)", BASS_GetVersion(), fx_ver);

  loadPlugins();

  initialized = true;
  stop_requested = false;
  worker_thread = std::thread(&BassEngine::workerLoop, this);
  return true;
}

void BassEngine::shutdown()
{
  if (!initialized)
    return;

  {
    std::lock_guard<std::mutex> lock(cmd_mutex);
    stop_requested = true;
    Command cmd;
    cmd.type = CmdType::Shutdown;
    cmd_queue.push_back(cmd);
  }
  cmd_cv.notify_all();

  if (worker_thread.joinable())
    worker_thread.join();

  freeStream();
  unloadPlugins();
  freeOutputDevice();
  initialized = false;
}

std::uint64_t BassEngine::open(TrackRef const& track, bool auto_play, bool is_auto_switch)
{
  std::uint64_t const gen = ++generation_counter;
  active_generation.store(gen, std::memory_order_release);

  {
    std::lock_guard<std::mutex> lock(state_mutex);
    cached_snapshot.generation = gen;
    cached_snapshot.track_id = track.id;
    cached_snapshot.state = AudioState::Opening;
    cached_snapshot.audible_us = 0;
    cached_snapshot.duration_us = std::nullopt;
    cached_snapshot.sampled_at = std::chrono::steady_clock::now();
  }

  Command cmd;
  cmd.type = CmdType::Open;
  cmd.generation = gen;
  cmd.track = track;
  cmd.flag = auto_play;
  cmd.flag2 = is_auto_switch;

  {
    std::lock_guard<std::mutex> lock(cmd_mutex);
    cmd_queue.push_back(std::move(cmd));
  }
  cmd_cv.notify_one();
  return gen;
}

void BassEngine::pause()
{
  Command cmd;
  cmd.type = CmdType::Pause;
  cmd.generation = active_generation.load(std::memory_order_acquire);
  {
    std::lock_guard<std::mutex> lock(cmd_mutex);
    cmd_queue.push_back(cmd);
  }
  cmd_cv.notify_one();
}

void BassEngine::resume()
{
  Command cmd;
  cmd.type = CmdType::Resume;
  cmd.generation = active_generation.load(std::memory_order_acquire);
  {
    std::lock_guard<std::mutex> lock(cmd_mutex);
    cmd_queue.push_back(cmd);
  }
  cmd_cv.notify_one();
}

void BassEngine::stop()
{
  std::uint64_t const gen = ++generation_counter;
  active_generation.store(gen, std::memory_order_release);

  Command cmd;
  cmd.type = CmdType::Stop;
  cmd.generation = gen;
  {
    std::lock_guard<std::mutex> lock(cmd_mutex);
    cmd_queue.push_back(cmd);
  }
  cmd_cv.notify_one();
}

void BassEngine::seek(TimeUs target_us)
{
  Command cmd;
  cmd.type = CmdType::Seek;
  cmd.generation = active_generation.load(std::memory_order_acquire);
  cmd.time_us = std::max<TimeUs>(0, target_us);
  {
    std::lock_guard<std::mutex> lock(cmd_mutex);
    cmd_queue.push_back(cmd);
  }
  cmd_cv.notify_one();
}

void BassEngine::setVolume(float volume_0_to_1)
{
  float const clamped = std::clamp(volume_0_to_1, 0.0f, 1.0f);
  Command cmd;
  cmd.type = CmdType::SetVolume;
  cmd.value = clamped;
  {
    std::lock_guard<std::mutex> lock(cmd_mutex);
    cmd_queue.push_back(cmd);
  }
  cmd_cv.notify_one();
}

void BassEngine::setMute(bool muted)
{
  Command cmd;
  cmd.type = CmdType::SetMute;
  cmd.flag = muted;
  {
    std::lock_guard<std::mutex> lock(cmd_mutex);
    cmd_queue.push_back(cmd);
  }
  cmd_cv.notify_one();
}

void BassEngine::setBalance(float pan_neg1_to_pos1)
{
  Command cmd;
  cmd.type = CmdType::SetBalance;
  cmd.value = std::clamp(pan_neg1_to_pos1, -1.0f, 1.0f);
  {
    std::lock_guard<std::mutex> lock(cmd_mutex);
    cmd_queue.push_back(cmd);
  }
  cmd_cv.notify_one();
}

void BassEngine::setSurround(int level_0_to_16)
{
  Command cmd;
  cmd.type = CmdType::SetSurround;
  cmd.device_id = std::clamp(level_0_to_16, 0, 16);
  {
    std::lock_guard<std::mutex> lock(cmd_mutex);
    cmd_queue.push_back(cmd);
  }
  cmd_cv.notify_one();
}

void BassEngine::setPlaybackRate(double rate)
{
  double const clamped = std::clamp(rate, 0.25, 4.0);
  Command cmd;
  cmd.type = CmdType::SetPlaybackRate;
  cmd.value = static_cast<float>(clamped);
  {
    std::lock_guard<std::mutex> lock(cmd_mutex);
    cmd_queue.push_back(cmd);
  }
  cmd_cv.notify_one();
}

void BassEngine::setEq(EqSettings const& eq)
{
  Command cmd;
  cmd.type = CmdType::SetEq;
  cmd.eq = eq;
  {
    std::lock_guard<std::mutex> lock(cmd_mutex);
    cmd_queue.push_back(cmd);
  }
  cmd_cv.notify_one();
}

void BassEngine::setChannelMixOptions(ChannelMixOptions const& opts)
{
  Command cmd;
  cmd.type = CmdType::SetChannelMixOptions;
  cmd.mix_opts = opts;
  cmd.mix_opts.resample_quality = std::clamp(cmd.mix_opts.resample_quality, 0, 4);
  {
    std::lock_guard<std::mutex> lock(cmd_mutex);
    cmd_queue.push_back(cmd);
  }
  cmd_cv.notify_one();
}

void BassEngine::setReplayGainOptions(ReplayGainOptions const& opts)
{
  Command cmd;
  cmd.type = CmdType::SetReplayGainOptions;
  cmd.rg_opts = opts;
  cmd.rg_opts.mode = std::clamp(cmd.rg_opts.mode, 0, 2);
  cmd.rg_opts.preamp_db = std::clamp(cmd.rg_opts.preamp_db, -96.0f, 96.0f);
  {
    std::lock_guard<std::mutex> lock(cmd_mutex);
    cmd_queue.push_back(cmd);
  }
  cmd_cv.notify_one();
}

void BassEngine::setBufferMs(int ms)
{
  Command cmd;
  cmd.type = CmdType::SetBufferMs;
  cmd.device_id = std::clamp(ms, 100, 5000);
  {
    std::lock_guard<std::mutex> lock(cmd_mutex);
    cmd_queue.push_back(cmd);
  }
  cmd_cv.notify_one();
}

void BassEngine::setThreadPriorityLevel(int level_0_to_5)
{
  Command cmd;
  cmd.type = CmdType::SetThreadPriority;
  cmd.device_id = std::clamp(level_0_to_5, 0, 5);
  {
    std::lock_guard<std::mutex> lock(cmd_mutex);
    cmd_queue.push_back(cmd);
  }
  cmd_cv.notify_one();
}

void BassEngine::selectDevice(OutputMode mode, int device_id)
{
  std::uint64_t const dev_gen = ++device_generation_counter;
  active_device_generation.store(dev_gen, std::memory_order_release);

  Command cmd;
  cmd.type = CmdType::SelectDevice;
  cmd.generation = dev_gen;
  cmd.mode = mode;
  cmd.device_id = device_id;
  {
    std::lock_guard<std::mutex> lock(cmd_mutex);
    cmd_queue.push_back(cmd);
  }
  cmd_cv.notify_one();
}

void BassEngine::onPowerSuspend()
{
  Command cmd;
  cmd.type = CmdType::PowerSuspend;
  {
    std::lock_guard<std::mutex> lock(cmd_mutex);
    cmd_queue.push_back(cmd);
  }
  cmd_cv.notify_one();
}

void BassEngine::onPowerResume()
{
  Command cmd;
  cmd.type = CmdType::PowerResume;
  {
    std::lock_guard<std::mutex> lock(cmd_mutex);
    cmd_queue.push_back(cmd);
  }
  cmd_cv.notify_one();
}

PlaybackSnapshot BassEngine::snapshot() const
{
  std::lock_guard<std::mutex> lock(state_mutex);
  PlaybackSnapshot snap = cached_snapshot;
  if (snap.state == AudioState::Playing)
  {
    auto const now = std::chrono::steady_clock::now();
    auto const delta = std::chrono::duration_cast<std::chrono::microseconds>(now - snap.sampled_at).count();
    if (delta > 0 && delta < 250000)
    {
      snap.audible_us += static_cast<TimeUs>(static_cast<double>(delta) * snap.rate);
      if (snap.duration_us && snap.audible_us > *snap.duration_us)
        snap.audible_us = *snap.duration_us;
    }
  }
  return snap;
}

float BassEngine::volume() const
{
  std::lock_guard<std::mutex> lock(state_mutex);
  return current_volume;
}

bool BassEngine::isMuted() const
{
  std::lock_guard<std::mutex> lock(state_mutex);
  return current_muted;
}

double BassEngine::playbackRate() const
{
  std::lock_guard<std::mutex> lock(state_mutex);
  return current_rate;
}

int BassEngine::sampleRate() const
{
  std::lock_guard<std::mutex> lock(state_mutex);
  return stream_sample_rate;
}

int BassEngine::channels() const
{
  std::lock_guard<std::mutex> lock(state_mutex);
  return stream_channels;
}

EqSettings BassEngine::eqSettings() const
{
  std::lock_guard<std::mutex> lock(state_mutex);
  return current_eq;
}

ChannelMixOptions BassEngine::channelMixOptions() const
{
  std::lock_guard<std::mutex> lock(state_mutex);
  return current_mix;
}

OutputMode BassEngine::outputMode() const
{
  std::lock_guard<std::mutex> lock(state_mutex);
  return current_mode;
}

int BassEngine::currentDeviceId() const
{
  std::lock_guard<std::mutex> lock(state_mutex);
  return current_device_id;
}

std::vector<AudioDeviceInfo> BassEngine::enumerateDevices(OutputMode mode) const
{
  std::vector<AudioDeviceInfo> devices;
  if (mode == OutputMode::Shared)
  {
    BASS_INFO binfo{};
    bool const has_binfo = (BASS_GetInfo(&binfo) != FALSE);
    DWORD const cur_dev = BASS_GetDevice();

    AudioDeviceInfo def;
    def.id = -1;
    def.name = L"默认音频设备";
    def.is_default = true;
    if (has_binfo)
    {
      def.mix_freq = static_cast<int>(binfo.freq);
      def.speakers = static_cast<int>(binfo.speakers);
      def.latency_ms = static_cast<int>(binfo.latency);
      def.min_buf_ms = static_cast<int>(binfo.minbuf);
      def.certified = (binfo.flags & DSCAPS_CERTIFIED) != 0;
    }
    devices.push_back(std::move(def));

    BASS_DEVICEINFO info{};
    for (DWORD dev = 1; BASS_GetDeviceInfo(dev, &info); ++dev)
    {
      if ((info.flags & BASS_DEVICE_ENABLED) == 0)
        continue;
      // Skip BASS's virtual "Default" entry added by BASS_CONFIG_DEV_DEFAULT (we already expose id = -1).
      if (!info.driver && (info.flags & BASS_DEVICE_DEFAULT) != 0)
        continue;
      AudioDeviceInfo item;
      item.id = static_cast<int>(dev);
      item.name = info.name ? tt::core::decodeBytes(info.name, tt::core::TextEncoding::Auto).text : L"";
      item.driver = info.driver ? tt::core::decodeBytes(info.driver, tt::core::TextEncoding::Auto).text : L"";
      item.is_default = (info.flags & BASS_DEVICE_DEFAULT) != 0;
      if (has_binfo && (dev == cur_dev || item.is_default))
      {
        item.mix_freq = static_cast<int>(binfo.freq);
        item.speakers = static_cast<int>(binfo.speakers);
        item.latency_ms = static_cast<int>(binfo.latency);
        item.min_buf_ms = static_cast<int>(binfo.minbuf);
        item.certified = (binfo.flags & DSCAPS_CERTIFIED) != 0;
      }
      devices.push_back(std::move(item));
    }
  }
  else
  {
    BASS_WASAPI_DEVICEINFO info{};
    for (DWORD dev = 0; BASS_WASAPI_GetDeviceInfo(dev, &info); ++dev)
    {
      if ((info.flags & BASS_DEVICE_ENABLED) == 0)
        continue;
      if ((info.flags & BASS_DEVICE_INPUT) != 0)
        continue;
      AudioDeviceInfo item;
      item.id = static_cast<int>(dev);
      item.name = info.name ? tt::core::decodeBytes(info.name, tt::core::TextEncoding::Auto).text : L"";
      item.driver = info.id ? tt::core::decodeBytes(info.id, tt::core::TextEncoding::Auto).text : L"";
      item.is_default = (info.flags & BASS_DEVICE_DEFAULT) != 0;
      item.is_wasapi = true;
      item.mix_freq = static_cast<int>(info.mixfreq);
      item.mix_chans = static_cast<int>(info.mixchans);
      devices.push_back(std::move(item));
    }
  }
  return devices;
}

BassEngine::MelFilterBank BassEngine::buildMelFilterBank(int sample_rate, int band_count)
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

bool BassEngine::getSpectrum(std::vector<float>& out_bins, int band_count)
{
  if (band_count <= 0)
    return false;
  out_bins.assign(static_cast<size_t>(band_count), 0.0f);

  std::lock_guard<std::mutex> lock(state_mutex);
  if (!stream_handle || cached_snapshot.state != AudioState::Playing)
    return false;

  float fft[4096]{};
  DWORD const got = BASS_ChannelGetData(stream_handle, fft, BASS_DATA_FFT8192);
  if (got == static_cast<DWORD>(-1))
    return false;

  int const sr = std::max(8000, stream_sample_rate);
  std::uint64_t const cache_key = (static_cast<std::uint64_t>(sr) << 16) | static_cast<std::uint64_t>(band_count);
  auto it = mel_cache.find(cache_key);
  if (it == mel_cache.end())
  {
    if (mel_cache.size() >= 256)
      mel_cache.clear();
    it = mel_cache.emplace(cache_key, buildMelFilterBank(sr, band_count)).first;
  }
  MelFilterBank const& bank = it->second;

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

bool BassEngine::getWaveform(std::vector<float>& out_samples, int sample_count)
{
  if (sample_count <= 0)
    return false;
  out_samples.assign(static_cast<size_t>(sample_count), 0.0f);

  std::lock_guard<std::mutex> lock(state_mutex);
  if (!stream_handle || cached_snapshot.state != AudioState::Playing)
    return false;

  int const ch = std::max(1, stream_channels);
  std::vector<float> raw(static_cast<size_t>(sample_count * ch), 0.0f);
  DWORD const bytes = static_cast<DWORD>(raw.size() * sizeof(float)) | BASS_DATA_FLOAT;
  DWORD const got = BASS_ChannelGetData(stream_handle, raw.data(), bytes);
  if (got == static_cast<DWORD>(-1))
    return false;

  int const frames_got = static_cast<int>(got / (sizeof(float) * static_cast<size_t>(ch)));
  int const count = std::min(sample_count, frames_got);
  for (int i = 0; i < count; ++i)
  {
    float sum = 0.0f;
    for (int c = 0; c < ch; ++c)
      sum += raw[static_cast<size_t>(i * ch + c)];
    out_samples[static_cast<size_t>(i)] = std::clamp(sum / static_cast<float>(ch), -1.0f, 1.0f);
  }
  return true;
}

bool BassEngine::getStereoWaveform(std::vector<float>& out_interleaved, int frame_count)
{
  if (frame_count <= 0)
    return false;
  out_interleaved.assign(static_cast<size_t>(frame_count) * 2, 0.0f);

  std::lock_guard<std::mutex> lock(state_mutex);
  if (!stream_handle || cached_snapshot.state != AudioState::Playing)
    return false;

  int const ch = std::max(1, stream_channels);
  std::vector<float> raw(static_cast<size_t>(frame_count * ch), 0.0f);
  DWORD const bytes = static_cast<DWORD>(raw.size() * sizeof(float)) | BASS_DATA_FLOAT;
  DWORD const got = BASS_ChannelGetData(stream_handle, raw.data(), bytes);
  if (got == static_cast<DWORD>(-1))
    return false;

  int const frames_got = static_cast<int>(got / (sizeof(float) * static_cast<size_t>(ch)));
  int const count = std::min(frame_count, frames_got);
  for (int i = 0; i < count; ++i)
  {
    float const left = std::clamp(raw[static_cast<size_t>(i * ch)], -1.0f, 1.0f);
    float const right = ch >= 2
                            ? std::clamp(raw[static_cast<size_t>(i * ch + 1)], -1.0f, 1.0f)
                            : left;
    out_interleaved[static_cast<size_t>(i * 2)] = left;
    out_interleaved[static_cast<size_t>(i * 2 + 1)] = right;
  }
  return true;
}

void BassEngine::setTrackEndedCallback(TrackEndedCallback cb)
{
  std::lock_guard<std::mutex> lock(cb_mutex);
  track_ended_cb = std::move(cb);
}

void BassEngine::setErrorCallback(AudioErrorCallback cb)
{
  std::lock_guard<std::mutex> lock(cb_mutex);
  error_cb = std::move(cb);
}

void BassEngine::workerLoop()
{
  while (true)
  {
    std::deque<Command> batch;
    {
      std::unique_lock<std::mutex> lock(cmd_mutex);
      cmd_cv.wait_for(lock, std::chrono::milliseconds(16), [this]() {
        return stop_requested || !cmd_queue.empty();
      });
      if (stop_requested && cmd_queue.empty())
        break;
      batch.swap(cmd_queue);
    }

    bool should_exit = false;
    for (auto const& cmd : batch)
    {
      if (cmd.type == CmdType::Shutdown)
      {
        should_exit = true;
        break;
      }
      processCommand(cmd);
    }
    if (should_exit)
      break;

    pollPlayback();
  }
}

void BassEngine::processCommand(Command const& cmd)
{
  switch (cmd.type)
  {
    case CmdType::Open:
    {
      if (cmd.generation != active_generation.load(std::memory_order_acquire))
        return;

      freeStream();
      current_track = cmd.track;

      DWORD const dec_flags = BASS_SAMPLE_FLOAT | BASS_STREAM_PRESCAN | BASS_STREAM_DECODE;
      HSTREAM h = BASS_StreamCreateFile(FALSE, cmd.track.file.c_str(), 0, 0, dec_flags);
      HSTREAM src_dec = h;
      HSTREAM mix_h = 0;
      int source_sr = 44100;
      int source_ch = 2;
      if (h)
      {
        BASS_CHANNELINFO src_info{};
        BASS_ChannelGetInfo(h, &src_info);
        source_sr = src_info.freq > 0 ? static_cast<int>(src_info.freq) : 44100;
        source_ch = src_info.chans > 0 ? static_cast<int>(src_info.chans) : 2;
      }

      int mixer_out_ch = 0;
      bool tempo_used = false;
      if (h && current_mode == OutputMode::Shared)
      {
        ChannelMixOptions mix_opts;
        {
          std::lock_guard<std::mutex> lock(state_mutex);
          mix_opts = current_mix;
        }
        int target_ch = source_ch;
        if (mix_opts.channels == OutputChannels::Mono)
          target_ch = 1;
        else if (mix_opts.channels == OutputChannels::Stereo)
          target_ch = 2;

        int const target_sr = (mix_opts.resample_rate > 0) ? mix_opts.resample_rate : source_sr;
        bool const need_mixer = (target_ch != source_ch) || (target_sr != source_sr);

        if (need_mixer)
        {
          BASS_SetConfig(BASS_CONFIG_SRC, static_cast<DWORD>(std::clamp(mix_opts.resample_quality, 0, 4)));
          HSTREAM mixer = BASS_Mixer_StreamCreate(
              static_cast<DWORD>(target_sr), static_cast<DWORD>(target_ch),
              BASS_MIXER_END | BASS_SAMPLE_FLOAT | BASS_STREAM_DECODE);
          if (mixer)
          {
            DWORD const add_flags = (target_ch != source_ch)
                ? (BASS_MIXER_CHAN_MATRIX | BASS_MIXER_CHAN_NORAMPIN)
                : BASS_MIXER_CHAN_NORAMPIN;
            if (BASS_Mixer_StreamAddChannel(mixer, h, add_flags))
            {
              BASS_ChannelSetAttribute(h, BASS_ATTRIB_SRC, static_cast<float>(std::clamp(mix_opts.resample_quality, 0, 4)));
              mix_h = mixer;
              mixer_out_ch = target_ch;
              h = mixer;
            }
            else
            {
              BASS_StreamFree(mixer);
            }
          }
        }

        HSTREAM tempo = BASS_FX_TempoCreate(h, BASS_FX_FREESOURCE);
        if (tempo)
        {
          h = tempo;
          tempo_used = true;
        }
        else
        {
          BASS_StreamFree(h);
          if (mix_h && src_dec)
            BASS_StreamFree(src_dec);
          mix_h = 0;
          mixer_out_ch = 0;
          src_dec = 0;
          h = BASS_StreamCreateFile(FALSE, cmd.track.file.c_str(), 0, 0, BASS_SAMPLE_FLOAT | BASS_STREAM_PRESCAN);
          src_dec = h;
        }
      }
      if (!h)
      {
        int const err = BASS_ErrorGetCode();
        std::wstring msg = detail::bassErrorMessage(err);
        TT_LOG_WARN(L"BASS_StreamCreateFile failed for '%ls': %ls",
                    cmd.track.file.c_str(), msg.c_str());
        {
          std::lock_guard<std::mutex> lock(state_mutex);
          cached_snapshot.generation = cmd.generation;
          cached_snapshot.track_id = cmd.track.id;
          cached_snapshot.state = AudioState::Failed;
          cached_snapshot.sampled_at = std::chrono::steady_clock::now();
        }
        AudioErrorCallback cb;
        {
          std::lock_guard<std::mutex> lock(cb_mutex);
          cb = error_cb;
        }
        if (cb)
          cb(cmd.generation, msg);
        return;
      }

      BASS_CHANNELINFO cinfo{};
      BASS_ChannelGetInfo(h, &cinfo);
      int const sr = source_sr > 0 ? source_sr : (cinfo.freq > 0 ? static_cast<int>(cinfo.freq) : 44100);
      int const ch = source_ch > 0 ? source_ch : (cinfo.chans > 0 ? static_cast<int>(cinfo.chans) : 2);

      if (current_mode == OutputMode::WasapiExclusive)
      {
        freeOutputDevice();
        if (!BASS_WASAPI_Init(
                current_device_id, sr, ch,
                BASS_WASAPI_EXCLUSIVE | BASS_WASAPI_AUTOFORMAT,
                0.05f, 0.0f, detail::wasapiProc,
                reinterpret_cast<void*>(static_cast<std::uintptr_t>(h))))
        {
          int const err = BASS_ErrorGetCode();
          std::wstring msg = L"WASAPI 独占打开失败: " + detail::bassErrorMessage(err);
          TT_LOG_WARN(L"%ls", msg.c_str());
          BASS_StreamFree(h);
          initOutputDevice(OutputMode::Shared, -1, 44100);
          {
            std::lock_guard<std::mutex> lock(state_mutex);
            current_mode = OutputMode::Shared;
            current_device_id = -1;
            cached_snapshot.state = AudioState::Failed;
          }
          AudioErrorCallback cb;
          {
            std::lock_guard<std::mutex> lock(cb_mutex);
            cb = error_cb;
          }
          if (cb)
            cb(cmd.generation, msg);
          return;
        }
        wasapi_active = true;
      }

      HSTREAM const pos_handle = (mix_h && src_dec) ? src_dec : h;
      if (cmd.track.begin_us > 0)
      {
        double const sec = static_cast<double>(cmd.track.begin_us) / 1000000.0;
        QWORD const pos = BASS_ChannelSeconds2Bytes(pos_handle, sec);
        BASS_ChannelSetPosition(pos_handle, pos, BASS_POS_BYTE);
      }

      QWORD const total_bytes = BASS_ChannelGetLength(pos_handle, BASS_POS_BYTE);
      double const total_sec = (total_bytes != static_cast<QWORD>(-1))
          ? BASS_ChannelBytes2Seconds(pos_handle, total_bytes)
          : 0.0;
      TimeUs file_dur_us = static_cast<TimeUs>(total_sec * 1000000.0);
      TimeUs track_dur_us = file_dur_us - cmd.track.begin_us;
      if (cmd.track.end_us && *cmd.track.end_us > cmd.track.begin_us)
        track_dur_us = *cmd.track.end_us - cmd.track.begin_us;
      track_dur_us = std::max<TimeUs>(0, track_dur_us);

      ReplayGainInfo const rg_info = readReplayGain(cmd.track.file);
      {
        std::lock_guard<std::mutex> lock(state_mutex);
        stream_handle = h;
        mixer_handle = mix_h;
        active_mixer_channels = mixer_out_ch;
        source_decode_handle = (mix_h && src_dec) ? src_dec : 0;
        mixer_pos_origin_us = cmd.track.begin_us;
        is_tempo_stream = tempo_used;
        stream_sample_rate = sr;
        stream_channels = ch;
        active_rg_info = rg_info;
        applyVolumeLocked();
        applyReplayGainLocked();
        applyEqLocked();
        applySurroundLocked();
        applyDownmixMatrixLocked();
        if (is_tempo_stream && std::abs(current_rate - 1.0) > 1e-4)
        {
          float const tempo_pct = static_cast<float>((current_rate - 1.0) * 100.0);
          BASS_ChannelSetAttribute(h, BASS_ATTRIB_TEMPO, tempo_pct);
        }
        else if (!wasapi_active && !is_tempo_stream && std::abs(current_rate - 1.0) > 1e-4)
        {
          BASS_ChannelSetAttribute(
              h, BASS_ATTRIB_FREQ,
              static_cast<float>(static_cast<double>(sr) * current_rate));
        }

        cached_snapshot.generation = cmd.generation;
        cached_snapshot.track_id = cmd.track.id;
        cached_snapshot.audible_us = 0;
        cached_snapshot.duration_us = track_dur_us;
        cached_snapshot.rate = current_rate;
        cached_snapshot.sampled_at = std::chrono::steady_clock::now();
      }

      BASS_ChannelSetSync(
          h, BASS_SYNC_END, 0,
          reinterpret_cast<SYNCPROC*>(&BassEngine::onBassSyncEnd),
          this);

      if (cmd.flag)
      {
        bool ok = false;
        if (wasapi_active)
          ok = (BASS_WASAPI_Start() != FALSE);
        else
          ok = (BASS_ChannelPlay(h, FALSE) != FALSE);

        std::lock_guard<std::mutex> lock(state_mutex);
        cached_snapshot.state = ok ? AudioState::Playing : AudioState::Failed;
        cached_snapshot.sampled_at = std::chrono::steady_clock::now();
      }
      else
      {
        std::lock_guard<std::mutex> lock(state_mutex);
        cached_snapshot.state = AudioState::Paused;
      }
      break;
    }

    case CmdType::Pause:
    {
      if (cmd.generation != active_generation.load(std::memory_order_acquire))
        return;
      std::lock_guard<std::mutex> lock(state_mutex);
      if (!stream_handle)
        return;
      if (wasapi_active)
        BASS_WASAPI_Stop(FALSE);
      else
        BASS_ChannelPause(stream_handle);
      updateSnapshotLocked();
      cached_snapshot.state = AudioState::Paused;
      break;
    }

    case CmdType::Resume:
    {
      if (cmd.generation != active_generation.load(std::memory_order_acquire))
        return;
      std::lock_guard<std::mutex> lock(state_mutex);
      if (!stream_handle)
        return;
      if (wasapi_active)
        BASS_WASAPI_Start();
      else
        BASS_ChannelPlay(stream_handle, FALSE);
      updateSnapshotLocked();
      cached_snapshot.state = AudioState::Playing;
      break;
    }

    case CmdType::Stop:
    {
      if (cmd.generation != active_generation.load(std::memory_order_acquire))
        return;
      freeStream();
      std::lock_guard<std::mutex> lock(state_mutex);
      cached_snapshot.generation = cmd.generation;
      cached_snapshot.state = AudioState::Idle;
      cached_snapshot.audible_us = 0;
      cached_snapshot.sampled_at = std::chrono::steady_clock::now();
      break;
    }

    case CmdType::Seek:
    {
      if (cmd.generation != active_generation.load(std::memory_order_acquire))
        return;
      std::lock_guard<std::mutex> lock(state_mutex);
      if (!stream_handle)
        return;

      TimeUs target = current_track.begin_us + cmd.time_us;
      if (current_track.end_us && target > *current_track.end_us)
        target = *current_track.end_us;
      double const sec = static_cast<double>(target) / 1000000.0;
      if (mixer_handle && source_decode_handle)
      {
        QWORD const pos = BASS_ChannelSeconds2Bytes(source_decode_handle, sec);
        BASS_Mixer_ChannelSetPosition(source_decode_handle, pos, BASS_POS_BYTE);
        BASS_ChannelSetPosition(stream_handle, 0, BASS_POS_BYTE);
        QWORD const stream_pos = BASS_ChannelGetPosition(stream_handle, BASS_POS_BYTE);
        double const stream_sec = (stream_pos != static_cast<QWORD>(-1))
            ? BASS_ChannelBytes2Seconds(stream_handle, stream_pos)
            : 0.0;
        mixer_pos_origin_us = target - static_cast<TimeUs>(stream_sec * 1000000.0);
      }
      else
      {
        QWORD const pos = BASS_ChannelSeconds2Bytes(stream_handle, sec);
        BASS_ChannelSetPosition(stream_handle, pos, BASS_POS_BYTE);
      }
      updateSnapshotLocked();
      break;
    }

    case CmdType::SetVolume:
    {
      std::lock_guard<std::mutex> lock(state_mutex);
      current_volume = cmd.value;
      applyVolumeLocked();
      break;
    }

    case CmdType::SetMute:
    {
      std::lock_guard<std::mutex> lock(state_mutex);
      current_muted = cmd.flag;
      applyVolumeLocked();
      break;
    }

    case CmdType::SetBalance:
    {
      std::lock_guard<std::mutex> lock(state_mutex);
      current_balance = cmd.value;
      if (stream_handle && !wasapi_active)
        BASS_ChannelSetAttribute(stream_handle, BASS_ATTRIB_PAN, current_balance);
      break;
    }

    case CmdType::SetSurround:
    {
      std::lock_guard<std::mutex> lock(state_mutex);
      current_surround.store(cmd.device_id, std::memory_order_release);
      applySurroundLocked();
      break;
    }

    case CmdType::SetPlaybackRate:
    {
      std::lock_guard<std::mutex> lock(state_mutex);
      current_rate = static_cast<double>(cmd.value);
      cached_snapshot.rate = current_rate;
      if (stream_handle && is_tempo_stream)
      {
        float const tempo_pct = static_cast<float>((current_rate - 1.0) * 100.0);
        BASS_ChannelSetAttribute(stream_handle, BASS_ATTRIB_TEMPO, tempo_pct);
      }
      else if (stream_handle && !wasapi_active)
      {
        BASS_ChannelSetAttribute(
            stream_handle, BASS_ATTRIB_FREQ,
            static_cast<float>(static_cast<double>(stream_sample_rate) * current_rate));
      }
      break;
    }

    case CmdType::SetEq:
    {
      std::lock_guard<std::mutex> lock(state_mutex);
      current_eq = cmd.eq;
      applyEqLocked();
      break;
    }

    case CmdType::SetChannelMixOptions:
    {
      std::lock_guard<std::mutex> lock(state_mutex);
      current_mix = cmd.mix_opts;
      BASS_SetConfig(BASS_CONFIG_SRC, static_cast<DWORD>(std::clamp(current_mix.resample_quality, 0, 4)));
      if (source_decode_handle)
        BASS_ChannelSetAttribute(source_decode_handle, BASS_ATTRIB_SRC, static_cast<float>(std::clamp(current_mix.resample_quality, 0, 4)));
      applyDownmixMatrixLocked();
      break;
    }

    case CmdType::SetReplayGainOptions:
    {
      std::lock_guard<std::mutex> lock(state_mutex);
      current_rg = cmd.rg_opts;
      applyReplayGainLocked();
      break;
    }

    case CmdType::SetBufferMs:
    {
      int const buf_ms = std::clamp(cmd.device_id, 100, 5000);
      BASS_SetConfig(BASS_CONFIG_BUFFER, static_cast<DWORD>(buf_ms));
      break;
    }

    case CmdType::SetThreadPriority:
    {
      static int const kPriorities[6] = {
          THREAD_PRIORITY_IDLE,
          THREAD_PRIORITY_BELOW_NORMAL,
          THREAD_PRIORITY_NORMAL,
          THREAD_PRIORITY_ABOVE_NORMAL,
          THREAD_PRIORITY_HIGHEST,
          THREAD_PRIORITY_TIME_CRITICAL,
      };
      int const lvl = std::clamp(cmd.device_id, 0, 5);
      SetThreadPriority(GetCurrentThread(), kPriorities[lvl]);
      break;
    }

    case CmdType::SelectDevice:
    {
      if (cmd.generation != active_device_generation.load(std::memory_order_acquire))
        return;
      freeStream();
      freeOutputDevice();
      int applied_dev = cmd.device_id;
      bool ok = true;
      if (cmd.mode == OutputMode::Shared)
      {
        ok = initOutputDevice(OutputMode::Shared, cmd.device_id, 44100);
        if (!ok && cmd.device_id != -1)
        {
          TT_LOG_WARN(L"Failed to init shared device %d, falling back to default device", cmd.device_id);
          applied_dev = -1;
          ok = initOutputDevice(OutputMode::Shared, -1, 44100);
        }
      }
      else
      {
        ok = initOutputDevice(OutputMode::Shared, -1, 44100); // Decoding handle uses no-sound or default shared
      }

      std::lock_guard<std::mutex> lock(state_mutex);
      if (ok)
      {
        current_mode = cmd.mode;
        current_device_id = applied_dev;
      }
      cached_snapshot.state = AudioState::Idle;
      cached_snapshot.audible_us = 0;
      break;
    }

    case CmdType::PowerSuspend:
    {
      std::lock_guard<std::mutex> lock(state_mutex);
      if (stream_handle && cached_snapshot.state == AudioState::Playing)
      {
        resume_after_power = true;
        if (wasapi_active)
          BASS_WASAPI_Stop(FALSE);
        else
          BASS_ChannelPause(stream_handle);
        cached_snapshot.state = AudioState::Paused;
      }
      else
      {
        resume_after_power = false;
      }
      break;
    }

    case CmdType::PowerResume:
    {
      std::lock_guard<std::mutex> lock(state_mutex);
      if (stream_handle && resume_after_power)
      {
        resume_after_power = false;
        if (wasapi_active)
          BASS_WASAPI_Start();
        else
          BASS_ChannelPlay(stream_handle, FALSE);
        cached_snapshot.state = AudioState::Playing;
        cached_snapshot.sampled_at = std::chrono::steady_clock::now();
      }
      break;
    }

    case CmdType::Shutdown:
      break;
  }
}

void BassEngine::loadPlugins()
{
  std::wstring const exe_dir = detail::getExeDirectory();
  static wchar_t const* const kPlugins[] = {
      L"bassflac.dll",
      L"bassape.dll",
      L"bassalac.dll",
      L"basswv.dll",
      L"bassopus.dll",
      L"bass_aac.dll",
  };

  for (wchar_t const* name : kPlugins)
  {
    HPLUGIN p = BASS_PluginLoad(name, 0);
    if (!p && !exe_dir.empty())
    {
      std::filesystem::path full = std::filesystem::path(exe_dir) / name;
      p = BASS_PluginLoad(full.c_str(), 0);
    }
    if (p)
    {
      plugin_handles.push_back(p);
      TT_LOG_INFO(L"Loaded BASS plugin: %ls", name);
    }
    else
    {
      TT_LOG_WARN(L"Optional BASS plugin not loaded: %ls (err=%d)", name, BASS_ErrorGetCode());
    }
  }
}

void BassEngine::unloadPlugins()
{
  for (HPLUGIN p : plugin_handles)
    BASS_PluginFree(p);
  plugin_handles.clear();
}

bool BassEngine::initOutputDevice(OutputMode /*mode*/, int device_id, int sample_rate)
{
  HWND hwnd = static_cast<HWND>(owner_hwnd);
  if (!BASS_Init(device_id, static_cast<DWORD>(sample_rate), 0, hwnd, nullptr))
  {
    if (BASS_ErrorGetCode() == BASS_ERROR_ALREADY)
      return true;
    return false;
  }
  return true;
}

void BassEngine::freeOutputDevice()
{
  if (wasapi_active)
  {
    BASS_WASAPI_Free();
    wasapi_active = false;
  }
  BASS_Free();
}

void BassEngine::freeStream()
{
  std::lock_guard<std::mutex> lock(state_mutex);
  if (wasapi_active)
  {
    BASS_WASAPI_Free();
    wasapi_active = false;
  }
  if (stream_handle)
  {
    if (surround_dsp_handle)
    {
      BASS_ChannelRemoveDSP(stream_handle, surround_dsp_handle);
      surround_dsp_handle = 0;
    }
    if (eq_fx_handle)
    {
      BASS_ChannelRemoveFX(stream_handle, eq_fx_handle);
      eq_fx_handle = 0;
    }
    BASS_StreamFree(stream_handle);
    if (mixer_handle && source_decode_handle)
      BASS_StreamFree(source_decode_handle);
    stream_handle = 0;
    mixer_handle = 0;
    active_mixer_channels = 0;
    source_decode_handle = 0;
    mixer_pos_origin_us = 0;
    is_tempo_stream = false;
  }
}

void BassEngine::applyVolumeLocked()
{
  if (!stream_handle)
    return;
  float const vol = current_muted ? 0.0f : current_volume;
  if (wasapi_active)
    BASS_WASAPI_SetVolume(BASS_WASAPI_CURVE_LINEAR, vol);
  else
  {
    BASS_ChannelSetAttribute(stream_handle, BASS_ATTRIB_VOL, vol);
    BASS_ChannelSetAttribute(stream_handle, BASS_ATTRIB_PAN, current_balance);
  }
}

void BassEngine::applyReplayGainLocked()
{
  if (!stream_handle)
    return;

  float scale = 1.0f;
  if (current_rg.mode > 0)
  {
    float tag_db = 0.0f;
    if (current_rg.mode == 2 && active_rg_info.album_gain_db)
      tag_db = *active_rg_info.album_gain_db;
    else if (active_rg_info.track_gain_db)
      tag_db = *active_rg_info.track_gain_db;
    float const total_db = std::clamp(tag_db + current_rg.preamp_db, -96.0f, 96.0f);
    scale = std::pow(10.0f, total_db / 20.0f);
  }
  BASS_ChannelSetAttribute(stream_handle, BASS_ATTRIB_VOLDSP, scale);
}

void BassEngine::applyEqLocked()
{
  if (!stream_handle)
    return;

  if (!current_eq.enabled)
  {
    if (eq_fx_handle)
    {
      BASS_ChannelRemoveFX(stream_handle, eq_fx_handle);
      eq_fx_handle = 0;
    }
    return;
  }

  if (!eq_fx_handle)
  {
    eq_fx_handle = BASS_ChannelSetFX(stream_handle, BASS_FX_BFX_PEAKEQ, 0);
    if (!eq_fx_handle)
    {
      TT_LOG_WARN(L"BASS_ChannelSetFX(BASS_FX_BFX_PEAKEQ) failed: err=%d", BASS_ErrorGetCode());
      return;
    }
  }

  float const nyquist = static_cast<float>(stream_sample_rate) * 0.5f;
  for (int i = 0; i < kEqBandCount; ++i)
  {
    BASS_BFX_PEAKEQ eq{};
    eq.lBand = i;
    eq.fBandwidth = 1.0f;
    eq.fQ = 0.0f;
    eq.fCenter = std::min(kEqCenterFreqs[i], nyquist * 0.9f);
    eq.fGain = (kEqCenterFreqs[i] < nyquist * 0.95f)
        ? std::clamp(current_eq.bands_db[i] + current_eq.preamp_db, -15.0f, 15.0f)
        : 0.0f;
    eq.lChannel = BASS_BFX_CHANALL;
    if (!BASS_FXSetParameters(eq_fx_handle, &eq))
    {
      TT_LOG_WARN(L"BASS_FXSetParameters(band=%d) failed: err=%d", i, BASS_ErrorGetCode());
    }
  }
}

void BassEngine::applySurroundLocked()
{
  if (!stream_handle)
    return;

  int const level = current_surround.load(std::memory_order_acquire);
  if (level <= 0 || stream_channels < 2)
  {
    if (surround_dsp_handle)
    {
      BASS_ChannelRemoveDSP(stream_handle, surround_dsp_handle);
      surround_dsp_handle = 0;
    }
    return;
  }

  size_t const delay_samples = static_cast<size_t>(std::max(64, stream_sample_rate * 16 / 1000));
  if (surround_delay_buf.size() != delay_samples)
  {
    surround_delay_buf.assign(delay_samples, 0.0f);
    surround_delay_pos = 0;
    surround_lp_state = 0.0f;
  }

  if (!surround_dsp_handle)
  {
    surround_dsp_handle = BASS_ChannelSetDSP(
        stream_handle,
        reinterpret_cast<DSPPROC*>(&BassEngine::onSurroundDsp),
        this,
        1);
  }
}

void __stdcall BassEngine::onSurroundDsp(
    std::uint32_t /*handle*/,
    std::uint32_t /*channel*/,
    void* buffer,
    std::uint32_t length,
    void* user)
{
  auto* self = static_cast<BassEngine*>(user);
  if (!self || !buffer || length == 0)
    return;

  int const level = self->current_surround.load(std::memory_order_acquire);
  if (level <= 0 || self->surround_delay_buf.empty())
    return;

  float const strength = static_cast<float>(level) / 16.0f;
  float const width = 1.0f + strength * 1.10f;
  float const delay_mix = strength * 0.45f;
  float const norm = 1.0f / (1.0f + strength * 0.18f);

  float* samples = static_cast<float*>(buffer);
  size_t const frames = length / (sizeof(float) * 2);
  size_t const dlen = self->surround_delay_buf.size();
  size_t dpos = self->surround_delay_pos;
  float lp = self->surround_lp_state;

  for (size_t i = 0; i < frames; ++i)
  {
    float const l = samples[i * 2];
    float const r = samples[i * 2 + 1];
    float const mid = 0.5f * (l + r);
    float const side = 0.5f * (l - r) * width;
    float const delayed = self->surround_delay_buf[dpos];
    self->surround_delay_buf[dpos] = mid;
    if (++dpos >= dlen)
      dpos = 0;

    // One-pole low-pass on the 16ms delayed mono sum (similar to classic pseudo-surround)
    lp += 0.25f * (delayed - lp);
    float const ambient = lp * delay_mix;

    samples[i * 2] = std::clamp((mid + side + ambient) * norm, -1.0f, 1.0f);
    samples[i * 2 + 1] = std::clamp((mid - side - ambient) * norm, -1.0f, 1.0f);
  }
  self->surround_delay_pos = dpos;
  self->surround_lp_state = lp;
}

void BassEngine::applyDownmixMatrixLocked()
{
  if (!mixer_handle || !source_decode_handle || active_mixer_channels <= 0)
    return;

  int const in_ch = std::clamp(stream_channels, 1, 8);
  int const out_ch = active_mixer_channels;
  if (in_ch == out_ch)
    return;

  std::vector<float> matrix(static_cast<size_t>(out_ch * in_ch), 0.0f);
  constexpr float kSqrtHalf = 0.70710678f;

  // Build standard ITU-R BS.775 stereo rows first (handles 1..8 channels).
  std::vector<float> left(static_cast<size_t>(in_ch), 0.0f);
  std::vector<float> right(static_cast<size_t>(in_ch), 0.0f);

  switch (in_ch)
  {
    case 1: // Mono
      left[0] = 1.0f;
      right[0] = 1.0f;
      break;
    case 2: // Stereo
      left[0] = 1.0f;
      right[1] = 1.0f;
      break;
    case 3: // FL, FR, FC
      left[0] = 1.0f; right[1] = 1.0f;
      left[2] = kSqrtHalf; right[2] = kSqrtHalf;
      break;
    case 4: // FL, FR, BL, BR
      left[0] = 1.0f; right[1] = 1.0f;
      left[2] = kSqrtHalf; right[3] = kSqrtHalf;
      break;
    case 5: // FL, FR, FC, BL, BR
      left[0] = 1.0f; right[1] = 1.0f;
      left[2] = kSqrtHalf; right[2] = kSqrtHalf;
      left[3] = kSqrtHalf; right[4] = kSqrtHalf;
      break;
    case 6: // FL, FR, FC, LFE, BL, BR (5.1)
      left[0] = 1.0f; right[1] = 1.0f;
      left[2] = kSqrtHalf; right[2] = kSqrtHalf;
      left[4] = kSqrtHalf; right[5] = kSqrtHalf;
      break;
    case 7: // FL, FR, FC, LFE, BC, SL, SR
      left[0] = 1.0f; right[1] = 1.0f;
      left[2] = kSqrtHalf; right[2] = kSqrtHalf;
      left[4] = 0.5f; right[4] = 0.5f;
      left[5] = kSqrtHalf; right[6] = kSqrtHalf;
      break;
    default: // 8ch: FL, FR, FC, LFE, BL, BR, SL, SR (7.1)
      left[0] = 1.0f; right[1] = 1.0f;
      left[2] = kSqrtHalf; right[2] = kSqrtHalf;
      left[4] = kSqrtHalf; right[5] = kSqrtHalf;
      left[6] = kSqrtHalf; right[7] = kSqrtHalf;
      break;
  }

  if (out_ch == 1)
  {
    float* mono = matrix.data();
    float sum = 0.0f;
    for (int i = 0; i < in_ch; ++i)
    {
      mono[i] = 0.5f * (left[i] + right[i]);
      sum += mono[i];
    }
    if (current_mix.normalize_matrix && sum > 1.0f)
    {
      for (int i = 0; i < in_ch; ++i)
        mono[i] /= sum;
    }
  }
  else if (out_ch == 2)
  {
    float* out_l = matrix.data();
    float* out_r = matrix.data() + in_ch;
    float lsum = 0.0f;
    float rsum = 0.0f;
    for (int i = 0; i < in_ch; ++i)
    {
      out_l[i] = left[i];
      out_r[i] = right[i];
      lsum += out_l[i];
      rsum += out_r[i];
    }
    if (current_mix.normalize_matrix)
    {
      float const norm = std::max(1.0f, std::max(lsum, rsum));
      for (int i = 0; i < in_ch; ++i)
      {
        out_l[i] /= norm;
        out_r[i] /= norm;
      }
    }
  }

  BASS_Mixer_ChannelSetMatrix(source_decode_handle, matrix.data());
}

void BassEngine::updateSnapshotLocked()
{
  if (!stream_handle)
    return;
  QWORD const bytes = BASS_ChannelGetPosition(stream_handle, BASS_POS_BYTE);
  if (bytes != static_cast<QWORD>(-1))
  {
    double const sec = BASS_ChannelBytes2Seconds(stream_handle, bytes);
    TimeUs const played_us = static_cast<TimeUs>(sec * 1000000.0);
    TimeUs const file_us = (mixer_handle && source_decode_handle)
        ? (mixer_pos_origin_us + played_us)
        : played_us;
    cached_snapshot.audible_us = std::max<TimeUs>(0, file_us - current_track.begin_us);
  }
  cached_snapshot.sampled_at = std::chrono::steady_clock::now();
}

void BassEngine::pollPlayback()
{
  bool ended = false;
  std::uint64_t ended_gen = 0;
  std::uint64_t ended_track = 0;

  {
    std::lock_guard<std::mutex> lock(state_mutex);
    if (!stream_handle || cached_snapshot.state != AudioState::Playing)
      return;

    updateSnapshotLocked();

    if (current_track.end_us)
    {
      TimeUs const rel_end = *current_track.end_us - current_track.begin_us;
      if (cached_snapshot.audible_us >= rel_end)
      {
        ended = true;
        ended_gen = cached_snapshot.generation;
        ended_track = cached_snapshot.track_id;
        cached_snapshot.state = AudioState::Idle;
        if (wasapi_active)
          BASS_WASAPI_Stop(FALSE);
        else
          BASS_ChannelStop(stream_handle);
      }
    }
    else if (!wasapi_active)
    {
      DWORD const active = BASS_ChannelIsActive(stream_handle);
      if (active == BASS_ACTIVE_STOPPED)
      {
        ended = true;
        ended_gen = cached_snapshot.generation;
        ended_track = cached_snapshot.track_id;
        cached_snapshot.state = AudioState::Idle;
      }
    }
  }

  if (ended && ended_gen == active_generation.load(std::memory_order_acquire))
  {
    TrackEndedCallback cb;
    {
      std::lock_guard<std::mutex> lock(cb_mutex);
      cb = track_ended_cb;
    }
    if (cb)
      cb(ended_gen, ended_track);
  }
}

void __stdcall BassEngine::onBassSyncEnd(
    std::uint32_t /*handle*/,
    std::uint32_t /*channel*/,
    std::uint32_t /*data*/,
    void* user)
{
  auto* self = static_cast<BassEngine*>(user);
  if (!self)
    return;
  // Handled cleanly in pollPlayback() on the worker thread to avoid locking inside BASS sync thread.
}

} // namespace tt::audio
