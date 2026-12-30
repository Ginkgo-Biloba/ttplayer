#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace tt::core {

// Win32 GDI CreateFontW accepts a single family name; GDI FontLink handles CJK/Hangul fallback.
inline constexpr wchar_t const* kDefaultWin32Font = L"Segoe UI";

// DirectWrite font fallback chain: UI Latin -> STXIHEI -> YaHei -> Hangul (Malgun Gothic) -> Japanese
inline constexpr wchar_t const* const kDefaultFontChain[] = {
    L"Segoe UI",
    L"STXiHei",
    L"DengXian",
    L"Microsoft YaHei UI",
    L"Malgun Gothic",
    L"Yu Gothic UI",
    L"SimSun"
};

inline constexpr std::size_t kDefaultFontChainCount =
    sizeof(kDefaultFontChain) / sizeof(kDefaultFontChain[0]);

inline std::vector<std::wstring> parseFontFamilyList(std::wstring_view csv) {
  std::vector<std::wstring> out;
  std::size_t start = 0;
  while (start <= csv.size()) {
    std::size_t comma = csv.find(L',', start);
    if (comma == std::wstring_view::npos)
      comma = csv.size();
    std::wstring_view part = csv.substr(start, comma - start);
    while (!part.empty() && (part.front() == L' ' || part.front() == L'\t' || part.front() == L'"' || part.front() == L'\''))
      part.remove_prefix(1);
    while (!part.empty() && (part.back() == L' ' || part.back() == L'\t' || part.back() == L'"' || part.back() == L'\''))
      part.remove_suffix(1);
    if (!part.empty())
      out.emplace_back(part);
    if (comma == csv.size())
      break;
    start = comma + 1;
  }
  return out;
}

inline std::wstring normalizeFontFamilyList(std::wstring_view csv) {
  std::vector<std::wstring> const parts = parseFontFamilyList(csv);
  if (parts.empty())
    return {};
  std::wstring out = parts[0];
  for (std::size_t i = 1; i < parts.size(); ++i) {
    out.append(L", ");
    out.append(parts[i]);
  }
  return out;
}

} // namespace tt::core
