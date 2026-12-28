#include "lyrics/lrc_parser.hpp"
#include "core/text.hpp"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <string>

namespace {

int g_failures = 0;

void check(bool cond, char const* expr, int line)
{
  if (!cond)
  {
    std::fprintf(stderr, "[FAIL] line %d: %s\n", line, expr);
    ++g_failures;
  }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

void testBasicAndMetadata()
{
  std::wstring_view const lrc =
      L"[ti:测试曲目]\r\n"
      L"[ar:歌手甲]\r\n"
      L"[al:专辑乙]\r\n"
      L"[by:制作人]\r\n"
      L"[offset:250]\r\n"
      L"[00:01]第一句\n"
      L"[00:02.5]第二句\r\n"
      L"[00:03.75]第三句\r"
      L"[00:04.125]第四句\n"
      L"[00:06.000,00:08.500]范围句\n"
      L"无时间戳行应忽略\n";

  tt::lyrics::Lyrics const parsed = tt::lyrics::parseLrc(lrc);
  CHECK(parsed.title == L"测试曲目");
  CHECK(parsed.artist == L"歌手甲");
  CHECK(parsed.album == L"专辑乙");
  CHECK(parsed.author == L"制作人");
  CHECK(parsed.offset_us == 250000LL);
  CHECK(parsed.lines.size() == 5);
  CHECK(parsed.lines[0].time_us == 1000000LL);
  CHECK(parsed.lines[0].text == L"第一句");
  CHECK(parsed.lines[1].time_us == 2500000LL);
  CHECK(parsed.lines[2].time_us == 3750000LL);
  CHECK(parsed.lines[3].time_us == 4125000LL);
  CHECK(parsed.lines[4].time_us == 6000000LL);
  CHECK(parsed.lines[4].end_time_us.has_value() && *parsed.lines[4].end_time_us == 8500000LL);
}

void testCompressedLinesAndStableSort()
{
  std::wstring_view const lrc =
      L"[00:05.00][00:01.00][00:10.00]副歌重复\n"
      L"[00:05.00]同刻第二行\n"
      L"[00:03.00]主歌\n"
      L"[00:01.00]同刻首行后到\n";

  tt::lyrics::Lyrics const parsed = tt::lyrics::parseLrc(lrc);
  CHECK(parsed.lines.size() == 6);
  CHECK(parsed.lines[0].time_us == 1000000LL && parsed.lines[0].text == L"副歌重复");
  CHECK(parsed.lines[1].time_us == 1000000LL && parsed.lines[1].text == L"同刻首行后到");
  CHECK(parsed.lines[2].time_us == 3000000LL && parsed.lines[2].text == L"主歌");
  CHECK(parsed.lines[3].time_us == 5000000LL && parsed.lines[3].text == L"副歌重复");
  CHECK(parsed.lines[4].time_us == 5000000LL && parsed.lines[4].text == L"同刻第二行");
  CHECK(parsed.lines[5].time_us == 10000000LL && parsed.lines[5].text == L"副歌重复");
}

void testPlaybackQueryAndShift()
{
  std::wstring_view const lrc =
      L"[offset:500]\n"
      L"[00:02.00]A\n"
      L"[00:06.00]B\n";
  tt::lyrics::Lyrics parsed = tt::lyrics::parseLrc(lrc);

  // offset=+500ms -> lyrics appear 500ms earlier
  CHECK(!parsed.lineAt(1400000LL).has_value());
  CHECK(parsed.lineAt(1500000LL) == 0);
  CHECK(parsed.lineAt(3500000LL) == 0);
  double const p = parsed.lineProgress(0, 3500000LL);
  CHECK(p > 0.49 && p < 0.51);
  CHECK(parsed.lineAt(5500000LL) == 1);
  CHECK(parsed.lineEndUs(0) == 6000000LL);

  parsed.shiftLines(1000000LL);
  CHECK(parsed.lines[0].time_us == 3000000LL);
  CHECK(parsed.offset_us == 500000LL);
}

void testEncodingDetection()
{
  std::wstring const sample = L"[00:01.00]千千静听歌词测试\n";
  std::string const utf8 = tt::core::wideToUtf8(sample);
  std::string utf8_bom = "\xEF\xBB\xBF";
  utf8_bom += utf8;

  tt::lyrics::Lyrics const a = tt::lyrics::decodeLrcBytes(utf8_bom);
  CHECK(a.had_bom && a.lines.size() == 1 && a.lines[0].text == L"千千静听歌词测试");

  tt::lyrics::Lyrics const b = tt::lyrics::decodeLrcBytes(utf8);
  CHECK(!b.had_bom && b.lines.size() == 1 && b.lines[0].text == L"千千静听歌词测试");

  // UTF-16 LE BOM
  std::string u16;
  u16.push_back(static_cast<char>(0xFF));
  u16.push_back(static_cast<char>(0xFE));
  for (wchar_t ch : sample)
  {
    u16.push_back(static_cast<char>(ch & 0xFF));
    u16.push_back(static_cast<char>((ch >> 8) & 0xFF));
  }
  tt::lyrics::Lyrics const c = tt::lyrics::decodeLrcBytes(u16);
  CHECK(c.had_bom && c.detected_encoding == tt::core::TextEncoding::Utf16Le);
  CHECK(c.lines.size() == 1 && c.lines[0].text == L"千千静听歌词测试");
}

void benchmarkRealAndSynthetic()
{
  using Clock = std::chrono::steady_clock;

  // Synthetic compressed-line benchmark (1000 lines * 3 stamps = 3000 expanded entries)
  std::wstring synth;
  synth.reserve(64 * 1000);
  for (int i = 0; i < 1000; ++i)
  {
    wchar_t buf[128]{};
    int const m1 = (i * 2) / 60;
    int const s1 = (i * 2) % 60;
    int const m2 = (i * 2 + 120) / 60;
    int const s2 = (i * 2 + 120) % 60;
    int const m3 = (i * 2 + 240) / 60;
    int const s3 = (i * 2 + 240) % 60;
    std::swprintf(buf, 128, L"[%02d:%02d.12][%02d:%02d.34][%02d:%02d.56]合成歌词性能测试行 %d\n",
                  m1, s1, m2, s2, m3, s3, i);
    synth += buf;
  }

  auto const t0 = Clock::now();
  tt::lyrics::Lyrics const sp = tt::lyrics::parseLrc(synth);
  auto const t1 = Clock::now();
  double const synth_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
  std::printf("[BENCH] synthetic 1000x3 compressed lines -> %zu entries in %.3f ms\n", sp.lines.size(), synth_ms);
  CHECK(sp.lines.size() == 3000);

  // Real 20+ minute LRC if available
  std::filesystem::path const real_path = LR"(D:\AppData\PicPick\红太阳-2A.lrc)";
  std::error_code ec;
  if (std::filesystem::exists(real_path, ec))
  {
    bool opened = false;
    auto const r0 = Clock::now();
    tt::lyrics::Lyrics const rp = tt::lyrics::loadLrcFile(
      real_path, tt::core::TextEncoding::Auto, &opened);
    auto const r1 = Clock::now();
    double const real_ms = std::chrono::duration<double, std::milli>(r1 - r0).count();
    std::printf("[BENCH] real file -> opened=%d lines=%zu bom=%d enc=%d time=%.3f ms\n",
                opened ? 1 : 0,
                rp.lines.size(),
                rp.had_bom ? 1 : 0,
                static_cast<int>(rp.detected_encoding),
                real_ms);
    if (!rp.lines.empty())
    {
      std::printf("[BENCH] first=%s last=%s\n",
                  tt::core::wideToUtf8(tt::lyrics::formatLrcTimestamp(rp.lines.front().time_us)).c_str(),
                  tt::core::wideToUtf8(tt::lyrics::formatLrcTimestamp(rp.lines.back().time_us)).c_str());
    }
    CHECK(opened && !rp.lines.empty());
  }
}

} // namespace

int main()
{
  testBasicAndMetadata();
  testCompressedLinesAndStableSort();
  testPlaybackQueryAndShift();
  testEncodingDetection();
  benchmarkRealAndSynthetic();

  if (g_failures == 0)
  {
    std::printf("[PASS] lyrics_parser_test\n");
    return 0;
  }
  std::fprintf(stderr, "[FAIL] %d checks failed\n", g_failures);
  return 1;
}
