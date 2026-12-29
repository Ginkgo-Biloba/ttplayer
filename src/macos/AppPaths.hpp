#pragma once

#include <filesystem>

struct AppPaths {
  std::filesystem::path data;
  std::filesystem::path cache;
  bool portable;

  static AppPaths resolve(const std::filesystem::path &bundle,
                          const std::filesystem::path &support,
                          const std::filesystem::path &caches) {
    namespace fs = std::filesystem;
    const auto parent = bundle.parent_path();
    const auto marker = parent / "Portable.ini";
    const auto status = fs::symlink_status(marker);
    if (fs::is_regular_file(status)) {
      return {parent, parent / "Cache", true};
    }
    // 标记损坏时不能悄悄打开另一套用户数据。
    if (status.type() != fs::file_type::not_found) {
      throw fs::filesystem_error("Invalid Portable.ini", marker,
                                 std::make_error_code(std::errc::invalid_argument));
    }
    return {support / "TTPlayer", caches / "TTPlayer", false};
  }
};
