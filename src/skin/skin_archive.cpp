#include "skin/skin_archive.hpp"
#include "core/text.hpp"

#include <miniz.h>

#include <algorithm>
#include <cwctype>
#include <fstream>

namespace tt::skin {

namespace detail {

static std::wstring toLowerKey(std::wstring_view str) {
  std::wstring out;
  out.reserve(str.size());
  for (wchar_t ch : str)
    out.push_back(static_cast<wchar_t>(std::towlower(ch)));
  return out;
}

static bool readFileBytes(std::filesystem::path const& path, size_t max_bytes, std::vector<std::uint8_t>& out) {
  std::error_code ec;
  auto const fsize = std::filesystem::file_size(path, ec);
  if (ec || fsize > max_bytes)
    return false;

  std::ifstream file(path, std::ios::binary);
  if (!file)
    return false;

  out.resize(static_cast<size_t>(fsize));
  if (fsize > 0)
    file.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(fsize));
  return !file.fail();
}

} // namespace detail

std::optional<std::wstring> SkinArchive::sanitizeRelativePath(std::wstring_view raw_path) {
  if (raw_path.empty())
    return std::nullopt;
  for (wchar_t ch : raw_path) {
    if (ch == L'\0' || ch == L':')
      return std::nullopt;
  }
  if (raw_path.front() == L'/' || raw_path.front() == L'\\')
    return std::nullopt;

  std::wstring normalized;
  normalized.reserve(raw_path.size());
  std::vector<std::wstring> segments;
  std::wstring current;

  for (wchar_t ch : raw_path) {
    if (ch == L'/' || ch == L'\\') {
      if (current == L"..")
        return std::nullopt;
      if (!current.empty() && current != L".")
        segments.push_back(std::move(current));
      current.clear();
    } else {
      current.push_back(ch);
    }
  }
  if (current == L"..")
    return std::nullopt;
  if (!current.empty() && current != L".")
    segments.push_back(std::move(current));

  if (segments.empty())
    return std::nullopt;

  for (size_t i = 0; i < segments.size(); ++i) {
    if (i > 0)
      normalized.push_back(L'/');
    normalized.append(segments[i]);
  }
  return normalized;
}

ImageFormat SkinArchive::detectImageFormat(std::vector<std::uint8_t> const& bytes) {
  if (bytes.size() >= 2 && bytes[0] == 'B' && bytes[1] == 'M')
    return ImageFormat::Bmp;
  if (bytes.size() >= 8 &&
      bytes[0] == 0x89 && bytes[1] == 0x50 && bytes[2] == 0x4E && bytes[3] == 0x47 &&
      bytes[4] == 0x0D && bytes[5] == 0x0A && bytes[6] == 0x1A && bytes[7] == 0x0A)
    return ImageFormat::Png;
  if (bytes.size() >= 3 && bytes[0] == 0xFF && bytes[1] == 0xD8 && bytes[2] == 0xFF)
    return ImageFormat::Jpeg;
  if (bytes.size() >= 6 &&
      bytes[0] == 'G' && bytes[1] == 'I' && bytes[2] == 'F' &&
      bytes[3] == '8' && (bytes[4] == '7' || bytes[4] == '9') && bytes[5] == 'a')
    return ImageFormat::Gif;
  if (bytes.size() >= 4 && bytes[0] == 0x00 && bytes[1] == 0x00 && bytes[2] == 0x01 && bytes[3] == 0x00)
    return ImageFormat::Ico;
  if (bytes.size() >= 4 &&
      ((bytes[0] == 'I' && bytes[1] == 'I' && bytes[2] == 0x2A && bytes[3] == 0x00) ||
       (bytes[0] == 'M' && bytes[1] == 'M' && bytes[2] == 0x00 && bytes[3] == 0x2A)))
    return ImageFormat::Tiff;
  return ImageFormat::Unknown;
}

wchar_t const* SkinArchive::imageFormatName(ImageFormat fmt) {
  switch (fmt) {
    case ImageFormat::Bmp:
      return L"BMP";
    case ImageFormat::Png:
      return L"PNG";
    case ImageFormat::Jpeg:
      return L"JPEG";
    case ImageFormat::Gif:
      return L"GIF";
    case ImageFormat::Ico:
      return L"ICO";
    case ImageFormat::Tiff:
      return L"TIFF";
    case ImageFormat::Unknown:
      return L"UNKNOWN";
  }
  return L"UNKNOWN";
}

SkinArchive SkinArchive::openFromPath(
    std::filesystem::path const& path,
    ArchiveLimits const& limits,
    ArchiveReport& report) {
  std::error_code ec;
  if (std::filesystem::is_directory(path, ec))
    return openFromDirectory(path, limits, report);

  std::vector<std::uint8_t> zip_bytes;
  if (!detail::readFileBytes(path, limits.max_total_bytes, zip_bytes)) {
    report.ok = false;
    report.error = L"Failed to read skin archive or file exceeds size limit";
    return {};
  }
  return openFromZipBytes(zip_bytes.data(), zip_bytes.size(), limits, report);
}

