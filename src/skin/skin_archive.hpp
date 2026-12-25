#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace tt::skin {

enum class ImageFormat {
  Unknown,
  Bmp,
  Png,
  Jpeg,
  Gif,
  Ico,
  Tiff
};

struct ArchiveLimits {
  size_t max_file_count = 512;
  size_t max_single_file_bytes = 16ULL * 1024ULL * 1024ULL;
  size_t max_total_bytes = 64ULL * 1024ULL * 1024ULL;
};

struct ArchiveEntry {
  std::wstring name;
  std::vector<std::uint8_t> bytes;
};

struct ArchiveReport {
  bool ok = false;
  std::vector<std::wstring> warnings;
  std::wstring error;
};

class SkinArchive {
public:
  SkinArchive() = default;

  static SkinArchive openFromPath(
      std::filesystem::path const& path,
      ArchiveLimits const& limits,
      ArchiveReport& report);

  static SkinArchive openFromZipBytes(
      std::uint8_t const* data,
      size_t size,
      ArchiveLimits const& limits,
      ArchiveReport& report);

  static SkinArchive openFromDirectory(
      std::filesystem::path const& dir,
      ArchiveLimits const& limits,
      ArchiveReport& report);

  static SkinArchive createFromEntries(std::vector<ArchiveEntry> entries);

  bool empty() const;
  bool contains(std::wstring_view name) const;
  std::vector<std::uint8_t> const* find(std::wstring_view name) const;
  std::vector<std::wstring> listNames() const;

  static std::optional<std::wstring> sanitizeRelativePath(std::wstring_view raw_path);
  static ImageFormat detectImageFormat(std::vector<std::uint8_t> const& bytes);
  static wchar_t const* imageFormatName(ImageFormat fmt);

private:
  std::unordered_map<std::wstring, ArchiveEntry> entries;
};

} // namespace tt::skin
