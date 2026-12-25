#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace tt::core {

enum class TextEncoding {
  Auto,
  Utf8,
  Utf16Le,
  Utf16Be,
  Gbk,
  Big5,
  ShiftJis
};

struct DecodedText {
  std::wstring text;
  TextEncoding detected = TextEncoding::Utf8;
  bool had_bom = false;
  bool lossy = false;
};

std::wstring utf8ToWide(std::string_view utf8);
std::string wideToUtf8(std::wstring_view wide);

// Auto-detect order: BOM -> strict CP_UTF8 -> 936 (GBK/GB18030) -> 950 (Big5) -> 932 (Shift-JIS)
DecodedText decodeBytes(std::string_view bytes, TextEncoding hint = TextEncoding::Auto);

// Lightweight i18n lookup and indexed placeholder formatting ({0}, {1}, ...)
std::wstring tr(std::wstring_view key, std::wstring_view fallback);
void setTranslationTable(std::vector<std::pair<std::wstring, std::wstring>> entries);
void clearTranslationTable();

std::wstring formatIndexed(std::wstring_view pattern, std::vector<std::wstring_view> const& args);

} // namespace tt::core
