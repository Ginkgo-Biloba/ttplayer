#include "Player.hpp"
#include "SilentWav.hpp"

#include <algorithm>
#include <bass.h>
#include <bass_fx.h>
#include <bassmix.h>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <vector>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { std::cerr << "失败，第 " << __LINE__ << " 行，BASS=" \
  << BASS_ErrorGetCode() << '\n'; return 1; } } while (0)

namespace {
double rms(const std::vector<float> &values, std::size_t first, std::size_t stride) {
  double sum = 0;
  std::size_t count = 0;
  for (std::size_t i = first; i < values.size(); i += stride) {
    sum += static_cast<double>(values[i]) * values[i];
    ++count;
  }
  return count ? std::sqrt(sum / count) : 0;
}
}

int main(int argc, char **argv) {
  CHECK(argc == 2);
  namespace fs = std::filesystem;
  CHECK(BASS_Init(0, 44100, 0, nullptr, nullptr));
  CHECK(BASS_FX_GetVersion() != 0);

  {
    auto source = BASS_StreamCreate(44100, 1, BASS_SAMPLE_FLOAT | BASS_STREAM_DECODE,
                                    STREAMPROC_PUSH, nullptr);
    auto tempo = BASS_FX_TempoCreate(source, BASS_STREAM_DECODE | BASS_FX_FREESOURCE);
    CHECK(source && tempo);
    std::vector<float> input(44100 * 2, .1f);
    CHECK(BASS_StreamPutData(source, input.data(), input.size() * sizeof(float) |
                             BASS_STREAMPROC_END) != DWORD(-1));
    CHECK(BASS_ChannelSetAttribute(tempo, BASS_ATTRIB_TEMPO, 100.f));
    std::vector<float> output(44100);
    CHECK(BASS_ChannelGetData(tempo, output.data(), output.size() * sizeof(float)) ==
          output.size() * sizeof(float));
    const auto sourcePosition = BASS_ChannelGetPosition(BASS_FX_TempoGetSource(tempo), BASS_POS_BYTE);
    CHECK(BASS_ChannelBytes2Seconds(BASS_FX_TempoGetSource(tempo), sourcePosition) > 1.7);
    CHECK(BASS_StreamFree(tempo));
  }

  {
    constexpr unsigned rate = 48000;
    constexpr unsigned frames = rate;
    auto stream = BASS_StreamCreate(rate, 2, BASS_SAMPLE_FLOAT | BASS_STREAM_DECODE,
                                    STREAMPROC_PUSH, nullptr);
    CHECK(stream);
    auto fx = BASS_ChannelSetFX(stream, BASS_FX_BFX_PEAKEQ, 0);
    CHECK(fx);
    BASS_BFX_PEAKEQ params{};
    params.lBand = 0;
    params.fBandwidth = 1.f;
    params.fCenter = 1000.f;
    params.fGain = 6.f;
    params.lChannel = BASS_BFX_CHANALL;
    CHECK(BASS_FXSetParameters(fx, &params));

    std::vector<float> input(frames * 2);
    for (unsigned i = 0; i < frames; ++i) {
      const float value = .05f * std::sin(2.0 * M_PI * 1000.0 * i / rate);
      input[i * 2] = value;
      input[i * 2 + 1] = value;
    }
    CHECK(BASS_StreamPutData(stream, input.data(), input.size() * sizeof(float) |
                             BASS_STREAMPROC_END) != DWORD(-1));
    std::vector<float> output(input.size());
    CHECK(BASS_ChannelGetData(stream, output.data(), output.size() * sizeof(float)) ==
          output.size() * sizeof(float));
    const double before = rms(input, rate / 4 * 2, 2);
    const double after = rms(output, rate / 4 * 2, 2);
    CHECK(after > before * 1.7 && after < before * 2.2);
    CHECK(BASS_StreamFree(stream));
  }

  {
    auto source = BASS_StreamCreate(44100, 6, BASS_SAMPLE_FLOAT | BASS_STREAM_DECODE,
                                    STREAMPROC_PUSH, nullptr);
    auto mixer = BASS_Mixer_StreamCreate(48000, 2,
                                         BASS_SAMPLE_FLOAT | BASS_STREAM_DECODE |
                                         BASS_MIXER_END);
    CHECK(source && mixer);
    CHECK(BASS_Mixer_StreamAddChannel(mixer, source,
                                      BASS_MIXER_CHAN_MATRIX | BASS_MIXER_CHAN_NORAMPIN));
    const float matrix[] = {
      1.f, 0.f, .70710678f, 0.f, .70710678f, 0.f,
      0.f, 1.f, .70710678f, 0.f, 0.f, .70710678f
    };
    CHECK(BASS_Mixer_ChannelSetMatrix(source, matrix));
    BASS_CHANNELINFO info{};
    CHECK(BASS_ChannelGetInfo(mixer, &info) && info.freq == 48000 && info.chans == 2);
    std::vector<float> input(4410 * 6);
    input[441 * 6] = .5f;
    input[1323 * 6 + 1] = .5f;
    input[2205 * 6 + 2] = .5f;
    CHECK(BASS_StreamPutData(source, input.data(), input.size() * sizeof(float) |
                             BASS_STREAMPROC_END) != DWORD(-1));
    std::vector<float> output(4800 * 2);
    CHECK(BASS_ChannelGetData(mixer, output.data(), output.size() * sizeof(float)) ==
          output.size() * sizeof(float));
    CHECK(output[480 * 2] > .4f && std::abs(output[480 * 2 + 1]) < .01f);
    CHECK(output[1440 * 2 + 1] > .4f && std::abs(output[1440 * 2]) < .01f);
    float centerPeak = 0;
    for (int frame = 2390; frame <= 2410; ++frame)
      centerPeak = std::max(centerPeak, std::min(output[frame * 2], output[frame * 2 + 1]));
    CHECK(centerPeak > .2f);
    CHECK(BASS_StreamFree(mixer));
    CHECK(BASS_StreamFree(source));
  }

  CHECK(BASS_Free());
  const auto root = fs::absolute(argv[1]) / "audio-core.XXXXXX";
  auto name = root.string();
  CHECK(mkdtemp(name.data()));
  const auto wav = fs::path(name) / "Float32.wav";
  writeSilentWav(wav);
  {
    audio::Player player(true);
    audio::ChannelMixOptions mix;
    mix.channels = audio::OutputChannels::stereo;
    mix.resample_rate = 48000;
    mix.resample_quality = 2;
    player.setChannelMixOptions(mix);
    audio::EqualizerState eq;
    eq.enabled = true;
    eq.bands_db[5] = 3.f;
    eq.preamp_db = -3.f;
    eq.balance = .2f;
    eq.surround = 4;
    player.setEqualizer(eq);
    CHECK(player.open(wav));
    CHECK(player.state() == audio::State::playing && player.channels() == 1);
    CHECK(player.channelVolume() > .99f);
    CHECK(std::abs(player.speed() - 1.) < .0001);
    player.setSpeed(1.5);
    CHECK(std::abs(player.speed() - 1.5) < .0001);
    player.setSpeed(1.);
    CHECK(player.pause() && player.play());
    player.close();
  }
  fs::remove_all(name);
  BASS_Free();
  std::cout << "M9 音频核心测试通过\n";
}

