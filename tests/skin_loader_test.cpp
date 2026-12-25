#include "core/text.hpp"
#include "skin/skin_archive.hpp"
#include "skin/skin_model.hpp"

#include <miniz.h>

#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace tt::tests {

static void check(bool cond) {
  if (!cond)
    std::exit(1);
}

static std::vector<std::uint8_t> makeBytes(std::string_view s) {
  return {s.begin(), s.end()};
}

static std::vector<std::uint8_t> makeDummyBmp() {
  return {'B', 'M', 0x10, 0x00, 0x00, 0x00};
}

static std::vector<std::uint8_t> makeDummyPng() {
  return {0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0x00};
}

static std::vector<std::uint8_t> buildZipInMemory(
    std::vector<std::pair<std::string, std::vector<std::uint8_t>>> const& files) {
  mz_zip_archive zip{};
  check(mz_zip_writer_init_heap(&zip, 0, 0) != 0);
  for (auto const& f : files) {
    check(mz_zip_writer_add_mem(&zip, f.first.c_str(), f.second.data(), f.second.size(), static_cast<mz_uint>(MZ_DEFAULT_COMPRESSION)) != 0);
  }
  void* buf = nullptr;
  size_t len = 0;
  check(mz_zip_writer_finalize_heap_archive(&zip, &buf, &len) != 0);
  std::vector<std::uint8_t> out(static_cast<std::uint8_t const*>(buf), static_cast<std::uint8_t const*>(buf) + len);
  mz_free(buf);
  mz_zip_writer_end(&zip);
  return out;
}

static void testPathSanitizationAndImageHeaders() {
  check(!tt::skin::SkinArchive::sanitizeRelativePath(L"").has_value());
  check(!tt::skin::SkinArchive::sanitizeRelativePath(L"../evil.png").has_value());
  check(!tt::skin::SkinArchive::sanitizeRelativePath(L"sub/../../evil.png").has_value());
  check(!tt::skin::SkinArchive::sanitizeRelativePath(L"/abs/path.bmp").has_value());
  check(!tt::skin::SkinArchive::sanitizeRelativePath(L"C:\\evil.bmp").has_value());

  auto const ok = tt::skin::SkinArchive::sanitizeRelativePath(L"sub\\Skin.xml");
  check(ok.has_value() && *ok == L"sub/Skin.xml");

  check(tt::skin::SkinArchive::detectImageFormat(makeDummyBmp()) == tt::skin::ImageFormat::Bmp);
  check(tt::skin::SkinArchive::detectImageFormat(makeDummyPng()) == tt::skin::ImageFormat::Png);
  check(tt::skin::SkinArchive::detectImageFormat(makeBytes("NOTIMG")) == tt::skin::ImageFormat::Unknown);
}

static void testSecurityBudgets() {
  // 1. Unsafe path inside ZIP is rejected with warning
  auto const zip_traversal = buildZipInMemory({
      {"../evil.bmp", makeDummyBmp()},
      {"Skin.xml", makeBytes("<skin version=\"2\" name=\"T\"><player_window /></skin>")}
  });
  tt::skin::ArchiveReport report;
  auto const arc1 = tt::skin::SkinArchive::openFromZipBytes(zip_traversal.data(), zip_traversal.size(), {}, report);
  check(report.ok && !report.warnings.empty());
  check(!arc1.contains(L"../evil.bmp") && arc1.contains(L"Skin.xml"));

  // 2. Exceed max_file_count
  tt::skin::ArchiveLimits tight_count;
  tight_count.max_file_count = 1;
  auto const arc2 = tt::skin::SkinArchive::openFromZipBytes(zip_traversal.data(), zip_traversal.size(), tight_count, report);
  check(!report.ok);

  // 3. Exceed max_single_file_bytes
  tt::skin::ArchiveLimits tight_single;
  tight_single.max_single_file_bytes = 8;
  auto const arc3 = tt::skin::SkinArchive::openFromZipBytes(zip_traversal.data(), zip_traversal.size(), tight_single, report);
  check(!report.ok);
}

