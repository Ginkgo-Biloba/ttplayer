#include "core/text.hpp"

#include <windows.h>

namespace tt::core {

namespace detail {

static bool tryMultiByteToWide(UINT codepage, DWORD flags, std::string_view bytes, std::wstring& out) {
  if (bytes.empty()) {
    out.clear();
    return true;
  }
  int const needed = MultiByteToWideChar(
      codepage,
      flags,
      bytes.data(),
      static_cast<int>(bytes.size()),
      nullptr,
      0);
  if (needed <= 0)
    return false;
  out.resize(static_cast<size_t>(needed));
  int const written = MultiByteToWideChar(
      codepage,
      flags,
      bytes.data(),
      static_cast<int>(bytes.size()),
      out.data(),
      needed);
  if (written <= 0) {
    out.clear();
    return false;
  }
  return true;
}

static bool looksLikeGbkBytes(std::string_view raw) {
  bool has_gb2312_pair = false;
  size_t i = 0;
  while (i < raw.size()) {
    unsigned char const b0 = static_cast<unsigned char>(raw[i]);
    if (b0 < 0x80) {
      ++i;
      continue;
    }
    if (i + 1 >= raw.size())
      return false;
    unsigned char const b1 = static_cast<unsigned char>(raw[i + 1]);
    if (b0 >= 0x81 && b0 <= 0xFE && ((b1 >= 0x40 && b1 <= 0x7E) || (b1 >= 0x80 && b1 <= 0xFE))) {
      if (b0 >= 0xA1 && b0 <= 0xF7 && b1 >= 0xA1 && b1 <= 0xFE)
        has_gb2312_pair = true;
      i += 2;
    } else {
      return false;
    }
  }
  return has_gb2312_pair;
}

static std::wstring decodeUtf16Le(std::string_view bytes) {
  size_t const count = bytes.size() / 2;
  std::wstring result(count, L'\0');
  for (size_t i = 0; i < count; ++i) {
    auto const lo = static_cast<unsigned char>(bytes[i * 2]);
    auto const hi = static_cast<unsigned char>(bytes[i * 2 + 1]);
    result[i] = static_cast<wchar_t>(lo | (hi << 8));
  }
  return result;
}

static std::wstring decodeUtf16Be(std::string_view bytes) {
  size_t const count = bytes.size() / 2;
  std::wstring result(count, L'\0');
  for (size_t i = 0; i < count; ++i) {
    auto const hi = static_cast<unsigned char>(bytes[i * 2]);
    auto const lo = static_cast<unsigned char>(bytes[i * 2 + 1]);
    result[i] = static_cast<wchar_t>(lo | (hi << 8));
  }
  return result;
}

} // namespace detail

std::wstring utf8ToWide(std::string_view utf8) {
  std::wstring out;
  if (!detail::tryMultiByteToWide(CP_UTF8, MB_ERR_INVALID_CHARS, utf8, out))
    detail::tryMultiByteToWide(CP_UTF8, 0, utf8, out);
  return out;
}

std::string wideToUtf8(std::wstring_view wide) {
  if (wide.empty())
    return {};
  int const needed = WideCharToMultiByte(
      CP_UTF8,
      0,
      wide.data(),
      static_cast<int>(wide.size()),
      nullptr,
      0,
      nullptr,
      nullptr);
  if (needed <= 0)
    return {};
  std::string out(static_cast<size_t>(needed), '\0');
  WideCharToMultiByte(
      CP_UTF8,
      0,
      wide.data(),
      static_cast<int>(wide.size()),
      out.data(),
      needed,
      nullptr,
      nullptr);
  return out;
}

DecodedText decodeBytes(std::string_view bytes, TextEncoding hint) {
  DecodedText result;
  if (bytes.empty())
    return result;

  if (hint == TextEncoding::Auto) {
    if (bytes.size() >= 3 &&
        static_cast<unsigned char>(bytes[0]) == 0xEF &&
        static_cast<unsigned char>(bytes[1]) == 0xBB &&
        static_cast<unsigned char>(bytes[2]) == 0xBF) {
      result.had_bom = true;
      result.detected = TextEncoding::Utf8;
      result.text = utf8ToWide(bytes.substr(3));
      return result;
    }
    if (bytes.size() >= 2 &&
        static_cast<unsigned char>(bytes[0]) == 0xFF &&
        static_cast<unsigned char>(bytes[1]) == 0xFE) {
      result.had_bom = true;
      result.detected = TextEncoding::Utf16Le;
      result.text = detail::decodeUtf16Le(bytes.substr(2));
      return result;
    }
    if (bytes.size() >= 2 &&
        static_cast<unsigned char>(bytes[0]) == 0xFE &&
        static_cast<unsigned char>(bytes[1]) == 0xFF) {
      result.had_bom = true;
      result.detected = TextEncoding::Utf16Be;
      result.text = detail::decodeUtf16Be(bytes.substr(2));
      return result;
    }

    if (detail::tryMultiByteToWide(CP_UTF8, MB_ERR_INVALID_CHARS, bytes, result.text)) {
      result.detected = TextEncoding::Utf8;
      return result;
    }
    if (detail::looksLikeGbkBytes(bytes) &&
        detail::tryMultiByteToWide(936, MB_ERR_INVALID_CHARS, bytes, result.text)) {
      result.detected = TextEncoding::Gbk;
      return result;
    }
    if (detail::tryMultiByteToWide(1252, MB_ERR_INVALID_CHARS, bytes, result.text)) {
      result.detected = TextEncoding::Latin1;
      return result;
    }
    if (detail::tryMultiByteToWide(936, MB_ERR_INVALID_CHARS, bytes, result.text)) {
      result.detected = TextEncoding::Gbk;
      return result;
    }
    if (detail::tryMultiByteToWide(950, MB_ERR_INVALID_CHARS, bytes, result.text)) {
      result.detected = TextEncoding::Big5;
      return result;
    }
    if (detail::tryMultiByteToWide(932, MB_ERR_INVALID_CHARS, bytes, result.text)) {
      result.detected = TextEncoding::ShiftJis;
      return result;
    }

    result.detected = TextEncoding::Gbk;
    result.lossy = true;
    detail::tryMultiByteToWide(936, 0, bytes, result.text);
    return result;
  }

  result.detected = hint;
  switch (hint) {
    case TextEncoding::Utf8:
      if (!detail::tryMultiByteToWide(CP_UTF8, MB_ERR_INVALID_CHARS, bytes, result.text)) {
        result.lossy = true;
        detail::tryMultiByteToWide(CP_UTF8, 0, bytes, result.text);
      }
      break;
    case TextEncoding::Utf16Le:
      result.text = detail::decodeUtf16Le(bytes);
      break;
    case TextEncoding::Utf16Be:
      result.text = detail::decodeUtf16Be(bytes);
      break;
    case TextEncoding::Gbk:
      if (!detail::tryMultiByteToWide(936, MB_ERR_INVALID_CHARS, bytes, result.text)) {
        result.lossy = true;
        detail::tryMultiByteToWide(936, 0, bytes, result.text);
      }
      break;
    case TextEncoding::Big5:
      if (!detail::tryMultiByteToWide(950, MB_ERR_INVALID_CHARS, bytes, result.text)) {
        result.lossy = true;
        detail::tryMultiByteToWide(950, 0, bytes, result.text);
      }
      break;
    case TextEncoding::ShiftJis:
      if (!detail::tryMultiByteToWide(932, MB_ERR_INVALID_CHARS, bytes, result.text)) {
        result.lossy = true;
        detail::tryMultiByteToWide(932, 0, bytes, result.text);
      }
      break;
    case TextEncoding::Latin1:
      if (!detail::tryMultiByteToWide(1252, MB_ERR_INVALID_CHARS, bytes, result.text)) {
        result.lossy = true;
        detail::tryMultiByteToWide(1252, 0, bytes, result.text);
      }
      break;
    case TextEncoding::Auto:
      break;
  }
  return result;
}

std::wstring formatIndexed(std::wstring_view pattern, std::vector<std::wstring_view> const& args) {
  std::wstring out;
  out.reserve(pattern.size() + 16);
  size_t i = 0;
  while (i < pattern.size()) {
    if (pattern[i] == L'{') {
      size_t j = i + 1;
      size_t index = 0;
      bool valid = (j < pattern.size() && pattern[j] >= L'0' && pattern[j] <= L'9');
      while (j < pattern.size() && pattern[j] >= L'0' && pattern[j] <= L'9') {
        index = index * 10 + static_cast<size_t>(pattern[j] - L'0');
        ++j;
      }
      if (valid && j < pattern.size() && pattern[j] == L'}' && index < args.size()) {
        out.append(args[index]);
        i = j + 1;
        continue;
      }
    }
    out.push_back(pattern[i]);
    ++i;
  }
  return out;
}

} // namespace tt::core