SkinArchive SkinArchive::openFromZipBytes(
    std::uint8_t const* data,
    size_t size,
    ArchiveLimits const& limits,
    ArchiveReport& report) {
  report = {};
  if (!data || size == 0) {
    report.error = L"Empty ZIP buffer";
    return {};
  }

  mz_zip_archive zip{};
  if (!mz_zip_reader_init_mem(&zip, data, size, 0)) {
    report.error = L"Invalid ZIP archive";
    return {};
  }

  SkinArchive archive;
  mz_uint const total_entries = mz_zip_reader_get_num_files(&zip);
  if (total_entries > limits.max_file_count) {
    mz_zip_reader_end(&zip);
    report.error = L"Archive file count exceeds limit";
    return {};
  }

  size_t accumulated_bytes = 0;
  for (mz_uint i = 0; i < total_entries; ++i) {
    if (mz_zip_reader_is_file_a_directory(&zip, i))
      continue;

    mz_zip_archive_file_stat stat{};
    if (!mz_zip_reader_file_stat(&zip, i, &stat)) {
      mz_zip_reader_end(&zip);
      report.error = L"Failed to stat ZIP entry";
      return {};
    }

    auto const decoded_name = tt::core::decodeBytes(stat.m_filename);
    auto const safe_name = sanitizeRelativePath(decoded_name.text);
    if (!safe_name.has_value()) {
      report.warnings.push_back(L"Rejected unsafe path: " + decoded_name.text);
      continue;
    }

    if (stat.m_uncomp_size > limits.max_single_file_bytes) {
      mz_zip_reader_end(&zip);
      report.error = L"Archive entry exceeds single file size limit";
      return {};
    }
    if (accumulated_bytes + static_cast<size_t>(stat.m_uncomp_size) > limits.max_total_bytes) {
      mz_zip_reader_end(&zip);
      report.error = L"Archive total uncompressed size exceeds limit";
      return {};
    }

    std::vector<std::uint8_t> bytes(static_cast<size_t>(stat.m_uncomp_size));
    if (stat.m_uncomp_size > 0 && !mz_zip_reader_extract_to_mem(&zip, i, bytes.data(), bytes.size(), 0)) {
      mz_zip_reader_end(&zip);
      report.error = L"Failed to extract ZIP entry";
      return {};
    }

    accumulated_bytes += bytes.size();
    std::wstring const key = detail::toLowerKey(*safe_name);
    archive.entries.emplace(key, ArchiveEntry{*safe_name, std::move(bytes)});
  }

  mz_zip_reader_end(&zip);
  report.ok = true;
  return archive;
}

SkinArchive SkinArchive::openFromDirectory(
    std::filesystem::path const& dir,
    ArchiveLimits const& limits,
    ArchiveReport& report) {
  report = {};
  std::error_code ec;
  if (!std::filesystem::exists(dir, ec) || !std::filesystem::is_directory(dir, ec)) {
    report.error = L"Skin directory does not exist";
    return {};
  }

  SkinArchive archive;
  size_t file_count = 0;
  size_t accumulated_bytes = 0;

  for (auto const& it : std::filesystem::recursive_directory_iterator(dir, ec)) {
    if (ec) {
      report.error = L"Failed to iterate skin directory";
      return {};
    }
    if (!it.is_regular_file(ec))
      continue;

    ++file_count;
    if (file_count > limits.max_file_count) {
      report.error = L"Directory file count exceeds limit";
      return {};
    }

    auto const rel = std::filesystem::relative(it.path(), dir, ec);
    if (ec) {
      report.error = L"Failed to compute relative path";
      return {};
    }
    auto const safe_name = sanitizeRelativePath(rel.wstring());
    if (!safe_name.has_value()) {
      report.warnings.push_back(L"Rejected unsafe path: " + rel.wstring());
      continue;
    }

    std::vector<std::uint8_t> bytes;
    if (!detail::readFileBytes(it.path(), limits.max_single_file_bytes, bytes)) {
      report.error = L"Directory file exceeds single file size limit or unreadable";
      return {};
    }
    if (accumulated_bytes + bytes.size() > limits.max_total_bytes) {
      report.error = L"Directory total size exceeds limit";
      return {};
    }

    accumulated_bytes += bytes.size();
    std::wstring const key = detail::toLowerKey(*safe_name);
    archive.entries.emplace(key, ArchiveEntry{*safe_name, std::move(bytes)});
  }

  report.ok = true;
  return archive;
}

SkinArchive SkinArchive::createFromEntries(std::vector<ArchiveEntry> entries) {
  SkinArchive archive;
  for (auto& entry : entries) {
    auto const safe_name = sanitizeRelativePath(entry.name);
    if (!safe_name.has_value())
      continue;
    std::wstring const key = detail::toLowerKey(*safe_name);
    archive.entries.emplace(key, ArchiveEntry{*safe_name, std::move(entry.bytes)});
  }
  return archive;
}

bool SkinArchive::empty() const {
  return entries.empty();
}

bool SkinArchive::contains(std::wstring_view name) const {
  return find(name) != nullptr;
}

std::vector<std::uint8_t> const* SkinArchive::find(std::wstring_view name) const {
  auto const safe_name = sanitizeRelativePath(name);
  if (!safe_name.has_value())
    return nullptr;
  auto const it = entries.find(detail::toLowerKey(*safe_name));
  if (it == entries.end())
    return nullptr;
  return &it->second.bytes;
}

std::vector<std::wstring> SkinArchive::listNames() const {
  std::vector<std::wstring> names;
  names.reserve(entries.size());
  for (auto const& kv : entries)
    names.push_back(kv.second.name);
  std::sort(names.begin(), names.end());
  return names;
}

} // namespace tt::skin