static void testSixSyntheticSamples() {
  // Sample 1: Valid complete skin
  auto const arc_valid = tt::skin::SkinArchive::createFromEntries({
      {L"Skin.xml", makeBytes(
          "<skin version=\"2\" name=\"Sample1\" transparent_color=\"#ff00ff\">"
          "  <player_window image=\"bg.bmp\">"
          "    <play position=\"8, 10, 38, 40\" image=\"play.png\" />"
          "    <progress position=\"10, 50, 110, 60\" thumb_image=\"thumb.bmp\" />"
          "  </player_window>"
          "</skin>")},
      {L"bg.bmp", makeDummyBmp()},
      {L"play.png", makeDummyPng()},
      {L"thumb.bmp", makeDummyBmp()}
  });
  auto const m1 = tt::skin::SkinLoader::loadFromArchive(arc_valid);
  check(m1.valid && !m1.hasErrors() && !m1.hasWarnings());
  auto const* pw = m1.findWindow(tt::skin::SkinWindowKind::Player);
  check(pw && pw->controls.size() == 2);
  check(pw->controls[0].bounds.x == 8 && pw->controls[0].bounds.width == 30);
  check(pw->controls[0].command == tt::core::CommandId::Play);

  // Sample 2: Missing image without fallback -> Warning
  auto const arc_missing = tt::skin::SkinArchive::createFromEntries({
      {L"Skin.xml", makeBytes("<skin><player_window image=\"missing.bmp\" /></skin>")}
  });
  auto const m2 = tt::skin::SkinLoader::loadFromArchive(arc_missing);
  check(m2.valid && !m2.hasErrors() && m2.hasWarnings());

  // Sample 3: Missing image WITH fallback -> Resolved from fallback + Warning
  auto const fallback_arc = tt::skin::SkinArchive::createFromEntries({
      {L"missing.bmp", makeDummyBmp()}
  });
  auto const m3 = tt::skin::SkinLoader::loadFromArchive(arc_missing, &fallback_arc);
  check(m3.valid && m3.hasWarnings());
  auto const* fb_img = m3.findImage(L"missing.bmp");
  check(fb_img && fb_img->from_fallback && fb_img->format == tt::skin::ImageFormat::Bmp);

  // Sample 4: Unknown control -> Warning, still valid
  auto const arc_unknown = tt::skin::SkinArchive::createFromEntries({
      {L"Skin.xml", makeBytes("<skin><player_window><mystery_widget position=\"0,0,10,10\" /></player_window></skin>")}
  });
  auto const m4 = tt::skin::SkinLoader::loadFromArchive(arc_unknown);
  check(m4.valid && m4.hasWarnings());

  // Sample 5: GBK XML without encoding declaration
  auto const arc_gbk = tt::skin::SkinArchive::createFromEntries({
      {L"Skin.xml", makeBytes("<skin name=\"\xD6\xD0\xCE\xC4\"><player_window /></skin>")}
  });
  auto const m5 = tt::skin::SkinLoader::loadFromArchive(arc_gbk);
  check(m5.valid && m5.metadata.name == L"\u4E2D\u6587" && m5.metadata.xml_encoding == tt::core::TextEncoding::Gbk);

  // Sample 6: Broken XML -> Invalid + Error
  auto const arc_broken = tt::skin::SkinArchive::createFromEntries({
      {L"Skin.xml", makeBytes("<skin><player_window")}
  });
  auto const m6 = tt::skin::SkinLoader::loadFromArchive(arc_broken);
  check(!m6.valid && m6.hasErrors());
}

static void testRealSkins() {
  std::filesystem::path const classic = L"D:/Repository/Future/TTPlayer/Skin/Classic.skn";
  if (std::filesystem::exists(classic)) {
    auto const m = tt::skin::SkinLoader::loadFromPath(classic);
    check(m.valid && !m.hasErrors());
    check(m.findWindow(tt::skin::SkinWindowKind::Player) != nullptr);
    check(m.findWindow(tt::skin::SkinWindowKind::Playlist) != nullptr);
    check(m.findWindow(tt::skin::SkinWindowKind::Lyric) != nullptr);
    check(m.findWindow(tt::skin::SkinWindowKind::Equalizer) != nullptr);
    auto const dump = tt::skin::SkinLoader::dumpLayoutXml(m);
    check(dump.find(L"<layout_dump valid=\"true\"") != std::wstring::npos);
  }
}

} // namespace tt::tests

int main() {
  tt::tests::testPathSanitizationAndImageHeaders();
  tt::tests::testSecurityBudgets();
  tt::tests::testSixSyntheticSamples();
  tt::tests::testRealSkins();
  return 0;
}
