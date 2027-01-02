#include "audio/bass_engine.hpp"
#include "audio/tag_reader.hpp"
#include "playlist/cue_parser.hpp"
#include "playlist/playlist_model.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <thread>
#include <vector>

#define TT_TEST_CHECK(expr)                                                    \
  do                                                                           \
  {                                                                            \
    if (!(expr))                                                               \
    {                                                                          \
      std::fprintf(stderr, "Check failed (%s:%d): %s\n", __FILE__, __LINE__, #expr); \
      std::abort();                                                            \
    }                                                                          \
  } while (0)

namespace tt::test {

bool writeSilentWav(std::filesystem::path const& path, int sample_rate, int seconds)
{
  std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
  if (!ofs.is_open())
    return false;

  std::uint32_t const num_channels = 2;
  std::uint32_t const bits_per_sample = 16;
  std::uint32_t const byte_rate = sample_rate * num_channels * bits_per_sample / 8;
  std::uint16_t const block_align = static_cast<std::uint16_t>(num_channels * bits_per_sample / 8);
  std::uint32_t const data_size = static_cast<std::uint32_t>(sample_rate * seconds * block_align);
  std::uint32_t const chunk_size = 36 + data_size;

  ofs.write("RIFF", 4);
  ofs.write(reinterpret_cast<char const*>(&chunk_size), 4);
  ofs.write("WAVE", 4);
  ofs.write("fmt ", 4);
  std::uint32_t const fmt_size = 16;
  std::uint16_t const audio_fmt = 1;
  std::uint16_t const ch16 = static_cast<std::uint16_t>(num_channels);
  std::uint32_t const sr32 = static_cast<std::uint32_t>(sample_rate);
  std::uint16_t const bps16 = static_cast<std::uint16_t>(bits_per_sample);
  ofs.write(reinterpret_cast<char const*>(&fmt_size), 4);
  ofs.write(reinterpret_cast<char const*>(&audio_fmt), 2);
  ofs.write(reinterpret_cast<char const*>(&ch16), 2);
  ofs.write(reinterpret_cast<char const*>(&sr32), 4);
  ofs.write(reinterpret_cast<char const*>(&byte_rate), 4);
  ofs.write(reinterpret_cast<char const*>(&block_align), 2);
  ofs.write(reinterpret_cast<char const*>(&bps16), 2);
  ofs.write("data", 4);
  ofs.write(reinterpret_cast<char const*>(&data_size), 4);

  std::vector<char> zeros(data_size, 0);
  ofs.write(zeros.data(), static_cast<std::streamsize>(zeros.size()));
  return ofs.good();
}

void testCueParser()
{
  auto ts = tt::playlist::parseCueTimestamp(L"03:12:37");
  TT_TEST_CHECK(ts.has_value());
  // (3*60+12)*75+37 = 14437 frames; ceil(14437 * 1e6 / 75) = 192493334
  TT_TEST_CHECK(*ts == 192493334LL);

  std::wstring const cue =
      L"PERFORMER \"测试歌手\"\n"
      L"TITLE \"测试专辑\"\n"
      L"FILE \"album.flac\" WAVE\n"
      L"  TRACK 01 AUDIO\n"
      L"    TITLE \"第一首\"\n"
      L"    INDEX 01 00:00:00\n"
      L"  TRACK 02 AUDIO\n"
      L"    TITLE \"第二首\"\n"
      L"    INDEX 01 03:12:37\n";

  tt::playlist::CueSheet sheet;
  bool const ok = tt::playlist::parseCueText(cue, std::filesystem::path(L"D:/Music"), L"album", sheet);
  TT_TEST_CHECK(ok);
  TT_TEST_CHECK(sheet.tracks.size() == 2);
  TT_TEST_CHECK(sheet.tracks[0].title == L"第一首");
  TT_TEST_CHECK(sheet.tracks[0].begin_us == 0);
  TT_TEST_CHECK(sheet.tracks[0].end_us.has_value());
  TT_TEST_CHECK(*sheet.tracks[0].end_us == 192493334LL);
  TT_TEST_CHECK(sheet.tracks[1].begin_us == 192493334LL);
  TT_TEST_CHECK(!sheet.tracks[1].end_us.has_value());
}

void testPlaylistAndPersistence(std::filesystem::path const& work_dir, std::filesystem::path const& wav_path)
{
  tt::playlist::PlaylistManager mgr;
  auto const def_id = mgr.activePlaylistId();
  TT_TEST_CHECK(mgr.addFileWithProbe(def_id, wav_path) == 1);

  // M3U8 import with BOM, relative path & URL
  std::filesystem::path const m3u_path = work_dir / L"test_list.m3u8";
  {
    std::ofstream ofs(m3u_path, std::ios::binary | std::ios::trunc);
    ofs << "\xEF\xBB\xBF#EXTM3U\n"
        << "#EXTINF:1,测试静音轨\n"
        << "test_tone.wav\n"
        << "#EXTINF:0,在线电台\n"
        << "https://example.com/stream.mp3\n";
  }

  auto const list2_id = mgr.createPlaylist(L"导入测试");
  int const imported = mgr.importM3u8(list2_id, m3u_path);
  TT_TEST_CHECK(imported == 2);
  auto* pl2 = mgr.findPlaylist(list2_id);
  TT_TEST_CHECK(pl2 && pl2->tracks.size() == 2);
  TT_TEST_CHECK(pl2->tracks[0].available == true);
  TT_TEST_CHECK(pl2->tracks[0].title == L"测试静音轨");
  TT_TEST_CHECK(pl2->tracks[1].available == false);

  // Random shuffle bag + history
  mgr.setPlayingPlaylistId(list2_id);
  mgr.setPlayMode(tt::playlist::PlayMode::Random);
  mgr.setPlayingTrack(list2_id, 0);
  auto nxt = mgr.advanceNext(true);
  TT_TEST_CHECK(nxt.has_value() && *nxt == 1);
  auto prv = mgr.advancePrev();
  TT_TEST_CHECK(prv.has_value() && *prv == 0);

  // XML save & load round-trip
  std::filesystem::path const xml_path = work_dir / L"playlists.xml";
  TT_TEST_CHECK(mgr.saveToXml(xml_path));

  tt::playlist::PlaylistManager mgr2;
  TT_TEST_CHECK(mgr2.loadFromXml(xml_path));
  TT_TEST_CHECK(mgr2.playlists().size() == 2);
  TT_TEST_CHECK(mgr2.playMode() == tt::playlist::PlayMode::Random);
}

void testBassEngine(std::filesystem::path const& wav_path)
{
  tt::audio::TrackMetadata meta;
  TT_TEST_CHECK(tt::audio::readTrackMetadata(wav_path, meta, false));
  TT_TEST_CHECK(meta.sample_rate == 44100);
  TT_TEST_CHECK(meta.channels == 2);
  TT_TEST_CHECK(meta.duration_us >= 900000 && meta.duration_us <= 1100000);

  tt::audio::BassEngine engine;
  if (!engine.initialize())
    return; // Skip playback assertions in headless CI without audio device

  auto const devices = engine.enumerateDevices(tt::audio::OutputMode::Shared);
  TT_TEST_CHECK(!devices.empty());

  tt::audio::EqSettings eq;
  eq.enabled = true;
  eq.bands_db[0] = 3.0f;
  engine.setEq(eq);

  tt::audio::TrackRef ref;
  ref.id = 42;
  ref.file = wav_path;
  auto const gen = engine.open(ref, false);
  TT_TEST_CHECK(gen > 0);

  for (int i = 0; i < 40; ++i)
  {
    auto snap = engine.snapshot();
    if (snap.state == tt::audio::AudioState::Paused)
    {
      TT_TEST_CHECK(snap.track_id == 42);
      TT_TEST_CHECK(snap.duration_us.has_value());
      break;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  engine.stop();
  engine.shutdown();
}

} // namespace tt::test

int main()
{
  std::filesystem::path const work_dir = std::filesystem::current_path() / L"workdir" / L"test_audio_playlist";
  std::filesystem::create_directories(work_dir);

  std::filesystem::path const wav_path = work_dir / L"test_tone.wav";
  TT_TEST_CHECK(tt::test::writeSilentWav(wav_path, 44100, 1));

  tt::test::testCueParser();
  tt::test::testPlaylistAndPersistence(work_dir, wav_path);
  tt::test::testBassEngine(wav_path);

  std::printf("audio_playlist_test passed!\n");
  return 0;
}
