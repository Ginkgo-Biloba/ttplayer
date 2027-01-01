#pragma once

#include "core/geometry.hpp"
#include "core/input.hpp"
#include "core/text.hpp"
#include "skin/skin_archive.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace tt::skin {

enum class DiagnosticSeverity {
  Info,
  Warn,
  Error
};

struct SkinDiagnostic {
  DiagnosticSeverity severity = DiagnosticSeverity::Info;
  std::wstring code;
  std::wstring message;
};

enum class SkinWindowKind {
  Player,
  Mini,
  Playlist,
  Lyric,
  Equalizer,
  DesktopLyricBar
};

enum class SkinControlType {
  Button,
  Slider,
  Text,
  Led,
  Visual,
  Icon,
  LyricArea,
  PlaylistArea,
  Scrollbar,
  Unknown
};

struct SkinControl {
  std::wstring tag;
  SkinControlType type = SkinControlType::Unknown;
  tt::core::CommandId command = tt::core::CommandId::None;
  tt::core::RectI bounds;
  std::wstring image;
  std::wstring bar_image;
  std::wstring thumb_image;
  std::wstring fill_image;
  std::wstring buttons_image;
  std::wstring align;
  bool vertical = false;
  std::uint32_t color = 0xFFFFFFFFU;
  std::uint32_t bkgnd = 0xFF000000U;
  std::wstring font;
  int font_size = 12;
  int frame_count = 0;
  int frame_interval = 0;
  int thumb_resize_center = 0;
  bool thumb_resize_tile = false;
};

struct SkinWindow {
  SkinWindowKind kind = SkinWindowKind::Player;
  std::wstring name;
  tt::core::RectI bounds;
  tt::core::RectI resize_rect;
  bool has_resize_rect = false;
  bool resize_tile = false;
  std::wstring image;
  int eq_interval = 0;
  std::vector<SkinControl> controls;
};

struct SkinImageAsset {
  std::wstring name;
  ImageFormat format = ImageFormat::Unknown;
  std::vector<std::uint8_t> bytes;
  bool from_fallback = false;
};

struct PlaylistColors {
  std::uint32_t text = 0xFFCCCCCCU;
  std::uint32_t hilight = 0xFFFFFFFFU;
  std::uint32_t duration = 0; // 0 = fallback to text
  std::uint32_t select_bg = 0xFF3A5A8AU;
  std::uint32_t select_text = 0xFFFFFFFFU;
  std::uint32_t bkgnd = 0xFF1A2436U;
  std::uint32_t bkgnd2 = 0xFF1F2B40U;
};

struct LyricColors {
  std::uint32_t text = 0xFFCCCCCCU;
  std::uint32_t hilight = 0xFFFFFFFFU;
  std::uint32_t bkgnd = 0xFF1A2436U;
  std::uint32_t mini_border_left_top = 0;     // 0 = fallback to text color
  std::uint32_t mini_border_right_bottom = 0; // 0 = fallback to text color
};

enum class ScopeFadeMode : int {
  Off = 0,
  Slow = 1,
  Medium = 2,
  Fast = 3,
  LEN
};

inline constexpr size_t ScopeFadeModeLen = static_cast<size_t>(ScopeFadeMode::LEN);

inline constexpr std::array<wchar_t const*, ScopeFadeModeLen> kScopeFadeLabels = {
    L"禁用",
    L"慢速",
    L"中速",
    L"快速",
};

struct VisualColors {
  std::uint32_t spectrum_peak = 0xFFFF8080U;
  std::uint32_t spectrum_top = 0xFFFF8080U;
  std::uint32_t spectrum_mid = 0xFF008000U;
  std::uint32_t spectrum_btm = 0xFF004040U;
  std::uint32_t blur_scope = 0xFF40D8F0U;
  std::uint32_t text = 0xFF345986U;
  ScopeFadeMode scope_fade = ScopeFadeMode::Medium;
};

struct SkinMetadata {
  int version = 2;
  std::wstring name;
  std::wstring author;
  std::wstring url;
  std::wstring email;
  std::uint32_t transparent_color = 0xFFFF00FFU;
  tt::core::TextEncoding xml_encoding = tt::core::TextEncoding::Utf8;
};

struct SkinModel {
  bool valid = false;
  SkinMetadata metadata;
  PlaylistColors playlist_colors;
  LyricColors lyric_colors;
  VisualColors visual_colors;
  std::vector<SkinWindow> windows;
  std::unordered_map<std::wstring, SkinImageAsset> images;
  std::vector<SkinDiagnostic> diagnostics;

  SkinWindow const* findWindow(SkinWindowKind kind) const;
  SkinImageAsset const* findImage(std::wstring_view name) const;
  bool hasErrors() const;
  bool hasWarnings() const;
};

class SkinLoader {
public:
  static SkinModel loadFromPath(
      std::filesystem::path const& path,
      SkinArchive const* fallback_archive = nullptr,
      ArchiveLimits const& limits = {});

  static SkinModel loadFromArchive(
      SkinArchive const& archive,
      SkinArchive const* fallback_archive = nullptr);

  static std::wstring dumpLayoutXml(SkinModel const& model);
  static std::wstring formatDiagnosticsText(SkinModel const& model);
};

} // namespace tt::skin
