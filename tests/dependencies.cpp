#include "AudioSupport.hpp"

#include <bass.h>
#include <fileref.h>
#include <tag.h>
#include <miniz.h>
#include <pugixml.hpp>
#include <array>
#include <fstream>
#include <iostream>
#include <unistd.h>

#define REQUIRE(x) do { if (!(x)) { std::cerr << "Failed: " #x << ", BASS=" \
  << BASS_ErrorGetCode() << '\n'; return 1; } } while (0)

int main(int argc, char **argv) {
  REQUIRE(argc == 3);
  namespace fs = std::filesystem;
  auto pattern = (fs::path(argv[1]) / "deps.XXXXXX").string();
  REQUIRE(mkdtemp(pattern.data()));
  const fs::path root(pattern);
  const auto path = root / "测试 信号.wav";

  // 独立的单声道脉冲，不打开真实输出设备。
  std::ofstream wav(path, std::ios::binary);
  auto write = [&](unsigned value, int bytes) {
    for (int i = 0; i < bytes; ++i) wav.put(static_cast<char>(value >> (8 * i)));
  };
  wav << "RIFF"; write(36 + 2048, 4);
  wav << "WAVEfmt "; write(16, 4);
  write(1, 2); write(1, 2); write(44100, 4); write(88200, 4);
  write(2, 2); write(16, 2);
  wav << "data"; write(2048, 4);
  for (int i = 0; i < 1024; ++i) write(i == 64 ? 16384 : 0, 2);
  wav.close();
  {
    TagLib::FileRef file(path.c_str());
    REQUIRE(!file.isNull() && file.tag());
    file.tag()->setTitle(TagLib::String("千千静听", TagLib::String::UTF8));
    REQUIRE(file.save());
  }
  REQUIRE(audio::readTitle(path) == "千千静听");
  REQUIRE(BASS_Init(0, 44100, 0, nullptr, nullptr));
  for (auto &name : audio::loadDecoders(argv[2])) {
    std::cerr << "Failed to load " << name << '\n';
    return 1;
  }
  auto stream = BASS_StreamCreateFile(BASS_FILE_NAME, path.c_str(), 0, 0,
                                      BASS_SAMPLE_FLOAT | BASS_STREAM_DECODE);
  REQUIRE(stream);
  std::array<float, 512> pcm{};
  REQUIRE(BASS_ChannelGetData(stream, pcm.data(), sizeof(pcm)) == sizeof(pcm));
  REQUIRE(pcm[64] == 0.5f && pcm[0] == 0.0f);
  REQUIRE(BASS_StreamFree(stream));
  BASS_PluginFree(0);
  BASS_Free();

  const auto zip = root / "测试.skn";
  const std::string xml = "<skin name='简体中文'/>";
  mz_zip_archive archive{};
  REQUIRE(mz_zip_writer_init_file(&archive, zip.c_str(), 0));
  REQUIRE(mz_zip_writer_add_mem(&archive, "Skin.xml", xml.data(), xml.size(), MZ_BEST_SPEED));
  REQUIRE(mz_zip_writer_finalize_archive(&archive));
  REQUIRE(mz_zip_writer_end(&archive));
  REQUIRE(mz_zip_reader_init_file(&archive, zip.c_str(), 0));
  std::string buffer(xml.size(), 0);
  REQUIRE(mz_zip_reader_extract_file_to_mem(&archive, "skin.xml", buffer.data(), buffer.size(), 0));
  REQUIRE(mz_zip_reader_end(&archive));
  pugi::xml_document doc;
  REQUIRE(doc.load_buffer(buffer.data(), buffer.size()));
  REQUIRE(std::string(doc.child("skin").attribute("name").value()) == "简体中文");
  fs::remove_all(root);
}
