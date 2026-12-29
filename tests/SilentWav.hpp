#pragma once
#include <filesystem>
#include <fstream>

inline void writeSilentWav(const std::filesystem::path &wav) {
  std::ofstream out(wav, std::ios::binary);
  auto put = [&](int value, int n = 4) {
    for (int i = 0; i < n; ++i) out.put(char(value >> (8*i)));
  };
  out << "RIFF"; put(36 + 32000);
  out << "WAVEfmt "; put(16); put(1, 2); put(1, 2); put(8000); put(16000);
  put(2, 2); put(16, 2); out << "data"; put(32000);
  out << std::string(32000, 0);
}
