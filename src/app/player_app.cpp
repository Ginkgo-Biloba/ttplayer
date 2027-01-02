#include "app/player_app.hpp"
#include "app/dialogs.hpp"
#include "app/options_dialog.hpp"
#include "audio/tag_reader.hpp"
#include "core/fonts.hpp"
#include "core/logger.hpp"
#include "core/text.hpp"
#include "lyrics/lyric_loader.hpp"
#include "skin/default_skin.hpp"
#include "skin_viewer/resource_ids.hpp"
#include "win/dpi.hpp"
#include "win/file_dialog.hpp"
#include "win/theme.hpp"

#include <pugixml.hpp>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <cstdio>
#include <fstream>

namespace tt::app {

namespace detail {

constexpr UINT kTrayIconId = 1;

enum MenuCmd {
  CmdOpenFiles = 40001,
  CmdAddFiles,
  CmdAddFolder,
  CmdMinimizePlayer,
  CmdCurrentFileProperties,
  CmdPlayPause,
  CmdStop,
  CmdSeekBack5s,
  CmdSeekFwd5s,
  CmdPrev,
  CmdNext,
  CmdCloseFile,
  CmdMute,
  CmdVol100,
  CmdVol75,
  CmdVol50,
  CmdVol25,
  CmdModeSingle,
  CmdModeSingleLoop,
  CmdModeSeq,
  CmdModeLoop,
  CmdModeRandom,
  CmdFollowCursor,
  CmdAutoSwitchList,
  CmdTogglePlaylist,
  CmdToggleEqualizer,
  CmdToggleLyricsPlaceholder,
  CmdToggleMini,
  CmdRearrangeWindows,
  CmdToggleTopmost,
  CmdToggleDeskLrcMode,
  CmdLockDeskLrc,
  CmdLyricAdjustCurAdv,
  CmdLyricAdjustCurDel,
  CmdLyricAdjustAfterAdv,
  CmdLyricAdjustAfterDel,
  CmdLyricAdjustAllAdv,
  CmdLyricAdjustAllDel,
  CmdLyricAdjustAllCustom,
  CmdOptionsPlaceholder,
  CmdVisualStarfield,
  CmdVisualSpectrum,
  CmdVisualOscilloscope,
  CmdVisualAlbumCover,
  CmdVisualOff,
  CmdVisualOptions,
  CmdFullscreenLyrics,
  CmdFullscreenVisual,
  CmdFullscreenCombined,
  CmdFsLyricFadeCurrent,
  CmdFsLyricKaraoke,
  CmdFsLyricTransparent,
  CmdFsLyricAutoFont,
  CmdFsToggleDisplayMode,
  CmdFullscreenExit,
  CmdFullscreenOptions,
  CmdOpenSkinBrowse,
  CmdSkinDefaultBuiltin,
  CmdDeleteSelected,
  CmdDeleteDuplicates,
  CmdDeleteInvalid,
  CmdClearPlaylist,
  CmdImportM3u8,
  CmdExportM3u8,
  CmdSwitchListHere,
  CmdNewPlaylist,
  CmdDeletePlaylist,
  CmdSaveAllPlaylists,
  CmdRenamePlaylist,
  CmdSortPlaylistsByName,
  CmdSortByTitle,
  CmdSortByFilename,
  CmdSortByPath,
  CmdSortByAlbum,
  CmdSortByRating,
  CmdSortByFileTime,
  CmdSortByTrackNum,
  CmdSortByDuration,
  CmdSortShuffle,
  CmdRate0,
  CmdRate1,
  CmdRate2,
  CmdRate3,
  CmdRate4,
  CmdRate5,
  CmdLocatePlaying,
  CmdQuickLocate,
  CmdFindTrack,
  CmdFindNext,
  CmdFileProperties,
  CmdSelectAll,
  CmdInvertSelection,
  CmdClearSelection,
  CmdBrowseFile,
  CmdPlaySelectedTrack,
  CmdPlaylistDeleteFiles,
  CmdPlaylistTodoPlaceholder,
  CmdEqToggle,
  CmdEqReset,
  CmdEqCustom,
  CmdEqPresetBase = 40100, // 40100..40112 (13 presets)
  CmdAlphaBase = 40200,    // 40200..40205 (100/90/80/70/60/50%)
  CmdAbout = 40300,
  CmdExit,
  CmdSwitchListBase = 40500, // 40500..40999
  CmdSkinFileBase = 41000,
  CmdDeviceBase = 42000,
  CmdPlayTrackMenuBase = 20000
};

struct EqPresetEntry {
  wchar_t const* name;
  float bands[tt::audio::kEqBandCount];
};

constexpr EqPresetEntry kEqPresets[13] = {
    {L"推荐", {4.0f, 2.0f, 0.0f, -3.0f, -6.0f, -6.0f, -3.0f, 0.0f, 3.0f, 5.0f}},
    {L"流行", {3.0f, 1.0f, 0.0f, -2.0f, -4.0f, -4.0f, -2.0f, 0.0f, 1.0f, 2.0f}},
    {L"摇滚", {-2.0f, 0.0f, 2.0f, 4.0f, -2.0f, -2.0f, 0.0f, 0.0f, 4.0f, 4.0f}},
    {L"金属", {-6.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 4.0f, 0.0f, 4.0f, 0.0f}},
    {L"舞曲", {-2.0f, 3.0f, 4.0f, 1.0f, -2.0f, -2.0f, 0.0f, 0.0f, 4.0f, 4.0f}},
    {L"电子", {-6.0f, 1.0f, 4.0f, -2.0f, -2.0f, -4.0f, 0.0f, 0.0f, 6.0f, 6.0f}},
    {L"乡村", {-2.0f, 0.0f, 0.0f, 2.0f, 2.0f, 0.0f, 0.0f, 0.0f, 4.0f, 4.0f}},
    {L"爵士", {0.0f, 0.0f, 0.0f, 4.0f, 4.0f, 4.0f, 0.0f, 2.0f, 3.0f, 4.0f}},
    {L"古典", {0.0f, 8.0f, 8.0f, 4.0f, 0.0f, 0.0f, 0.0f, 0.0f, 2.0f, 2.0f}},
    {L"布鲁斯", {-2.0f, 0.0f, 2.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, -2.0f, -4.0f}},
    {L"怀旧", {-4.0f, 0.0f, 2.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, -4.0f, -6.0f}},
    {L"歌剧", {0.0f, 0.0f, 0.0f, 4.0f, 5.0f, 3.0f, 6.0f, 3.0f, 0.0f, 0.0f}},
    {L"人声", {-4.0f, 0.0f, 2.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, -4.0f, -6.0f}},
};

std::filesystem::path exeDirectory()
{
  wchar_t buf[MAX_PATH]{};
  DWORD const len = GetModuleFileNameW(nullptr, buf, MAX_PATH);
  if (len == 0 || len >= MAX_PATH)
    return std::filesystem::current_path();
  return std::filesystem::path(buf).parent_path();
}

std::wstring formatChannelLabel(int channels)
{
  if (channels == 1)
    return L"单声道";
  if (channels > 2)
    return std::to_wstring(channels) + L" 声道";
  return L"立体声";
}

std::wstring formatSampleRateKhz(int hz);

int measureVisualWidth(std::wstring_view s)
{
  int w = 0;
  for (wchar_t ch : s)
    w += (ch > 0xFF) ? 2 : 1;
  return w;
}

bool parseSidecarRect(char const* str, RECT& out_rc)
{
  if (!str || *str == '\0')
    return false;
  int l = 0, t = 0, r = 0, b = 0;
  if (sscanf_s(str, "%d,%d,%d,%d", &l, &t, &r, &b) != 4)
    return false;
  if (r <= l || b <= t)
    return false;
  out_rc = {l, t, r, b};
  return true;
}

std::string formatSidecarRect(HWND hw)
{
  RECT rc{};
  if (!hw || !GetWindowRect(hw, &rc))
    return {};
  char buf[64]{};
  sprintf_s(buf, "%ld,%ld,%ld,%ld", rc.left, rc.top, rc.right, rc.bottom);
  return buf;
}

bool parseHexColorAttr(char const* s, std::uint32_t& out)
{
  if (!s || s[0] == '\0')
    return false;
  char const* p = (s[0] == '#') ? s + 1 : s;
  if (std::strlen(p) < 6)
    return false;
  char* end = nullptr;
  unsigned long const val = std::strtoul(p, &end, 16);
  if (end == p)
    return false;
  out = 0xFF000000U | static_cast<std::uint32_t>(val & 0x00FFFFFFUL);
  return true;
}

std::string formatHexColorAttr(std::uint32_t argb)
{
  char buf[16]{};
  std::snprintf(buf, sizeof(buf), "#%06x", static_cast<unsigned int>(argb & 0x00FFFFFFU));
  return buf;
}

std::filesystem::path resolveSidecarXmlPath(std::wstring const& skin_path)
{
  if (skin_path.empty())
    return {};
  if (skin_path == L"<DEFAULT_SKIN>")
    return exeDirectory() / L"Skin" / L"Default.skn.xml";
  return std::filesystem::path(skin_path).wstring() + L".xml";
}

int queryMonitorRefreshHz(HWND hwnd)
{
  HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
  MONITORINFOEXW mi{};
  mi.cbSize = sizeof(mi);
  if (mon && GetMonitorInfoW(mon, &mi))
  {
    DEVMODEW dm{};
    dm.dmSize = sizeof(dm);
    if (EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm) && dm.dmDisplayFrequency > 1)
      return static_cast<int>(dm.dmDisplayFrequency);
  }
  return 60;
}

UINT computeVisualTimerMs(HWND hwnd, int desired_fps)
{
  int const mon_hz = queryMonitorRefreshHz(hwnd);
  int const capped = std::clamp(std::min(desired_fps, mon_hz), 10, 60);
  return static_cast<UINT>(std::max(1, static_cast<int>(std::lround(1000.0 / static_cast<double>(capped)))));
}

void saveSkinSidecarXml(
    std::wstring const& skin_path,
    SkinHost const& player_win,
    SkinHost const& mini_win,
    SkinHost const& playlist_win,
    SkinHost const& eq_win,
    SkinHost const& lyric_win,
    PlayerConfig const& config,
    tt::skin::PlaylistColors const& pl_colors,
    tt::skin::VisualColors const& vis_colors,
    tt::skin::LyricColors const& lrc_colors)
{
  std::filesystem::path xml_path = resolveSidecarXmlPath(skin_path);
  if (xml_path.empty() || !player_win.hwnd())
    return;
  pugi::xml_document doc;
  {
    std::ifstream ifs(xml_path, std::ios::binary);
    if (ifs.is_open())
      doc.load(ifs);
  }
  auto root = doc.child("ttplayer");
  if (!root)
  {
    doc.reset();
    auto decl = doc.prepend_child(pugi::node_declaration);
    decl.append_attribute("version") = "1.0";
    decl.append_attribute("encoding") = "UTF-8";
    root = doc.append_child("ttplayer");
    root.append_attribute("version") = "5.7.23";
  }
  auto setAttr = [](pugi::xml_node node, char const* name, std::string const& val) {
    if (auto a = node.attribute(name))
      a.set_value(val.c_str());
    else
      node.append_attribute(name) = val.c_str();
  };
  auto setIntAttr = [](pugi::xml_node node, char const* name, int val) {
    if (auto a = node.attribute(name))
      a.set_value(val);
    else
      node.append_attribute(name) = val;
  };

  auto p = root.child("Player");
  if (!p)
    p = root.append_child("Player");
  if (auto s = formatSidecarRect(player_win.hwnd()); !s.empty()) setAttr(p, "PlayerWnd", s);
  if (auto s = formatSidecarRect(mini_win.hwnd()); !s.empty()) setAttr(p, "PlayerWnd2", s);
  if (auto s = formatSidecarRect(eq_win.hwnd()); !s.empty()) setAttr(p, "EqualizerWnd", s);
  if (auto s = formatSidecarRect(playlist_win.hwnd()); !s.empty()) setAttr(p, "PlayListWnd", s);
  if (!lyric_win.renderState().mini_lyric_mode)
  {
    if (auto s = formatSidecarRect(lyric_win.hwnd()); !s.empty())
      setAttr(p, "LyricWnd", s);
  }
  setIntAttr(p, "EqualizerVisible", config.show_equalizer ? 1 : 0);
  setIntAttr(p, "PlayListVisible", config.show_playlist ? 1 : 0);
  setIntAttr(p, "LyricVisible", config.show_lyrics ? 1 : 0);

  auto lrc = root.child("Lyric");
  if (!lrc)
    lrc = root.append_child("Lyric");
  setAttr(lrc, "Font_Family", tt::core::wideToUtf8(config.lyric_font_family));
  setIntAttr(lrc, "Font_Size", config.lyric_font_size);
  setAttr(lrc, "TextColor", formatHexColorAttr(lrc_colors.text));
  setAttr(lrc, "HilightColor", formatHexColorAttr(lrc_colors.hilight));
  setAttr(lrc, "BkgndColor", formatHexColorAttr(lrc_colors.bkgnd));

  auto pl = root.child("PlayList");
  if (!pl)
    pl = root.append_child("PlayList");
  setAttr(pl, "Font_Family", tt::core::wideToUtf8(config.playlist_font_family));
  setIntAttr(pl, "Font_Size", config.playlist_font_size);
  setAttr(pl, "Color_Text", formatHexColorAttr(pl_colors.text));
  setAttr(pl, "Color_Hilight", formatHexColorAttr(pl_colors.hilight));
  std::uint32_t const dur_col = pl_colors.duration ? pl_colors.duration : pl_colors.text;
  setAttr(pl, "Color_Number", formatHexColorAttr(dur_col));
  setAttr(pl, "Color_Duration", formatHexColorAttr(dur_col));
  setAttr(pl, "Color_Select", formatHexColorAttr(pl_colors.select_bg));
  setAttr(pl, "Color_Bkgnd", formatHexColorAttr(pl_colors.bkgnd));
  setAttr(pl, "Color_Bkgnd2", formatHexColorAttr(pl_colors.bkgnd2));

  auto vis = root.child("Visual");
  if (!vis)
    vis = root.append_child("Visual");
  setAttr(vis, "SpectrumPeakColor", formatHexColorAttr(vis_colors.spectrum_peak));
  setAttr(vis, "SpectrumTopColor", formatHexColorAttr(vis_colors.spectrum_top));
  setAttr(vis, "SpectrumMidColor", formatHexColorAttr(vis_colors.spectrum_mid));
  setAttr(vis, "SpectrumBtmColor", formatHexColorAttr(vis_colors.spectrum_btm));
  setAttr(vis, "BlurScopeColor", formatHexColorAttr(vis_colors.blur_scope));
  setAttr(vis, "TextColor", formatHexColorAttr(vis_colors.text));
  setIntAttr(vis, "Blur", vis_colors.scope_fade != tt::skin::ScopeFadeMode::Off ? 1 : 0);
  int blur_spd = 3;
  if (vis_colors.scope_fade == tt::skin::ScopeFadeMode::Slow)
    blur_spd = 1;
  else if (vis_colors.scope_fade == tt::skin::ScopeFadeMode::Fast)
    blur_spd = 5;
  setIntAttr(vis, "BlurSpeed", blur_spd);

  std::ofstream ofs(xml_path, std::ios::binary | std::ios::trunc);
  if (ofs.is_open())
    doc.save(ofs, "\t", pugi::format_default, pugi::encoding_utf8);
}

bool loadSkinSidecarXml(
    std::wstring const& skin_path,
    SkinHost& player_win,
    SkinHost& mini_win,
    SkinHost& playlist_win,
    SkinHost& eq_win,
    SkinHost& lyric_win,
    tt::skin::PlaylistColors& pl_colors,
    tt::skin::VisualColors& vis_colors,
    tt::skin::LyricColors& lrc_colors,
    std::wstring& playlist_font_family,
    int& playlist_font_size,
    std::wstring& lyric_font_family,
    int& lyric_font_size)
{
  std::filesystem::path xml_path = resolveSidecarXmlPath(skin_path);
  if (xml_path.empty())
    return false;
  std::error_code ec;
  if (!std::filesystem::exists(xml_path, ec))
    return false;
  std::ifstream ifs(xml_path, std::ios::binary);
  if (!ifs.is_open())
    return false;
  pugi::xml_document doc;
  if (!doc.load(ifs))
    return false;
  auto root = doc.child("ttplayer");
  if (!root)
    return false;

  if (auto pl = root.child("PlayList"))
  {
    parseHexColorAttr(pl.attribute("Color_Text").as_string(), pl_colors.text);
    parseHexColorAttr(pl.attribute("Color_Hilight").as_string(), pl_colors.hilight);
    if (!parseHexColorAttr(pl.attribute("Color_Duration").as_string(), pl_colors.duration))
      parseHexColorAttr(pl.attribute("Color_Number").as_string(), pl_colors.duration);
    parseHexColorAttr(pl.attribute("Color_Select").as_string(), pl_colors.select_bg);
    parseHexColorAttr(pl.attribute("Color_Bkgnd").as_string(), pl_colors.bkgnd);
    parseHexColorAttr(pl.attribute("Color_Bkgnd2").as_string(), pl_colors.bkgnd2);

    if (auto ff = pl.attribute("Font_Family"))
      playlist_font_family = tt::core::normalizeFontFamilyList(tt::core::utf8ToWide(ff.as_string()));
    else if (auto lf = pl.attribute("Font"))
    {
      std::string const raw = lf.as_string();
      size_t const comma = raw.rfind(',');
      if (comma != std::string::npos && comma + 1 < raw.size())
        playlist_font_family = tt::core::normalizeFontFamilyList(tt::core::utf8ToWide(raw.substr(comma + 1)));
    }
    if (auto fs = pl.attribute("Font_Size"))
      playlist_font_size = std::clamp(fs.as_int(12), 8, 36);
  }

  if (auto lrc = root.child("Lyric"))
  {
    parseHexColorAttr(lrc.attribute("TextColor").as_string(), lrc_colors.text);
    parseHexColorAttr(lrc.attribute("HilightColor").as_string(), lrc_colors.hilight);
    parseHexColorAttr(lrc.attribute("BkgndColor").as_string(), lrc_colors.bkgnd);
    if (auto ff = lrc.attribute("Font_Family"))
      lyric_font_family = tt::core::normalizeFontFamilyList(tt::core::utf8ToWide(ff.as_string()));
    else if (auto lf = lrc.attribute("Font"))
    {
      std::string const raw = lf.as_string();
      size_t const comma = raw.rfind(',');
      if (comma != std::string::npos && comma + 1 < raw.size())
        lyric_font_family = tt::core::normalizeFontFamilyList(tt::core::utf8ToWide(raw.substr(comma + 1)));
    }
    if (auto fs = lrc.attribute("Font_Size"))
      lyric_font_size = std::clamp(fs.as_int(14), 8, 48);
  }

  if (auto vis = root.child("Visual"))
  {
    parseHexColorAttr(vis.attribute("SpectrumPeakColor").as_string(), vis_colors.spectrum_peak);
    parseHexColorAttr(vis.attribute("SpectrumTopColor").as_string(), vis_colors.spectrum_top);
    parseHexColorAttr(vis.attribute("SpectrumMidColor").as_string(), vis_colors.spectrum_mid);
    parseHexColorAttr(vis.attribute("SpectrumBtmColor").as_string(), vis_colors.spectrum_btm);
    parseHexColorAttr(vis.attribute("BlurScopeColor").as_string(), vis_colors.blur_scope);
    parseHexColorAttr(vis.attribute("TextColor").as_string(), vis_colors.text);
    bool blur_on = true;
    if (auto a = vis.attribute("Blur"))
      blur_on = (a.as_int(1) != 0);
    int blur_spd = 3;
    if (auto a = vis.attribute("BlurSpeed"))
      blur_spd = std::clamp(a.as_int(3), 1, 5);
    if (!blur_on)
      vis_colors.scope_fade = tt::skin::ScopeFadeMode::Off;
    else if (blur_spd <= 1)
      vis_colors.scope_fade = tt::skin::ScopeFadeMode::Slow;
    else if (blur_spd >= 5)
      vis_colors.scope_fade = tt::skin::ScopeFadeMode::Fast;
    else
      vis_colors.scope_fade = tt::skin::ScopeFadeMode::Medium;
  }

  auto p = root.child("Player");
  if (!p)
    return false;

  RECT rc{};
  if (parseSidecarRect(p.attribute("PlayerWnd").as_string(), rc))
    player_win.setPosition(rc.left, rc.top);
  if (parseSidecarRect(p.attribute("PlayerWnd2").as_string(), rc))
    mini_win.setPosition(rc.left, rc.top);
  if (parseSidecarRect(p.attribute("EqualizerWnd").as_string(), rc))
    eq_win.setPosition(rc.left, rc.top);
  if (parseSidecarRect(p.attribute("PlayListWnd").as_string(), rc))
  {
    playlist_win.setPosition(rc.left, rc.top);
    int const dpi = playlist_win.hwnd() ? tt::win::windowDpi(playlist_win.hwnd()) : 96;
    float const sc = static_cast<float>(dpi) / 96.0f;
    int const dw = static_cast<int>(std::lround(static_cast<float>(rc.right - rc.left) / sc));
    int const dh = static_cast<int>(std::lround(static_cast<float>(rc.bottom - rc.top) / sc));
    if (dw > 80 && dh > 80)
      playlist_win.setDesignSizeOverride(dw, dh);
  }
  if (!lyric_win.renderState().mini_lyric_mode && parseSidecarRect(p.attribute("LyricWnd").as_string(), rc))
  {
    lyric_win.setPosition(rc.left, rc.top);
    int const dpi = lyric_win.hwnd() ? tt::win::windowDpi(lyric_win.hwnd()) : 96;
    float const sc = static_cast<float>(dpi) / 96.0f;
    int const dw = static_cast<int>(std::lround(static_cast<float>(rc.right - rc.left) / sc));
    int const dh = static_cast<int>(std::lround(static_cast<float>(rc.bottom - rc.top) / sc));
    if (dw > 80 && dh > 80)
      lyric_win.setDesignSizeOverride(dw, dh);
  }
  return true;
}

std::wstring formatSampleRateKhz(int hz)
{
  if (hz <= 0)
    return {};
  int const whole = hz / 1000;
  int const rem = hz % 1000;
  if (rem == 0)
    return tt::core::formatString(L"%dkHz", whole);
  if (rem % 100 == 0)
    return tt::core::formatString(L"%d.%dkHz", whole, rem / 100);
  if (rem % 10 == 0)
    return tt::core::formatString(L"%d.%02dkHz", whole, rem / 10);
  return tt::core::formatString(L"%d.%03dkHz", whole, rem);
}

std::wstring formatLedTime(tt::audio::TimeUs pos_us, tt::audio::TimeUs dur_us, bool countdown)
{
  tt::audio::TimeUs val = pos_us;
  bool neg = false;
  if (countdown && dur_us > 0)
  {
    val = std::max<tt::audio::TimeUs>(0, dur_us - pos_us);
    neg = true;
  }
  int const total_sec = static_cast<int>(std::max<tt::audio::TimeUs>(0, val) / 1000000LL);
  int const mm = std::min(99, total_sec / 60);
  int const ss = total_sec % 60;
  wchar_t buf[16]{};
  if (neg)
    swprintf_s(buf, L"-%02d:%02d", mm, ss);
  else
    swprintf_s(buf, L"%02d:%02d", mm, ss);
  return buf;
}

std::wstring eqTagFromIndex(int idx)
{
  if (idx >= 0 && idx < tt::audio::kEqBandCount)
    return L"eqfactor" + std::to_wstring(idx);
  return {};
}

int eqIndexFromTag(std::wstring_view tag)
{
  if (tag.rfind(L"eqfactor", 0) == 0)
  {
    int const idx = _wtoi(tag.data() + 8);
    if (idx >= 0 && idx < tt::audio::kEqBandCount)
      return idx;
  }
  return -1;
}

struct PromptDialogState {
  HWND edit = nullptr;
  HFONT font = nullptr;
  std::wstring result;
  bool accepted = false;
  bool done = false;
};

LRESULT CALLBACK promptWndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
  auto* st = reinterpret_cast<PromptDialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  switch (msg)
  {
    case WM_COMMAND:
      if (LOWORD(wparam) == IDOK && st)
      {
        int const len = GetWindowTextLengthW(st->edit);
        std::wstring buf(static_cast<size_t>(len + 1), L'\0');
        GetWindowTextW(st->edit, buf.data(), len + 1);
        buf.resize(static_cast<size_t>(len));
        st->result = std::move(buf);
        st->accepted = true;
        st->done = true;
        DestroyWindow(hwnd);
        return 0;
      }
      if (LOWORD(wparam) == IDCANCEL && st)
      {
        st->accepted = false;
        st->done = true;
        DestroyWindow(hwnd);
        return 0;
      }
      break;
    case WM_CLOSE:
      if (st)
      {
        st->accepted = false;
        st->done = true;
      }
      DestroyWindow(hwnd);
      return 0;
  }
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

std::optional<std::wstring> promptTextInput(
    HINSTANCE inst,
    HWND owner,
    wchar_t const* title,
    std::wstring const& initial)
{
  static bool registered = false;
  if (!registered)
  {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = promptWndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"TTPlayerPromptBox";
    RegisterClassExW(&wc);
    registered = true;
  }

  int const dpi = owner ? tt::win::windowDpi(owner) : 96;
  auto px = [dpi](int d) { return MulDiv(d, dpi, 96); };

  int const w = px(280);
  int const h = px(118);
  RECT orc{};
  if (owner)
    GetWindowRect(owner, &orc);
  int const x = owner ? (orc.left + (orc.right - orc.left - w) / 2) : CW_USEDEFAULT;
  int const y = owner ? (orc.top + (orc.bottom - orc.top - h) / 2) : CW_USEDEFAULT;

  PromptDialogState st;
  st.font = CreateFontW(
      -MulDiv(9, dpi, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
      DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
      CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, tt::core::kDefaultWin32Font);

  HWND dlg = CreateWindowExW(
      WS_EX_DLGMODALFRAME, L"TTPlayerPromptBox", title,
      WS_POPUP | WS_CAPTION | WS_SYSMENU,
      x, y, w, h, owner, nullptr, inst, nullptr);
  if (!dlg)
  {
    if (st.font) DeleteObject(st.font);
    return std::nullopt;
  }
  SetWindowLongPtrW(dlg, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&st));

  st.edit = CreateWindowExW(
      WS_EX_CLIENTEDGE, L"EDIT", initial.c_str(),
      WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
      px(12), px(12), px(240), px(24),
      dlg, reinterpret_cast<HMENU>(101), inst, nullptr);
  HWND btn_ok = CreateWindowExW(
      0, L"BUTTON", L"确定",
      WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
      px(98), px(48), px(72), px(26),
      dlg, reinterpret_cast<HMENU>(IDOK), inst, nullptr);
  HWND btn_cancel = CreateWindowExW(
      0, L"BUTTON", L"取消",
      WS_CHILD | WS_VISIBLE | WS_TABSTOP,
      px(180), px(48), px(72), px(26),
      dlg, reinterpret_cast<HMENU>(IDCANCEL), inst, nullptr);

  SendMessageW(st.edit, WM_SETFONT, reinterpret_cast<WPARAM>(st.font), TRUE);
  SendMessageW(btn_ok, WM_SETFONT, reinterpret_cast<WPARAM>(st.font), TRUE);
  SendMessageW(btn_cancel, WM_SETFONT, reinterpret_cast<WPARAM>(st.font), TRUE);
  SendMessageW(st.edit, EM_SETSEL, 0, -1);

  if (owner)
    EnableWindow(owner, FALSE);
  ShowWindow(dlg, SW_SHOW);
  SetFocus(st.edit);

  MSG msg{};
  while (!st.done && GetMessageW(&msg, nullptr, 0, 0) > 0)
  {
    if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN)
    {
      SendMessageW(dlg, WM_COMMAND, IDOK, 0);
      continue;
    }
    if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE)
    {
      SendMessageW(dlg, WM_COMMAND, IDCANCEL, 0);
      continue;
    }
    if (!IsDialogMessageW(dlg, &msg))
    {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
  }

  if (owner)
  {
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);
  }
  if (st.font)
    DeleteObject(st.font);

  if (st.accepted && !st.result.empty())
    return st.result;
  return std::nullopt;
}

} // namespace detail

PlayerApp::~PlayerApp()
{
  stopProbeWorker();
  fullscreen_win.destroy();
  removeTrayIcon();
  audio.shutdown();
}

std::filesystem::path PlayerApp::exeDirectory() const
{
  return detail::exeDirectory();
}

std::vector<std::filesystem::path> PlayerApp::discoverSkinFiles() const
{
  std::vector<std::filesystem::path> out;
  std::filesystem::path const skin_dir = detail::exeDirectory() / L"Skin";
  std::error_code ec;
  if (!std::filesystem::exists(skin_dir, ec))
    return out;
  for (auto const& entry : std::filesystem::directory_iterator(skin_dir, ec))
  {
    if (entry.is_regular_file(ec) && entry.path().extension() == L".skn")
      out.push_back(entry.path());
  }
  std::sort(out.begin(), out.end());
  return out;
}

int PlayerApp::run(HINSTANCE instance_in, std::vector<std::filesystem::path> const& startup_files)
{
  instance = instance_in;
  if (!gfx.initialize())
  {
    MessageBoxW(nullptr, L"无法初始化 Direct2D / Direct3D 11 图形上下文。", L"千千静听", MB_ICONERROR);
    return 1;
  }

  std::filesystem::path const app_dir = exeDirectory();
  std::filesystem::path const config_path = app_dir / L"TTPlayer.xml";
  std::filesystem::path const playlist_dir = app_dir / L"PlayList";
  std::error_code ec;
  std::filesystem::create_directories(playlist_dir, ec);
  config.loadFromXml(config_path);
  playlists.setIgnoreMissingOnLoad(config.skip_invalid);
  playlists.setSaveTagsCache(config.save_tags);
  playlists.loadFromDirectory(
      playlist_dir,
      config.active_playlist_index,
      static_cast<tt::playlist::PlayMode>(std::clamp(config.play_mode, 0, 4)));
  syncPlaylistTitleFormat();

  SkinHost::registerClass(instance);

  player_win.create(instance, gfx, tt::skin::SkinWindowKind::Player, this, nullptr);
  mini_win.create(instance, gfx, tt::skin::SkinWindowKind::Mini, this, player_win.hwnd());
  playlist_win.create(instance, gfx, tt::skin::SkinWindowKind::Playlist, this, player_win.hwnd());
  eq_win.create(instance, gfx, tt::skin::SkinWindowKind::Equalizer, this, player_win.hwnd());
  lyric_win.create(instance, gfx, tt::skin::SkinWindowKind::Lyric, this, player_win.hwnd());
  all_windows = {&player_win, &mini_win, &playlist_win, &eq_win, &lyric_win};

  // Wire custom DirectWrite window lyrics drawing callback
  lyric_win.renderState().custom_lyric_draw = [this](
      ID2D1RenderTarget* rt,
      IDWriteFactory3* dwrite,
      tt::core::RectI const& lyric_bounds) {
    WindowLyricStyle st;
    st.font_family = config.lyric_font_family.empty() ? config.font_family : config.lyric_font_family;
    st.font_size = config.lyric_font_size;
    st.align = config.lyric_align;
    st.fade_mode = config.lyric_fade_mode;
    st.line_space = config.lyric_line_space;
    st.fade_current = config.lyric_fade_current;
    st.karaoke = config.lyric_karaoke;
    st.transparent = config.lyric_transparent;
    st.horizontal = lyric_win.renderState().mini_lyric_mode;
    st.color_text = current_skin.lyric_colors.text;
    st.color_hilight = current_skin.lyric_colors.hilight;
    st.color_bg = current_skin.lyric_colors.bkgnd;

    std::wstring fallback_text = current_taskbar_title;
    if (auto const* pl = playlists.playingPlaylist();
        pl && pl->playing_index >= 0 && pl->playing_index < static_cast<int>(pl->tracks.size()))
    {
      tt::playlist::TitleFormatOptions fmt_opts;
      fmt_opts.show_number = false;
      fmt_opts.use_tag_format = config.tag_format;
      fmt_opts.tag_format = config.tag_title_format;
      fmt_opts.default_format = config.default_title_format;
      fallback_text = tt::playlist::formatPlaylistTitle(
          pl->tracks[static_cast<size_t>(pl->playing_index)], fmt_opts, pl->playing_index);
    }
    if (fallback_text.empty())
      fallback_text = L"千千静听";

    lyric_view.draw(
        rt, dwrite, lyric_bounds,
        &current_lyrics, fallback_text,
        audio.snapshot().audible_us,
        current_lyric_advance_us,
        st);
  };

  // Wire custom virtualized playlist drawing callback
  playlist_win.renderState().custom_playlist_draw = [this](
      ID2D1RenderTarget* rt,
      IDWriteFactory3* dwrite,
      tt::core::RectI const& area_bounds,
      tt::core::RectI const& list_bounds,
      int sb_width) {
    if (config.read_info_mode == 0)
    {
      if (auto const* pl = playlists.activePlaylist())
      {
        int const rh = std::max(1, playlist_view.rowHeight());
        int const count = static_cast<int>(pl->tracks.size());
        int const first = std::clamp(playlist_view.scrollOffset() / rh, 0, std::max(0, count - 1));
        int const last = std::clamp((playlist_view.scrollOffset() + list_bounds.height) / rh + 1, 0, std::max(0, count - 1));
        int probed = 0;
        for (int i = first; i <= last && i < count && probed < 4; ++i)
        {
          if (!pl->tracks[static_cast<size_t>(i)].info_loaded && pl->tracks[static_cast<size_t>(i)].available)
          {
            if (playlists.probeTrackMetadata(pl->id, i))
              playlist_view.invalidateLayoutCache();
            ++probed;
          }
        }
      }
    }
    playlist_view.draw(
        rt, dwrite,
        current_skin.playlist_colors,
        playlists,
        area_bounds, list_bounds, sb_width,
        GetFocus() == playlist_win.hwnd());
  };

  audio.initialize(player_win.hwnd());
  tt::audio::setMp3TagReadPriority(config.mp3_read_priority);
  tt::win::applyAppTheme(config.ui_theme);
  audio.setVolume(config.volume);
  audio.setMute(config.muted);
  audio.setBalance(static_cast<float>(config.balance) / 100.0f);
  audio.setSurround(config.surround);
  audio.setEq(config.eq);
  audio.setChannelMixOptions(config.mix_opts);
  audio.setReplayGainOptions({config.replay_gain_mode, config.replay_gain_preamp_db});
  visual_mode = config.visual_mode;
  audio.setBufferMs(config.buffer_ms);
  audio.setThreadPriorityLevel(config.thread_priority);
  audio.setPlaybackRate(config.playback_speed);
  {
    int const resolved_id = resolveConfiguredDeviceId();
    if (!config.output_device_uid.empty() && resolved_id == -1)
    {
      TT_LOG_WARN(L"Saved audio device UID not found (%ls), falling back to default device",
                  config.output_device_uid.c_str());
      if (config.output_mode == tt::audio::OutputMode::WasapiExclusive)
        config.output_mode = tt::audio::OutputMode::Shared;
    }
    if (config.output_mode != tt::audio::OutputMode::Shared || resolved_id != -1)
      audio.selectDevice(config.output_mode, resolved_id);
  }

  audio.setTrackEndedCallback([this](std::uint64_t gen, std::uint64_t) {
    if (player_win.hwnd())
      PostMessageW(player_win.hwnd(), kMsgTrackEnded, static_cast<WPARAM>(gen & 0xFFFFFFFFULL), static_cast<LPARAM>(gen >> 32));
  });
  audio.setErrorCallback([this](std::uint64_t gen, std::wstring const&) {
    if (player_win.hwnd())
      PostMessageW(player_win.hwnd(), kMsgAudioError, static_cast<WPARAM>(gen & 0xFFFFFFFFULL), static_cast<LPARAM>(gen >> 32));
  });

  // Load embedded default skin archive for fallback & <DEFAULT_SKIN>
  default_skin_archive = tt::skin::loadEmbeddedDefaultSkin(instance, TT_IDR_DEFAULT_SKIN);

  // Load skin from config -> fallback to embedded <DEFAULT_SKIN>
  bool skin_ok = false;
  if (config.skin_path.empty() || config.skin_path == L"<DEFAULT_SKIN>")
  {
    skin_ok = loadDefaultSkin();
  }
  else
  {
    skin_ok = loadSkin(config.skin_path);
  }
  if (!skin_ok)
    loadDefaultSkin();

  if (config.player_pos.valid)
    player_win.setPosition(config.player_pos.x, config.player_pos.y);
  else
    layoutDefaultWindowPositions();

  if (config.mini_pos.valid)
    mini_win.setPosition(config.mini_pos.x, config.mini_pos.y);
  if (config.playlist_pos.valid)
  {
    playlist_win.setPosition(config.playlist_pos.x, config.playlist_pos.y);
    if (config.playlist_pos.width > 0 && config.playlist_pos.height > 0)
      playlist_win.setDesignSizeOverride(config.playlist_pos.width, config.playlist_pos.height);
  }
  playlist_view.setLeftPaneWidth(
      config.playlist_left_width,
      std::max(120, playlist_win.playlistListBoundsPublic().width));
  if (config.eq_pos.valid)
    eq_win.setPosition(config.eq_pos.x, config.eq_pos.y);
  if (config.lyric_pos.valid)
  {
    lyric_win.setPosition(config.lyric_pos.x, config.lyric_pos.y);
    if (config.lyric_pos.width > 0 && config.lyric_pos.height > 0)
      lyric_win.setDesignSizeOverride(config.lyric_pos.width, config.lyric_pos.height);
  }

  if (config.last_playlist_id > 0)
    playlists.setActivePlaylistId(config.last_playlist_id);
  scrollToActivePlaylistLastTrack();
  std::wstring startup_lyric_fallback;
  if (auto const* pl = playlists.activePlaylist();
      pl && pl->last_track_index >= 0 &&
      pl->last_track_index < static_cast<int>(pl->tracks.size()))
  {
    auto const& item = pl->tracks[static_cast<size_t>(pl->last_track_index)];
    current_track_title = tt::core::formatString(L"%d. %ls", pl->last_track_index + 1, item.displayTitle().c_str());
    current_taskbar_title = item.displayTitle();
    tt::playlist::TitleFormatOptions fmt_opts;
    fmt_opts.show_number = false;
    fmt_opts.use_tag_format = config.tag_format;
    fmt_opts.tag_format = config.tag_title_format;
    fmt_opts.default_format = config.default_title_format;
    startup_lyric_fallback = tt::playlist::formatPlaylistTitle(item, fmt_opts, pl->last_track_index);
    current_duration_us = item.duration_us;
    current_track_channels = item.channels;
    info_items.clear();
    info_items.push_back(current_track_title);
    if (!item.title.empty()) info_items.push_back(L"标题: " + item.title);
    if (!item.artist.empty()) info_items.push_back(L"艺术家: " + item.artist);
    if (!item.album.empty()) info_items.push_back(L"专辑: " + item.album);
  }
  applyTopmostForCurrentMode();
  for (SkinHost* h : all_windows)
    h->setCustomScalePercent(config.ui_scale_percent);

  player_win.setVisible(!config.mini_mode);
  mini_win.setVisible(config.mini_mode);
  playlist_win.setVisible(!config.mini_mode && config.show_playlist);
  eq_win.setVisible(!config.mini_mode && config.show_equalizer);
  applyWindowLyricsState();
  applyTopmostForCurrentMode();
  applyAlphaPercent(config.alpha_percent);

  updateEqSlidersFromConfig();
  if (config.minimize_to_tray)
    addTrayIcon();
  taskbar_created_msg = RegisterWindowMessageW(L"TaskbarCreated");

  if (!startup_files.empty())
  {
    handleCmdlineFiles(startup_files);
  }
  else
  {
    if (config.resume_playback && config.last_position_us > 0)
      pending_resume_pos_us = config.last_position_us;

    if (config.auto_play_on_start)
    {
      if (auto const* pl = playlists.activePlaylist(); pl && !pl->tracks.empty())
      {
        int const idx = (pl->last_track_index >= 0 && pl->last_track_index < static_cast<int>(pl->tracks.size()))
                            ? pl->last_track_index
                            : 0;
        playTrackAt(pl->id, idx);
        if (pending_resume_pos_us > 0 && current_duration_us > 0 && pending_resume_pos_us < current_duration_us)
        {
          audio.seek(pending_resume_pos_us);
          pending_resume_pos_us = 0;
        }
      }
    }
  }

  UINT const timer_ms = detail::computeVisualTimerMs(player_win.hwnd(), config.visual_fps);
  fullscreen_win.setFrameIntervalMs(timer_ms);
  SetTimer(player_win.hwnd(), kTimerId, timer_ms, nullptr);

  if (desktop_lyrics_win.create(instance, nullptr, &gfx))
  {
    desktop_lyrics_win.setSkin(&current_skin, &skin_bitmaps);
    DesktopLyricsCallbacks lrc_cb;
    lrc_cb.on_prev = [this]() { playPrev(); };
    lrc_cb.on_play_pause = [this]() { playPauseToggle(); };
    lrc_cb.on_next = [this]() { playNext(false); };
    lrc_cb.on_toggle_two_lines = [this]() {
      config.desklrc_two_lines = !config.desklrc_two_lines;
      applyDesktopLyricsConfig();
      config.saveToXml(detail::exeDirectory() / L"TTPlayer.xml");
    };
    lrc_cb.on_set_lines = [this](bool two_lines) {
      config.desklrc_two_lines = two_lines;
      applyDesktopLyricsConfig();
      config.saveToXml(detail::exeDirectory() / L"TTPlayer.xml");
    };
    lrc_cb.on_toggle_karaoke = [this]() {
      config.desklrc_karaoke = !config.desklrc_karaoke;
      applyDesktopLyricsConfig();
      config.saveToXml(detail::exeDirectory() / L"TTPlayer.xml");
    };
    lrc_cb.on_toggle_lock = [this]() {
      config.desklrc_locked = !config.desklrc_locked;
      applyDesktopLyricsConfig();
      config.saveToXml(detail::exeDirectory() / L"TTPlayer.xml");
    };
    lrc_cb.on_toggle_topmost = [this]() {
      config.desklrc_topmost = !config.desklrc_topmost;
      applyDesktopLyricsConfig();
      config.saveToXml(detail::exeDirectory() / L"TTPlayer.xml");
    };
    lrc_cb.on_toggle_bg_passthrough = [this]() {
      config.desklrc_bg_passthrough = !config.desklrc_bg_passthrough;
      applyDesktopLyricsConfig();
      config.saveToXml(detail::exeDirectory() / L"TTPlayer.xml");
    };
    lrc_cb.on_zoom_font = [this](int delta_pt) {
      config.desklrc_font_size = std::clamp(config.desklrc_font_size + delta_pt, 12, 72);
      applyDesktopLyricsConfig();
      config.saveToXml(detail::exeDirectory() / L"TTPlayer.xml");
    };
    lrc_cb.on_select_profile = [this](int idx) {
      if (idx >= 0 && idx < 3)
      {
        auto const& prof = config.desklrc_profiles[static_cast<size_t>(idx)];
        config.desklrc_color_text = prof.text;
        config.desklrc_color_hilight = prof.hilight;
        config.desklrc_color_outline = prof.outline;
        applyDesktopLyricsConfig();
        config.saveToXml(detail::exeDirectory() / L"TTPlayer.xml");
      }
    };
    lrc_cb.on_adjust_offset = [this](std::int64_t delta_us) {
      current_lyric_advance_us += delta_us;
      applyDesktopLyricsConfig();
    };
    lrc_cb.on_adjust_lyrics = [this](LyricAdjustScope scope, std::int64_t delta_us) {
      adjustLyricsTiming(scope, delta_us);
    };
    lrc_cb.on_adjust_all_custom = [this]() {
      promptAdjustAllLyrics(player_win.hwnd());
    };
    lrc_cb.on_reset_offset = [this]() {
      current_lyric_advance_us = 0;
      applyDesktopLyricsConfig();
    };
    lrc_cb.on_close_mode = [this]() {
      config.desklrc_mode = false;
      if (config.mini_mode)
        config.mini_show_lyrics = true;
      else
        config.show_lyrics = true;
      applyDesktopLyricsConfig();
      applyWindowLyricsState();
      config.saveToXml(detail::exeDirectory() / L"TTPlayer.xml");
    };
    lrc_cb.on_open_options = [this]() {
      openOptionsDialog(player_win.hwnd(), 6);
    };
    lrc_cb.on_toggle_playlist = [this]() {
      executeHotKeyCommand(hotkey_cmd::kShowPlaylist);
    };
    lrc_cb.format_bar_tooltip = [this](int btn_idx, wchar_t const* base_tip) -> std::wstring {
      if (!base_tip)
        return {};
      int hk_cmd = 0;
      switch (btn_idx)
      {
        case 0: hk_cmd = hotkey_cmd::kPrevTrack; break;
        case 1: hk_cmd = hotkey_cmd::kPlayPause; break;
        case 2: hk_cmd = hotkey_cmd::kNextTrack; break;
        case 7: hk_cmd = hotkey_cmd::kToggleDesktopLyricLock; break;
        case 9:
        case 10: hk_cmd = hotkey_cmd::kToggleDesktopLyrics; break;
        case 12: hk_cmd = hotkey_cmd::kShowPlaylist; break;
        default: break;
      }
      return hk_cmd != 0 ? formatLabelWithHotKey(base_tip, hk_cmd) : std::wstring(base_tip);
    };
    desktop_lyrics_win.setCallbacks(std::move(lrc_cb));
    if (config.desklrc_pos.valid && config.desklrc_pos.width > 0 && config.desklrc_pos.height > 0)
      desktop_lyrics_win.setBounds(config.desklrc_pos.x, config.desklrc_pos.y, config.desklrc_pos.width, config.desklrc_pos.height);
    desktop_lyrics_win.setFallbackText(startup_lyric_fallback.empty() ? (current_taskbar_title.empty() ? L"千千静听" : current_taskbar_title) : startup_lyric_fallback);
    desktop_lyrics_win.setLyrics(&current_lyrics);
    applyDesktopLyricsConfig();
  }

  startProbeWorker();
  registerGlobalHotKeys(false);
  updateLiveState();

  MSG msg{};
  while (GetMessageW(&msg, nullptr, 0, 0) > 0)
  {
    if (dispatchAppMessage(msg))
      continue;

    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }

  unregisterGlobalHotKeys();
  if (player_win.hwnd())
    KillTimer(player_win.hwnd(), kTimerId);

  auto const exit_snap = audio.snapshot();
  if (config.resume_playback &&
      (exit_snap.state == tt::audio::AudioState::Playing || exit_snap.state == tt::audio::AudioState::Paused))
    config.last_position_us = exit_snap.audible_us;
  else
    config.last_position_us = 0;

  syncConfigFromWindows();
  if (config.desklrc_unlock_on_close)
    config.desklrc_locked = false;
  config.active_playlist_index = playlists.activePlaylistIndex();
  config.play_mode = static_cast<int>(playlists.playMode());
  config.saveToXml(config_path);
  playlists.saveToDirectory(playlist_dir);

  removeTrayIcon();
  lyric_editor.destroy();
  desktop_lyrics_win.destroy();
  audio.shutdown();
  return static_cast<int>(msg.wParam);
}

void PlayerApp::onSkinCommand(
    tt::core::CommandId cmd,
    std::wstring const& tag,
    float value,
    bool is_preview,
    SkinHost* sender)
{
  handleControlCommand(cmd, tag, value, is_preview, sender);
}

void PlayerApp::onSkinContextMenu(POINT screen_pt, SkinHost* sender)
{
  tt::win::applyAppTheme(config.ui_theme);
  if (sender == &lyric_win)
  {
    showLyricContextMenu(screen_pt);
    return;
  }
  showContextMenu(screen_pt, sender);
}

void PlayerApp::onSkinDropFiles(std::vector<std::filesystem::path> const& paths, SkinHost*, bool is_external_open)
{
  if (is_external_open)
    handleCmdlineFiles(paths);
  else
    handleDroppedPaths(paths, false);
}

void PlayerApp::onLedClick()
{
  config.countdown_time = !config.countdown_time;
  updateLiveState();
}

void PlayerApp::onMainInfoDoubleClick()
{
  auto* pl = playlists.activePlaylist();
  if (!pl || pl->tracks.empty())
    return;
  int idx = pl->playing_index;
  if (idx < 0 || idx >= static_cast<int>(pl->tracks.size()))
    idx = config.last_track_index;
  if (idx < 0 || idx >= static_cast<int>(pl->tracks.size()))
    idx = !pl->selected_indices.empty() ? pl->selected_indices.front() : 0;
  if (idx >= 0 && idx < static_cast<int>(pl->tracks.size()))
  {
    HWND owner = config.mini_mode ? mini_win.hwnd() : player_win.hwnd();
    if (showFilePropertiesDialog(instance, owner, *pl, idx, config.font_family, &config.mp3_read_priority))
    {
      playlist_view.invalidateLayoutCache();
      playlist_win.redraw();
    }
  }
}

void PlayerApp::onMainBlankDoubleClick()
{
  SkinHost* sender = config.mini_mode ? &mini_win : &player_win;
  handleControlCommand(tt::core::CommandId::ToggleMiniMode, L"mini", 1.0f, false, sender);
}

void PlayerApp::onPowerSuspend()
{
  audio.onPowerSuspend();
}

void PlayerApp::onPowerResume()
{
  audio.onPowerResume();
}

void PlayerApp::onMainWindowActivated()
{
  raiseVisibleSiblings();
}

void PlayerApp::onMainWindowClose()
{
  PostQuitMessage(0);
}

void PlayerApp::onAuxiliaryWindowClose(tt::skin::SkinWindowKind kind)
{
  if (kind == tt::skin::SkinWindowKind::Playlist)
  {
    config.show_playlist = false;
    playlist_win.setVisible(false);
  }
  else if (kind == tt::skin::SkinWindowKind::Equalizer)
  {
    config.show_equalizer = false;
    eq_win.setVisible(false);
  }
  else if (kind == tt::skin::SkinWindowKind::Lyric)
  {
    config.show_lyrics = false;
    applyWindowLyricsState();
  }
}

void PlayerApp::onTimer(UINT_PTR timer_id)
{
  if (timer_id == kTimerId)
    updateLiveState();
}

void PlayerApp::onPlaylistToolbarClick(int button_index, RECT button_screen_rect)
{
  HWND owner = playlist_win.hwnd() ? playlist_win.hwnd() : player_win.hwnd();
  int const dpi = owner ? tt::win::windowDpi(owner) : 96;
  int const icon_px = std::max(16, MulDiv(16, dpi, 96));

  HMENU menu = CreatePopupMenu();
  auto addItem = [&](UINT id, wchar_t const* text, UINT svg_id, bool checked = false, bool enabled = true) {
    UINT flags = MF_STRING | (checked ? MF_CHECKED : 0) | (enabled ? MF_ENABLED : MF_GRAYED);
    AppendMenuW(menu, flags, id, text);
    if (svg_id != 0)
      menu_icons.setMenuItemIcon(menu, id, instance, gfx, svg_id, icon_px);
  };

  auto* active_pl = playlists.activePlaylist();
  bool const has_sel = active_pl && !active_pl->selected_indices.empty();
  bool const has_tracks = active_pl && !active_pl->tracks.empty();
  bool const can_sort = active_pl && active_pl->tracks.size() > 1;
  int active_idx = 0;
  for (size_t i = 0; i < playlists.playlists().size(); ++i)
  {
    if (playlists.playlists()[i].id == playlists.activePlaylistId())
    {
      active_idx = static_cast<int>(i);
      break;
    }
  }

  switch (button_index)
  {
    case 0: // 添加
      addItem(detail::CmdOpenFiles, L"文件(&F)...", TT_IDR_SVG_OPEN_FILE);
      addItem(detail::CmdAddFolder, L"文件夹(&P)...", TT_IDR_SVG_OPEN_FOLDER);
      AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
      addItem(detail::CmdPlaylistTodoPlaceholder, L"添加 URL... (TODO)", 0, false, false);
      break;
    case 1: // 删除
      addItem(detail::CmdDeleteSelected, L"选中的文件(&S)", TT_IDR_SVG_DELETE, false, has_sel);
      addItem(detail::CmdDeleteDuplicates, L"重复的文件(&D)", 0, false, can_sort);
      addItem(detail::CmdDeleteInvalid, L"错误的文件(&I)", 0, false, has_tracks);
      AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
      addItem(detail::CmdClearPlaylist, L"全部删除(&A)", TT_IDR_SVG_DELETE, false, has_tracks);
      AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
      addItem(detail::CmdPlaylistDeleteFiles, L"物理删除(&P)", 0, false, !config.disable_delete_file && has_sel);
      break;
    case 2: // 列表（与左侧列表右键完全相同）
    {
      auto const& all_lists = playlists.playlists();
      addItem(detail::CmdNewPlaylist, L"新建列表(&N)", TT_IDR_SVG_PLAYLIST);
      addItem(detail::CmdImportM3u8, L"添加列表(&A)...", TT_IDR_SVG_OPEN_FILE);
      HMENU switch_sub = CreatePopupMenu();
      for (size_t i = 0; i < all_lists.size(); ++i)
      {
        bool const cur = (all_lists[i].id == playlists.activePlaylistId());
        AppendMenuW(switch_sub, MF_STRING | (cur ? MF_CHECKED : 0), detail::CmdSwitchListBase + static_cast<UINT>(i), all_lists[i].name.c_str());
      }
      AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(switch_sub), L"切换列表");
      addItem(detail::CmdExportM3u8, L"保存列表(&S)...", TT_IDR_SVG_SAVE);
      addItem(detail::CmdDeletePlaylist, L"删除列表(&D)", TT_IDR_SVG_DELETE, false, active_idx > 0);
      AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
      addItem(detail::CmdRenamePlaylist, L"重命名(&R)", TT_IDR_SVG_LYRIC_EDIT);
      AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
      addItem(detail::CmdSortPlaylistsByName, L"按名称排序", TT_IDR_SVG_FOLLOW_CURSOR, false, all_lists.size() > 2);
      break;
    }
    case 3: // 排序
      addItem(detail::CmdSortByTitle, L"按显示标题(&T)", 0, false, can_sort);
      addItem(detail::CmdSortByFilename, L"按文件名(&N)", 0, false, can_sort);
      addItem(detail::CmdSortByPath, L"按路径名(&P)", 0, false, can_sort);
      addItem(detail::CmdSortByAlbum, L"按专辑名(&A)", 0, false, can_sort);
      addItem(detail::CmdSortByRating, L"按星级(&R)", 0, false, can_sort);
      addItem(detail::CmdSortByFileTime, L"按文件时间(&T)", 0, false, can_sort);
      addItem(detail::CmdSortByTrackNum, L"按音轨序号(&I)", 0, false, can_sort);
      addItem(detail::CmdSortByDuration, L"按播放长度(&D)", 0, false, can_sort);
      AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
      addItem(detail::CmdSortShuffle, L"随机乱序(&S)", 0, false, can_sort);
      break;
    case 4: // 查找
      addItem(detail::CmdLocatePlaying, L"定位当前播放曲目", TT_IDR_SVG_FIND, false, active_pl && active_pl->playing_index >= 0);
      AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
      addItem(detail::CmdQuickLocate, L"快速定位...", TT_IDR_SVG_FIND, false, has_tracks);
      addItem(detail::CmdFindTrack, L"查找歌曲...", TT_IDR_SVG_FIND, false, has_tracks);
      addItem(detail::CmdFindNext, L"查找下一个\tF3", 0, false, has_tracks && playlist_find_query.hasAnyTerm());
      break;
    case 5: // 编辑
      addItem(detail::CmdSelectAll, L"全部选择(&A)", 0, false, has_tracks);
      addItem(detail::CmdInvertSelection, L"反向选择(&I)", 0, false, has_tracks);
      addItem(detail::CmdClearSelection, L"取消选择", 0, false, has_sel);
      AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
      addItem(detail::CmdFileProperties, L"文件属性...", TT_IDR_SVG_FILE_INFO, false, has_sel);
      break;
    case 6: // 模式
    {
      auto const cur_mode = playlists.playMode();
      addItem(detail::CmdModeSingle, L"单曲播放(&S)", TT_IDR_SVG_MODE_SINGLE, cur_mode == tt::playlist::PlayMode::Single);
      addItem(detail::CmdModeSingleLoop, L"单曲循环(&I)", TT_IDR_SVG_MODE_SINGLE_LOOP, cur_mode == tt::playlist::PlayMode::SingleLoop);
      addItem(detail::CmdModeSeq, L"顺序播放(&N)", TT_IDR_SVG_MODE_SEQ, cur_mode == tt::playlist::PlayMode::Sequential);
      addItem(detail::CmdModeLoop, L"循环播放(&C)", TT_IDR_SVG_MODE_LOOP, cur_mode == tt::playlist::PlayMode::Loop);
      addItem(detail::CmdModeRandom, L"随机播放(&R)", TT_IDR_SVG_MODE_RANDOM, cur_mode == tt::playlist::PlayMode::Random);
      AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
      addItem(detail::CmdFollowCursor, L"播放跟随光标", TT_IDR_SVG_FOLLOW_CURSOR, config.follow_cursor);
      addItem(detail::CmdAutoSwitchList, L"自动切换列表", TT_IDR_SVG_AUTO_SWITCH, config.auto_switch_list);
      break;
    }
    default:
      break;
  }

  SetForegroundWindow(owner);
  UINT const picked = static_cast<UINT>(TrackPopupMenuEx(
      menu, TPM_RETURNCMD | TPM_LEFTBUTTON,
      button_screen_rect.left, button_screen_rect.bottom, owner, nullptr));
  DestroyMenu(menu);
  if (picked == 0)
    return;

  if (picked >= detail::CmdSwitchListBase && picked < detail::CmdSkinFileBase)
  {
    auto const& all_lists = playlists.playlists();
    size_t const idx = picked - detail::CmdSwitchListBase;
    if (idx < all_lists.size())
      switchActivePlaylist(all_lists[idx].id);
    return;
  }

  switch (picked)
  {
    case detail::CmdOpenFiles: openFilesDialog(false); break;
    case detail::CmdAddFolder: openFolderDialog(); break;
    case detail::CmdDeleteSelected:
      if (active_pl)
      {
        playlists.removeTracks(active_pl->id, active_pl->selected_indices);
        playlist_win.redraw();
      }
      break;
    case detail::CmdPlaylistDeleteFiles:
      deleteSelectedFilesPhysically(playlist_win.hwnd());
      break;
    case detail::CmdDeleteDuplicates:
      if (active_pl)
      {
        std::vector<int> dup;
        for (size_t i = 0; i < active_pl->tracks.size(); ++i)
        {
          for (size_t j = 0; j < i; ++j)
          {
            if (active_pl->tracks[i].file == active_pl->tracks[j].file &&
                active_pl->tracks[i].begin_us == active_pl->tracks[j].begin_us)
            {
              dup.push_back(static_cast<int>(i));
              break;
            }
          }
        }
        if (!dup.empty())
        {
          playlists.removeTracks(active_pl->id, dup);
          playlist_win.redraw();
        }
      }
      break;
    case detail::CmdDeleteInvalid:
      if (active_pl)
      {
        std::vector<int> inv;
        for (size_t i = 0; i < active_pl->tracks.size(); ++i)
        {
          if (!active_pl->tracks[i].available)
            inv.push_back(static_cast<int>(i));
        }
        if (!inv.empty())
        {
          playlists.removeTracks(active_pl->id, inv);
          playlist_win.redraw();
        }
      }
      break;
    case detail::CmdClearPlaylist:
      playlists.clearPlaylist(playlists.activePlaylistId());
      playlist_win.redraw();
      break;
    case detail::CmdNewPlaylist:
    {
      auto const id = playlists.createPlaylist(L"新建列表");
      playlists.setActivePlaylistId(id);
      playlist_view.invalidateLayoutCache();
      playlist_win.redraw();
      int const new_idx = static_cast<int>(playlists.playlists().size()) - 1;
      playlist_win.beginPlaylistInlineEdit(
          new_idx, playlist_view.rowHeight(), playlist_view.leftPaneWidth(), L"新建列表",
          [this, id](std::wstring const& txt, bool accepted) {
            if (accepted && !txt.empty())
              playlists.renamePlaylist(id, txt);
            playlist_view.invalidateLayoutCache();
            playlist_win.redraw();
          });
      break;
    }
    case detail::CmdImportM3u8:
      importPlaylistFiles(owner);
      break;
    case detail::CmdExportM3u8:
      if (active_pl)
      {
        if (auto dst = tt::win::savePlaylistFileDialog(owner, active_pl->name))
          playlists.exportM3u8(active_pl->id, *dst);
      }
      break;
    case detail::CmdDeletePlaylist:
      if (playlists.removePlaylist(playlists.activePlaylistId()))
      {
        playlist_view.invalidateLayoutCache();
        playlist_win.redraw();
      }
      break;
    case detail::CmdSaveAllPlaylists:
      playlists.saveToDirectory(exeDirectory() / L"PlayList");
      break;
    case detail::CmdRenamePlaylist:
      if (active_pl)
      {
        if (auto new_name = detail::promptTextInput(instance, owner, L"重命名播放列表", active_pl->name))
        {
          playlists.renamePlaylist(active_pl->id, *new_name);
          playlist_win.redraw();
        }
      }
      break;
    case detail::CmdSortPlaylistsByName:
      playlists.sortPlaylistsByName(playlist_list_sort_ascending);
      playlist_list_sort_ascending = !playlist_list_sort_ascending;
      playlist_win.redraw();
      break;
    case detail::CmdSortByTitle:
    case detail::CmdSortByFilename:
    case detail::CmdSortByPath:
    case detail::CmdSortByAlbum:
    case detail::CmdSortByRating:
    case detail::CmdSortByFileTime:
    case detail::CmdSortByTrackNum:
    case detail::CmdSortByDuration:
    case detail::CmdSortShuffle:
      executePlaylistSort(picked);
      break;
    case detail::CmdRate0:
    case detail::CmdRate1:
    case detail::CmdRate2:
    case detail::CmdRate3:
    case detail::CmdRate4:
    case detail::CmdRate5:
      if (auto* pl = playlists.activePlaylist(); pl && !pl->selected_indices.empty())
      {
        int const stars = static_cast<int>(picked - detail::CmdRate0);
        for (int idx : pl->selected_indices)
        {
          if (idx >= 0 && idx < static_cast<int>(pl->tracks.size()))
            pl->tracks[static_cast<size_t>(idx)].rating = stars;
        }
        playlist_view.invalidateLayoutCache();
        playlist_win.redraw();
      }
      break;
    case detail::CmdModeSingle: setPlayMode(tt::playlist::PlayMode::Single); break;
    case detail::CmdModeSingleLoop: setPlayMode(tt::playlist::PlayMode::SingleLoop); break;
    case detail::CmdModeSeq: setPlayMode(tt::playlist::PlayMode::Sequential); break;
    case detail::CmdModeLoop: setPlayMode(tt::playlist::PlayMode::Loop); break;
    case detail::CmdModeRandom: setPlayMode(tt::playlist::PlayMode::Random); break;
    case detail::CmdFollowCursor:
      config.follow_cursor = !config.follow_cursor;
      break;
    case detail::CmdAutoSwitchList:
      config.auto_switch_list = !config.auto_switch_list;
      break;
    case detail::CmdQuickLocate:
      showPlaylistFindDialog(
          instance, owner, true, playlist_find_query,
          [this](PlaylistFindQuery const& q, bool select_all) { return executePlaylistFind(q, select_all); },
          config.font_family, tt::win::resolveDarkMode(config.ui_theme));
      break;
    case detail::CmdFindTrack:
      showPlaylistFindDialog(
          instance, owner, false, playlist_find_query,
          [this](PlaylistFindQuery const& q, bool select_all) { return executePlaylistFind(q, select_all); },
          config.font_family, tt::win::resolveDarkMode(config.ui_theme));
      break;
    case detail::CmdFindNext:
      if (playlist_find_query.hasAnyTerm())
        executePlaylistFind(playlist_find_query, playlist_find_query.quick);
      break;
    case detail::CmdFileProperties:
      if (active_pl && !active_pl->selected_indices.empty())
      {
        int const idx = active_pl->selected_indices.front();
        if (idx >= 0 && idx < static_cast<int>(active_pl->tracks.size()))
        {
          if (showFilePropertiesDialog(instance, owner, *active_pl, idx, config.font_family, &config.mp3_read_priority))
          {
            playlist_view.invalidateLayoutCache();
            playlist_win.redraw();
          }
        }
      }
      break;
    case detail::CmdLocatePlaying:
      if (active_pl && active_pl->playing_index >= 0)
      {
        playlist_view.ensureVisible(
            active_pl->playing_index,
            static_cast<int>(active_pl->tracks.size()),
            playlist_win.playlistListBoundsPublic().height);
        syncPlaylistScrollState();
        playlist_win.redraw();
      }
      break;
    case detail::CmdSelectAll:
      if (active_pl)
      {
        active_pl->selected_indices.clear();
        for (int i = 0; i < static_cast<int>(active_pl->tracks.size()); ++i)
          active_pl->selected_indices.push_back(i);
        playlist_win.redraw();
      }
      break;
    case detail::CmdInvertSelection:
      if (active_pl)
      {
        std::vector<int> inv;
        for (int i = 0; i < static_cast<int>(active_pl->tracks.size()); ++i)
        {
          if (std::find(active_pl->selected_indices.begin(), active_pl->selected_indices.end(), i) ==
              active_pl->selected_indices.end())
            inv.push_back(i);
        }
        active_pl->selected_indices = std::move(inv);
        playlist_win.redraw();
      }
      break;
    case detail::CmdClearSelection:
      if (active_pl)
      {
        active_pl->selected_indices.clear();
        playlist_win.redraw();
      }
      break;
    default:
      break;
  }
}

std::wstring PlayerApp::formatLabelWithHotKey(wchar_t const* label, int hotkey_command) const
{
  if (!label)
    return {};
  if (config.show_hotkey_in_tips && hotkey_command != 0)
  {
    for (auto const& b : config.hotkeys)
    {
      if (b.command == hotkey_command && !b.local.empty())
      {
        std::wstring const k = formatHotKeyChord(b.local);
        if (!k.empty())
          return std::wstring(label) + L" (" + k + L")";
        break;
      }
    }
  }
  return label;
}

std::wstring PlayerApp::getMenuCommandTip(UINT cmd_id)
{
  if (!config.menu_tips)
    return {};
  auto tip = [&](wchar_t const* desc, int hk_cmd = 0) {
    return formatLabelWithHotKey(desc, hk_cmd);
  };
  switch (cmd_id)
  {
    case detail::CmdOpenFiles: return tip(L"打开本地音频文件并添加到当前播放列表", hotkey_cmd::kOpenFiles);
    case detail::CmdAddFolder: return tip(L"将指定文件夹中的音频文件添加到当前播放列表", hotkey_cmd::kPlaylistAddFolder);
    case detail::CmdPlayPause: return tip(L"播放或暂停当前选中的曲目", hotkey_cmd::kPlayPause);
    case detail::CmdStop: return tip(L"停止当前播放", hotkey_cmd::kStop);
    case detail::CmdPrev: return tip(L"切换到上一首曲目", hotkey_cmd::kPrevTrack);
    case detail::CmdNext: return tip(L"切换到下一首曲目", hotkey_cmd::kNextTrack);
    case detail::CmdSeekBack5s: return tip(L"当前播放进度快退 5 秒", hotkey_cmd::kSeekBack);
    case detail::CmdSeekFwd5s: return tip(L"当前播放进度快进 5 秒", hotkey_cmd::kSeekForward);
    case detail::CmdCloseFile: return tip(L"关闭当前播放的文件", hotkey_cmd::kCloseFile);
    case detail::CmdVol100: return L"将音量设为 100%";
    case detail::CmdVol75: return L"将音量设为 75%";
    case detail::CmdVol50: return L"将音量设为 50%";
    case detail::CmdVol25: return L"将音量设为 25%";
    case detail::CmdMute: return tip(L"静音或取消静音", hotkey_cmd::kMute);
    case detail::CmdModeSingle: return L"播放完当前曲目后自动停止";
    case detail::CmdModeSingleLoop: return L"循环重复播放当前曲目";
    case detail::CmdModeSeq: return L"按列表顺序播放至末尾后停止";
    case detail::CmdModeLoop: return L"循环播放当前播放列表中的全部曲目";
    case detail::CmdModeRandom: return L"随机顺序播放当前播放列表中的曲目";
    case detail::CmdFollowCursor: return L"切换曲目时跟随播放列表选中光标";
    case detail::CmdAutoSwitchList: return L"列表播放完成后自动切换到下一个播放列表";
    case detail::CmdTogglePlaylist: return tip(L"显示或隐藏播放列表窗口", hotkey_cmd::kShowPlaylist);
    case detail::CmdToggleEqualizer: return tip(L"显示或隐藏均衡器窗口", hotkey_cmd::kShowEqualizer);
    case detail::CmdToggleLyricsPlaceholder: return tip(L"显示或隐藏歌词秀窗口", hotkey_cmd::kShowLyrics);
    case detail::CmdToggleMini: return tip(L"在标准界面与迷你模式之间切换", hotkey_cmd::kMiniMode);
    case detail::CmdMinimizePlayer: return tip(L"最小化播放器窗口", hotkey_cmd::kMinimizeOrRestore);
    case detail::CmdToggleTopmost: return tip(L"使播放器窗口始终保持在最前端", hotkey_cmd::kAlwaysOnTop);
    case detail::CmdRearrangeWindows: return L"将主面板与各子窗口重新吸附排列";
    case detail::CmdToggleDeskLrcMode: return tip(L"显示或隐藏独立桌面歌词", hotkey_cmd::kToggleDesktopLyrics);
    case detail::CmdLockDeskLrc: return tip(L"锁定或解锁桌面歌词（锁定后鼠标穿透）", hotkey_cmd::kToggleDesktopLyricLock);
    case detail::CmdLyricAdjustCurAdv: return tip(L"将当前行歌词提前 0.5 秒", hotkey_cmd::kLyricAdjustCurEarlier);
    case detail::CmdLyricAdjustCurDel: return tip(L"将当前行歌词延后 0.5 秒", hotkey_cmd::kLyricAdjustCurLater);
    case detail::CmdLyricAdjustAfterAdv: return tip(L"将当前行及之后的所有歌词提前 0.5 秒", hotkey_cmd::kLyricAdjustAfterEarlier);
    case detail::CmdLyricAdjustAfterDel: return tip(L"将当前行及之后的所有歌词延后 0.5 秒", hotkey_cmd::kLyricAdjustAfterLater);
    case detail::CmdLyricAdjustAllAdv: return tip(L"将整首歌词全部提前 0.5 秒", hotkey_cmd::kLyricAdjustAllEarlier);
    case detail::CmdLyricAdjustAllDel: return tip(L"将整首歌词全部延后 0.5 秒", hotkey_cmd::kLyricAdjustAllLater);
    case detail::CmdLyricAdjustAllCustom: return tip(L"输入自定义毫秒数整体调整歌词时间", hotkey_cmd::kLyricAdjustAllDialog);
    case detail::CmdOptionsPlaceholder: return tip(L"打开千千静听选项设置窗口", hotkey_cmd::kOptions);
    case detail::CmdVisualStarfield: return L"切换视觉效果为梦幻星空";
    case detail::CmdVisualSpectrum: return L"切换视觉效果为频谱分析";
    case detail::CmdVisualOscilloscope: return L"切换视觉效果为示波显示";
    case detail::CmdVisualAlbumCover: return L"在视觉区域显示当前曲目的专辑封面";
    case detail::CmdVisualOff: return L"关闭视觉效果显示";
    case detail::CmdVisualOptions: return L"打开视觉效果选项设置";
    case detail::CmdFullscreenLyrics: return L"以纯歌词全屏模式显示";
    case detail::CmdFullscreenVisual: return L"以纯视觉效果全屏模式显示";
    case detail::CmdFullscreenCombined: return L"同时全屏显示视觉效果与歌词";
    case detail::CmdFsLyricFadeCurrent: return L"切换全屏歌词当前行淡入淡出过渡";
    case detail::CmdFsLyricKaraoke: return L"切换全屏歌词卡拉OK逐字推进效果";
    case detail::CmdFsLyricTransparent: return L"纯歌词全屏时背景透明并穿透鼠标点击";
    case detail::CmdFsLyricAutoFont: return L"根据屏幕宽度自动缩放过长的全屏歌词";
    case detail::CmdFsToggleDisplayMode: return L"在全屏模式与无边框窗口模式之间切换";
    case detail::CmdFullscreenExit: return tip(L"退出全屏显示模式", hotkey_cmd::kToggleFullscreen);
    case detail::CmdFullscreenOptions: return L"打开全屏显示选项设置";
    case detail::CmdDeleteSelected: return L"从播放列表中移除选中的曲目";
    case detail::CmdDeleteDuplicates: return L"删除当前列表中路径重复的曲目";
    case detail::CmdDeleteInvalid: return L"清理当前列表中文件已不存在的无效曲目";
    case detail::CmdClearPlaylist: return L"清空当前播放列表中的全部曲目";
    case detail::CmdPlaylistDeleteFiles: return L"将选中曲目的音频文件删除到回收站";
    case detail::CmdImportM3u8: return L"导入外部 M3U / M3U8 播放列表文件";
    case detail::CmdExportM3u8: return L"将当前播放列表导出保存为 M3U8 文件";
    case detail::CmdNewPlaylist: return L"新建一个空白播放列表";
    case detail::CmdDeletePlaylist: return L"删除选中的播放列表";
    case detail::CmdRenamePlaylist: return L"重命名选中的播放列表";
    case detail::CmdSortPlaylistsByName: return L"按列表名称正序/倒序排列左侧播放列表";
    case detail::CmdSortByTitle: return L"按显示标题正序/倒序排列曲目";
    case detail::CmdSortByFilename: return L"按文件名正序/倒序排列曲目";
    case detail::CmdSortByPath: return L"按完整路径正序/倒序排列曲目";
    case detail::CmdSortByAlbum: return L"按专辑名正序/倒序排列曲目";
    case detail::CmdSortByRating: return L"按星级评级正序/倒序排列曲目";
    case detail::CmdSortByFileTime: return L"按文件修改时间正序/倒序排列曲目";
    case detail::CmdSortByTrackNum: return L"按音轨序号正序/倒序排列曲目";
    case detail::CmdSortByDuration: return L"按播放时长正序/倒序排列曲目";
    case detail::CmdSortShuffle: return L"将当前播放列表曲目随机打乱顺序";
    case detail::CmdLocatePlaying: return L"快速滚动并定位到当前正在播放的曲目";
    case detail::CmdQuickLocate: return tip(L"打开快速定位框实时筛选曲目", hotkey_cmd::kPlaylistQuickLocate);
    case detail::CmdFindTrack: return tip(L"按标题/艺术家/专辑条件查找曲目", hotkey_cmd::kPlaylistFind);
    case detail::CmdFindNext: return tip(L"按上次查找条件继续定位下一首匹配曲目", hotkey_cmd::kPlaylistFindNext);
    case detail::CmdSelectAll: return L"选中当前播放列表中的全部曲目";
    case detail::CmdInvertSelection: return L"反向选中当前播放列表中的曲目";
    case detail::CmdClearSelection: return L"取消当前播放列表中的全部选中状态";
    case detail::CmdFileProperties:
    case detail::CmdCurrentFileProperties: return tip(L"查看当前曲目的音频信息与内嵌封面", hotkey_cmd::kFileProperties);
    case detail::CmdPlaySelectedTrack: return L"立即播放当前选中的曲目";
    case detail::CmdBrowseFile: return L"在 Windows 资源管理器中打开文件所在目录";
    case detail::CmdEqToggle: return tip(L"启用或关闭 10 段均衡器", hotkey_cmd::kToggleEq);
    case detail::CmdEqReset: return L"将均衡器各频段重设为平坦 0 dB";
    case detail::CmdAbout: return L"查看关于千千静听 (TTPlayer-Rebuild) 的信息";
    case detail::CmdExit: return tip(L"退出千千静听", hotkey_cmd::kExit);
    default: return {};
  }
}

std::wstring PlayerApp::getSkinTooltipText(std::wstring_view tag)
{
  if (tag == L"play") return formatLabelWithHotKey(L"播放", hotkey_cmd::kPlayPause);
  if (tag == L"pause") return formatLabelWithHotKey(L"暂停", hotkey_cmd::kPlayPause);
  if (tag == L"stop") return formatLabelWithHotKey(L"停止", hotkey_cmd::kStop);
  if (tag == L"prev") return formatLabelWithHotKey(L"上一首", hotkey_cmd::kPrevTrack);
  if (tag == L"next") return formatLabelWithHotKey(L"下一首", hotkey_cmd::kNextTrack);
  if (tag == L"open") return formatLabelWithHotKey(L"打开文件", hotkey_cmd::kOpenFiles);
  if (tag == L"mute" || tag == L"unmute") return formatLabelWithHotKey(config.muted ? L"取消静音" : L"静音", hotkey_cmd::kMute);
  if (tag == L"playlist") return formatLabelWithHotKey(L"播放列表", hotkey_cmd::kShowPlaylist);
  if (tag == L"equalizer") return formatLabelWithHotKey(L"均衡器", hotkey_cmd::kShowEqualizer);
  if (tag == L"lyric") return formatLabelWithHotKey(L"歌词秀", hotkey_cmd::kShowLyrics);
  if (tag == L"mini") return formatLabelWithHotKey(L"迷你模式", hotkey_cmd::kMiniMode);
  if (tag == L"minimize") return formatLabelWithHotKey(L"最小化", hotkey_cmd::kMinimizeOrRestore);
  if (tag == L"close" || tag == L"exit") return formatLabelWithHotKey(L"关闭", hotkey_cmd::kExit);
  if (tag == L"set") return formatLabelWithHotKey(L"千千选项", hotkey_cmd::kOptions);
  if (tag == L"ontop") return L"总在最前";
  if (tag == L"desklrc") return formatLabelWithHotKey(L"桌面歌词", hotkey_cmd::kToggleDesktopLyrics);
  if (tag == L"enabled") return formatLabelWithHotKey(config.eq.enabled ? L"关闭均衡器" : L"开启均衡器", hotkey_cmd::kToggleEq);
  if (tag == L"reset") return L"重设均衡器";
  if (tag == L"profile") return L"均衡器配置文件";
  if (tag == L"progress") return L"播放进度";
  if (tag == L"volume") return L"音量调节";
  if (tag == L"balance")
  {
    if (config.balance == 0)
      return L"平衡居中";
    if (config.balance < 0)
      return L"偏左 " + std::to_wstring(-config.balance) + L"%";
    return L"偏右 " + std::to_wstring(config.balance) + L"%";
  }
  if (tag == L"surround")
  {
    if (config.surround <= 0)
      return L"环绕关";
    return L"环绕 " + std::to_wstring(config.surround);
  }
  if (tag.rfind(L"mode_", 0) == 0)
  {
    switch (playlists.playMode())
    {
      case tt::playlist::PlayMode::Single: return L"单曲播放";
      case tt::playlist::PlayMode::SingleLoop: return L"单曲循环";
      case tt::playlist::PlayMode::Sequential: return L"顺序播放";
      case tt::playlist::PlayMode::Loop: return L"循环播放";
      case tt::playlist::PlayMode::Random: return L"随机播放";
    }
  }
  return {};
}

std::wstring PlayerApp::getPlaylistRowTooltipText(int index)
{
  if (!config.item_tips)
    return {};
  auto const* pl = playlists.activePlaylist();
  if (!pl || index < 0 || index >= static_cast<int>(pl->tracks.size()))
    return {};
  auto const& item = pl->tracks[static_cast<size_t>(index)];

  std::wstring ext = item.file.extension().wstring();
  if (!ext.empty() && ext.front() == L'.')
    ext.erase(ext.begin());
  for (wchar_t& ch : ext)
    ch = static_cast<wchar_t>(std::towupper(ch));

  std::wstring fmt_line = ext;
  if (item.sample_rate > 0)
  {
    std::wstring const khz = detail::formatSampleRateKhz(item.sample_rate);
    fmt_line += tt::core::formatString(
        L" %ls %dKbps %ls",
        khz.c_str(),
        item.bitrate_kbps,
        detail::formatChannelLabel(item.channels).c_str());
  }

  std::wstring dur_line;
  if (item.duration_us > 0)
  {
    int const ds = static_cast<int>(item.duration_us / 1000000LL);
    dur_line = tt::core::formatString(L"%d:%02d", ds / 60, ds % 60);
  }

  std::wstring tip;
  tip += L"标　题: " + (item.title.empty() ? item.displayTitle() : item.title) + L"\r\n";
  if (!item.artist.empty())
    tip += L"艺术家: " + item.artist + L"\r\n";
  if (!item.album.empty())
    tip += L"专　辑: " + item.album + L"\r\n";
  if (!fmt_line.empty())
    tip += L"格　式: " + fmt_line + L"\r\n";
  if (!dur_line.empty())
    tip += L"长　度: " + dur_line + L"\r\n";
  tip += L"文件名: " + item.file.wstring();
  return tip;
}

std::vector<SkinHost*> const& PlayerApp::getSkinSiblings()
{
  return all_windows;
}

int PlayerApp::hitTestPlaylistList(tt::core::PointI pt, tt::core::RectI const& list_bounds)
{
  return playlist_view.hitTestListIndex(pt, list_bounds, static_cast<int>(playlists.playlists().size()));
}

void PlayerApp::switchActivePlaylist(std::uint64_t new_id)
{
  if (auto* old_pl = playlists.activePlaylist(); old_pl && old_pl->id != new_id)
  {
    old_pl->scroll_offset_y = playlist_view.scrollOffset();
    old_pl->has_scroll_offset = true;
  }
  playlists.setActivePlaylistId(new_id);
  playlist_view.invalidateLayoutCache();
  if (auto const* new_pl = playlists.activePlaylist(); new_pl && new_pl->has_scroll_offset)
  {
    int const vh = std::max(1, playlist_win.playlistListBoundsPublic().height);
    playlist_view.setScrollOffset(new_pl->scroll_offset_y, static_cast<int>(new_pl->tracks.size()), vh);
    syncPlaylistScrollState();
  }
  else
  {
    scrollToActivePlaylistLastTrack();
  }
  playlist_win.redraw();
}

bool PlayerApp::isInPlaylistLeftPane(tt::core::PointI pt, tt::core::RectI const& list_bounds)
{
  return list_bounds.contains(pt) && pt.x < (list_bounds.left() + playlist_view.leftPaneWidth());
}

void PlayerApp::onPlaylistPaneFocus(bool left_pane)
{
  playlist_view.setFocusedPane(
      left_pane ? PlaylistView::FocusedPane::Left : PlaylistView::FocusedPane::Right);
}

void PlayerApp::onPlaylistListClick(int list_index)
{
  auto const& all = playlists.playlists();
  if (list_index >= 0 && list_index < static_cast<int>(all.size()))
    switchActivePlaylist(all[static_cast<size_t>(list_index)].id);
}

int PlayerApp::hitTestPlaylistRow(tt::core::PointI pt, tt::core::RectI const& list_bounds)
{
  auto const* pl = playlists.activePlaylist();
  return playlist_view.hitTestRow(pt, list_bounds, pl ? static_cast<int>(pl->tracks.size()) : 0);
}

void PlayerApp::onPlaylistRowClick(int index, bool ctrl, bool shift)
{
  if (auto* pl = playlists.activePlaylist())
  {
    if (index < 0 && config.follow_cursor && !pl->selected_indices.empty())
      return;
    playlist_view.handleClick(*pl, index, ctrl, shift);
  }
}

void PlayerApp::onPlaylistRowDoubleClick(int index)
{
  playTrackAt(playlists.activePlaylistId(), index);
}

void PlayerApp::onPlaylistWheel(int delta_y, int view_height)
{
  auto const* pl = playlists.activePlaylist();
  playlist_view.scrollBy(delta_y, pl ? static_cast<int>(pl->tracks.size()) : 0, view_height);
  syncPlaylistScrollState();
}

void PlayerApp::onPlaylistScrollToRatio(float ratio_0_to_1, int view_height)
{
  auto const* pl = playlists.activePlaylist();
  int const total = pl ? static_cast<int>(pl->tracks.size()) : 0;
  int const max_scroll = std::max(0, total * playlist_view.rowHeight() - std::max(0, view_height));
  playlist_view.setScrollOffset(
      static_cast<int>(std::lround(std::clamp(ratio_0_to_1, 0.0f, 1.0f) * static_cast<float>(max_scroll))),
      total, view_height);
  syncPlaylistScrollState();
}

bool PlayerApp::isPlaylistRowSelected(int index)
{
  auto const* pl = playlists.activePlaylist();
  if (!pl)
    return false;
  return std::find(pl->selected_indices.begin(), pl->selected_indices.end(), index) != pl->selected_indices.end();
}

void PlayerApp::syncPlaylistScrollState()
{
  auto const* pl = playlists.activePlaylist();
  int const total = pl ? static_cast<int>(pl->tracks.size()) : 0;
  int const total_h = total * playlist_view.rowHeight();
  int const view_h = std::max(1, playlist_win.playlistListBoundsPublic().height);
  int const max_scroll = std::max(0, total_h - view_h);
  auto& rs = playlist_win.renderState();
  rs.playlist_scroll_ratio = (max_scroll > 0)
      ? std::clamp(static_cast<float>(playlist_view.scrollOffset()) / static_cast<float>(max_scroll), 0.0f, 1.0f)
      : 0.0f;
  rs.playlist_thumb_ratio = (total_h > view_h)
      ? std::clamp(static_cast<float>(view_h) / static_cast<float>(total_h), 0.1f, 1.0f)
      : 1.0f;
}

bool PlayerApp::isOnPlaylistSplitter(tt::core::PointI pt, tt::core::RectI const& list_bounds)
{
  return playlist_view.isOnSplitter(pt, list_bounds);
}

void PlayerApp::onPlaylistSplitterDrag(int new_left_width, int total_list_width)
{
  playlist_view.setLeftPaneWidth(new_left_width, total_list_width);
}

bool PlayerApp::loadSkin(std::filesystem::path const& path)
{
  tt::skin::SkinArchive const* fb = default_skin_archive.empty() ? nullptr : &default_skin_archive;
  auto loaded = tt::skin::SkinLoader::loadFromPath(path, fb);
  if (!loaded.valid)
  {
    TT_LOG_WARN(L"Failed to load skin '%ls'", path.c_str());
    return false;
  }
  if (current_skin.valid)
    detail::saveSkinSidecarXml(config.skin_path, player_win, mini_win, playlist_win, eq_win, lyric_win, config, current_skin.playlist_colors, current_skin.visual_colors, current_skin.lyric_colors);
  config.skin_path = path.wstring();
  applySkinModel(std::move(loaded), path.filename().wstring());
  if (!detail::loadSkinSidecarXml(config.skin_path, player_win, mini_win, playlist_win, eq_win, lyric_win, current_skin.playlist_colors, current_skin.visual_colors, current_skin.lyric_colors, config.playlist_font_family, config.playlist_font_size, config.lyric_font_family, config.lyric_font_size) && player_win.hwnd())
    layoutDefaultWindowPositions();
  applyFontSettings();
  playlist_view.invalidateLayoutCache();
  if (player_win.isVisible() || mini_win.isVisible())
    applyWindowLyricsState();
  notifyOptionsDialogSkinChanged();
  return true;
}

bool PlayerApp::loadDefaultSkin()
{
  if (default_skin_archive.empty())
    return false;
  auto loaded = tt::skin::SkinLoader::loadFromArchive(default_skin_archive);
  if (!loaded.valid)
    return false;
  if (current_skin.valid)
    detail::saveSkinSidecarXml(config.skin_path, player_win, mini_win, playlist_win, eq_win, lyric_win, config, current_skin.playlist_colors, current_skin.visual_colors, current_skin.lyric_colors);
  config.skin_path = L"<DEFAULT_SKIN>";
  applySkinModel(std::move(loaded), L"<默认皮肤>");
  if (!detail::loadSkinSidecarXml(config.skin_path, player_win, mini_win, playlist_win, eq_win, lyric_win, current_skin.playlist_colors, current_skin.visual_colors, current_skin.lyric_colors, config.playlist_font_family, config.playlist_font_size, config.lyric_font_family, config.lyric_font_size) && player_win.hwnd())
    layoutDefaultWindowPositions();
  applyFontSettings();
  playlist_view.invalidateLayoutCache();
  if (player_win.isVisible() || mini_win.isVisible())
    applyWindowLyricsState();
  notifyOptionsDialogSkinChanged();
  return true;
}

void PlayerApp::applySkinModel(tt::skin::SkinModel model_in, std::wstring const& skin_label)
{
  current_skin = std::move(model_in);
  current_skin_label = skin_label;
  skin_bitmaps.loadFromModel(current_skin);
  skin_bitmaps.loadAppIcon(instance, TT_IDR_APP_ICON);
  playlist_view.setFontFamily(config.font_family);
  playlist_view.invalidateLayoutCache();

  for (SkinHost* h : all_windows)
  {
    h->renderState().ui_font_family = config.font_family;
    h->setModel(&current_skin, &skin_bitmaps);
  }
  desktop_lyrics_win.setSkin(&current_skin, &skin_bitmaps);

  syncPlaylistScrollState();
  updateEqSlidersFromConfig();
  updateLiveState();
}

void PlayerApp::layoutDefaultWindowPositions()
{
  if (!player_win.hwnd())
    return;

  HMONITOR mon = MonitorFromWindow(player_win.hwnd(), MONITOR_DEFAULTTONEAREST);
  MONITORINFO mi{};
  mi.cbSize = sizeof(mi);
  int start_x = 120;
  int start_y = 100;
  if (GetMonitorInfoW(mon, &mi))
  {
    start_x = mi.rcWork.left + 120;
    start_y = mi.rcWork.top + 80;
  }

  player_win.setPosition(start_x, start_y);
  RECT pr{};
  GetWindowRect(player_win.hwnd(), &pr);

  eq_win.setPosition(pr.left, pr.bottom);
  RECT er{};
  GetWindowRect(eq_win.hwnd(), &er);

  playlist_win.setPosition(pr.left, eq_win.isVisible() ? er.bottom : pr.bottom);
  lyric_win.setPosition(pr.right, pr.top);
}

void PlayerApp::syncConfigFromWindows()
{
  if (player_win.hwnd())
  {
    POINT p = player_win.position();
    config.player_pos = {true, p.x, p.y};
  }
  if (mini_win.hwnd())
  {
    POINT p = mini_win.position();
    config.mini_pos = {true, p.x, p.y};
  }
  if (playlist_win.hwnd())
  {
    POINT p = playlist_win.position();
    tt::core::SizeI const dsz = playlist_win.activeDesignSize();
    config.playlist_pos = {true, p.x, p.y, dsz.width, dsz.height};
    config.playlist_left_width = playlist_view.leftPaneWidth();
  }
  if (eq_win.hwnd())
  {
    POINT p = eq_win.position();
    config.eq_pos = {true, p.x, p.y};
  }
  if (lyric_win.hwnd() && lyric_win.isVisible())
  {
    POINT p = lyric_win.position();
    tt::core::SizeI const dsz = lyric_win.activeDesignSize();
    if (lyric_win.renderState().mini_lyric_mode)
      config.mini_lyric_pos = {true, p.x, p.y, dsz.width, dsz.height};
    else
      config.lyric_pos = {true, p.x, p.y, dsz.width, dsz.height};
  }
  if (desktop_lyrics_win.controlHwnd())
  {
    RECT const r = desktop_lyrics_win.bounds();
    config.desklrc_pos = {true, r.left, r.top, r.right - r.left, r.bottom - r.top};
  }
  config.last_playlist_id = playlists.activePlaylistId();
  if (auto const* pl = playlists.activePlaylist())
  {
    if (pl->playing_index >= 0)
      config.last_track_index = pl->playing_index;
  }
  detail::saveSkinSidecarXml(config.skin_path, player_win, mini_win, playlist_win, eq_win, lyric_win, config, current_skin.playlist_colors, current_skin.visual_colors, current_skin.lyric_colors);
}

int PlayerApp::resolveConfiguredDeviceId() const
{
  if (config.output_device_uid.empty())
    return -1;
  auto const devs = audio.enumerateDevices(config.output_mode);
  for (auto const& d : devs)
  {
    if (d.id == -1)
      continue;
    std::wstring const& uid = !d.driver.empty() ? d.driver : d.name;
    if (uid == config.output_device_uid)
      return d.id;
  }
  return -1;
}

void PlayerApp::reopenAudioOutputAndResume(bool reselect_device)
{
  auto const snap = audio.snapshot();
  bool const was_playing = (snap.state == tt::audio::AudioState::Playing);
  bool const was_paused = (snap.state == tt::audio::AudioState::Paused);
  tt::audio::TimeUs const resume_us = std::max<tt::audio::TimeUs>(0, snap.audible_us);
  if (reselect_device)
    audio.selectDevice(config.output_mode, resolveConfiguredDeviceId());
  if (was_playing || was_paused)
  {
    if (auto const* ppl = playlists.playingPlaylist();
        ppl && ppl->playing_index >= 0 && ppl->playing_index < static_cast<int>(ppl->tracks.size()))
    {
      auto const& cur_item = ppl->tracks[static_cast<size_t>(ppl->playing_index)];
      active_audio_gen = audio.open(cur_item.toTrackRef(), was_playing, false);
      if (resume_us > 0)
        audio.seek(resume_us);
    }
  }
}

void PlayerApp::playTrackAt(std::uint64_t playlist_id, int index, bool is_auto_switch)
{
  pending_next_at.reset();
  auto* pl = playlists.findPlaylist(playlist_id);
  if (!pl || index < 0 || index >= static_cast<int>(pl->tracks.size()))
    return;

  playlists.setPlayingTrack(playlist_id, index);
  if (playlists.probeTrackMetadata(playlist_id, index, true))
    playlist_view.invalidateLayoutCache();
  auto const& item = pl->tracks[static_cast<size_t>(index)];

  std::wstring dur_str;
  if (item.duration_us > 0)
  {
    int const ds = static_cast<int>(item.duration_us / 1000000LL);
    dur_str = tt::core::formatString(L"%d:%02d", ds / 60, ds % 60);
  }
  current_track_title = tt::core::formatString(L"%d. %ls", index + 1, item.displayTitle().c_str());
  current_taskbar_title = item.displayTitle();
  current_duration_us = item.duration_us;
  current_track_channels = item.channels;

  // Load synchronized lyrics (sidecar -> embedded tag -> search_dirs)
  {
    tt::core::TextEncoding enc_hint = tt::core::TextEncoding::Auto;
    switch (config.lyric_encoding)
    {
      case 1: enc_hint = tt::core::TextEncoding::Utf8; break;
      case 2: enc_hint = tt::core::TextEncoding::Gbk; break;
      case 3: enc_hint = tt::core::TextEncoding::Big5; break;
      case 4: enc_hint = tt::core::TextEncoding::ShiftJis; break;
      case 5: enc_hint = tt::core::TextEncoding::Utf16Le; break;
      default: enc_hint = tt::core::TextEncoding::Auto; break;
    }
    if (lyric_editor.isOpen())
      lyric_editor.close(false);
    if (config.lyric_auto_load)
    {
      auto loaded = tt::lyrics::loadLyricsForTrack(
          item.file, item.artist, item.title, config.lyric_search_dirs, enc_hint,
          false, config.lyric_trim_spaces);
      current_lyrics = std::move(loaded.lyrics);
      current_lyric_file_path = std::move(loaded.file_path);
    }
    else
    {
      current_lyrics.clear();
      current_lyric_file_path.clear();
    }
    current_lyrics_modified = false;
    current_lyric_advance_us = 0;
    tt::playlist::TitleFormatOptions fmt_opts;
    fmt_opts.show_number = false;
    fmt_opts.use_tag_format = config.tag_format;
    fmt_opts.tag_format = config.tag_title_format;
    fmt_opts.default_format = config.default_title_format;
    std::wstring const pl_title = tt::playlist::formatPlaylistTitle(item, fmt_opts, index);
    desktop_lyrics_win.setFallbackText(pl_title);
    desktop_lyrics_win.setLyrics(&current_lyrics);
    applyDesktopLyricsConfig();
    applyWindowLyricsState();
  }
  if (auto cover = tt::audio::readEmbeddedCover(item.file))
  {
    tt::win::DecodedBitmap decoded;
    if (tt::win::decodeImageFromMemory(cover->data, 0, false, decoded))
    {
      fullscreen_win.setCoverBitmap(&decoded);
      skin_bitmaps.setDynamicBitmap(L"__LIVE_COVER__", std::move(decoded));
    }
    else
    {
      fullscreen_win.clearCoverBitmap();
      skin_bitmaps.clearDynamicBitmap(L"__LIVE_COVER__");
    }
  }
  else
  {
    fullscreen_win.clearCoverBitmap();
    skin_bitmaps.clearDynamicBitmap(L"__LIVE_COVER__");
  }
  if (item.sample_rate > 0)
  {
    std::wstring ext = item.file.extension().wstring();
    if (!ext.empty() && ext.front() == L'.')
      ext.erase(ext.begin());
    for (wchar_t& ch : ext)
      ch = static_cast<wchar_t>(std::towupper(ch));
    std::wstring const khz = detail::formatSampleRateKhz(item.sample_rate);
    current_track_status = tt::core::formatString(
        L"%ls %ls %dKbps %ls",
        ext.c_str(),
        khz.c_str(),
        item.bitrate_kbps,
        detail::formatChannelLabel(item.channels).c_str());
  }
  else
  {
    current_track_status.clear();
  }

  info_items.clear();
  info_items.push_back(current_track_title);
  if (!item.title.empty())
    info_items.push_back(L"标题: " + item.title);
  if (!item.artist.empty())
    info_items.push_back(L"艺术家: " + item.artist);
  if (!item.album.empty())
    info_items.push_back(L"专辑: " + item.album);
  if (!dur_str.empty())
    info_items.push_back(L"长度: " + dur_str);
  if (!current_track_status.empty())
    info_items.push_back(L"格式: " + current_track_status);
  info_item_index = 0;
  info_hold_ticks = 0;
  info_vertical_offset = 0.0f;
  for (SkinHost* host : {&player_win, &mini_win})
    host->renderState().info_scroll_px = 0.0f;

  player_win.renderState().info_scroll_px = 0.0f;
  mini_win.renderState().info_scroll_px = 0.0f;
  active_audio_gen = audio.open(item.toTrackRef(), true, is_auto_switch);

  if (playlist_win.isVisible())
  {
    playlist_win.redraw();
  }
  updateLiveState();

  if (config.tips_on_open && tray_added && player_win.hwnd())
  {
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = player_win.hwnd();
    nid.uID = detail::kTrayIconId;
    nid.uFlags = NIF_INFO;
    nid.dwInfoFlags = NIIF_INFO | NIIF_NOSOUND;
    wcsncpy_s(nid.szInfoTitle, L"正在播放", _TRUNCATE);
    wcsncpy_s(nid.szInfo, item.displayTitle().c_str(), _TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY, &nid);
  }
}

void PlayerApp::playPauseToggle()
{
  auto const snap = audio.snapshot();
  if (snap.state == tt::audio::AudioState::Playing)
  {
    audio.pause();
  }
  else if (snap.state == tt::audio::AudioState::Paused)
  {
    audio.resume();
  }
  else
  {
    auto* pl = playlists.playingPlaylist();
    if (!pl || pl->tracks.empty())
      pl = playlists.activePlaylist();
    if (pl && !pl->tracks.empty())
    {
      int idx = 0;
      if (pl->playing_index >= 0 && pl->playing_index < static_cast<int>(pl->tracks.size()))
        idx = pl->playing_index;
      else if (pl->last_track_index >= 0 && pl->last_track_index < static_cast<int>(pl->tracks.size()))
        idx = pl->last_track_index;
      playTrackAt(pl->id, idx);
      if (pending_resume_pos_us > 0 && current_duration_us > 0 && pending_resume_pos_us < current_duration_us)
      {
        audio.seek(pending_resume_pos_us);
        pending_resume_pos_us = 0;
      }
    }
    else
    {
      openFilesDialog(false);
    }
  }
  updateLiveState();
}

void PlayerApp::stopPlayback()
{
  pending_next_at.reset();
  active_audio_gen = 0;
  audio.stop();
  updateLiveState();
}

void PlayerApp::playNext(bool auto_advance)
{
  if (auto_advance && config.follow_cursor)
  {
    if (auto* apl = playlists.activePlaylist(); apl && !apl->selected_indices.empty())
    {
      int const target = apl->selected_indices.front();
      apl->selected_indices.clear();
      apl->focused_index = -1;
      playTrackAt(apl->id, target, auto_advance);
      playlist_view.ensureVisible(
          target,
          static_cast<int>(apl->tracks.size()),
          playlist_win.playlistListBoundsPublic().height);
      syncPlaylistScrollState();
      playlist_win.redraw();
      return;
    }
  }

  if (auto next_idx = playlists.advanceNext(auto_advance))
  {
    if (!auto_advance)
    {
      if (auto* pl = playlists.playingPlaylist())
      {
        pl->selected_indices.clear();
        pl->focused_index = -1;
      }
    }
    playTrackAt(playlists.playingPlaylistId(), *next_idx, auto_advance);
    if (auto const* pl = playlists.playingPlaylist(); pl && pl->id == playlists.activePlaylistId())
    {
      playlist_view.ensureVisible(
          *next_idx,
          static_cast<int>(pl->tracks.size()),
          playlist_win.playlistListBoundsPublic().height);
      syncPlaylistScrollState();
      playlist_win.redraw();
    }
  }
  else if (auto_advance && config.auto_switch_list && playlists.playlists().size() > 1)
  {
    auto const& all = playlists.playlists();
    size_t cur_pos = 0;
    for (size_t i = 0; i < all.size(); ++i)
    {
      if (all[i].id == playlists.playingPlaylistId())
      {
        cur_pos = i;
        break;
      }
    }
    for (size_t step = 1; step < all.size(); ++step)
    {
      size_t const cand = (cur_pos + step) % all.size();
      if (!all[cand].tracks.empty())
      {
        playlists.setActivePlaylistId(all[cand].id);
        playlist_view.invalidateLayoutCache();
        playTrackAt(all[cand].id, 0, auto_advance);
        playlist_win.redraw();
        return;
      }
    }
    stopPlayback();
  }
  else if (auto_advance)
  {
    stopPlayback();
  }
}

void PlayerApp::playPrev()
{
  if (auto prev_idx = playlists.advancePrev())
  {
    if (auto* pl = playlists.playingPlaylist())
    {
      pl->selected_indices.clear();
      pl->focused_index = -1;
    }
    playTrackAt(playlists.playingPlaylistId(), *prev_idx);
    if (auto const* pl = playlists.playingPlaylist(); pl && pl->id == playlists.activePlaylistId())
    {
      playlist_view.ensureVisible(
          *prev_idx,
          static_cast<int>(pl->tracks.size()),
          playlist_win.playlistListBoundsPublic().height);
      syncPlaylistScrollState();
      playlist_win.redraw();
    }
  }
}

void PlayerApp::openFilesDialog(bool replace_playlist)
{
  auto files = tt::win::openAudioFilesDialog(player_win.hwnd(), true);
  if (files.empty())
    return;

  auto const pid = playlists.activePlaylistId();
  if (replace_playlist)
    playlists.clearPlaylist(pid);

  int first_added = -1;
  auto* pl = playlists.findPlaylist(pid);
  if (pl)
    first_added = static_cast<int>(pl->tracks.size());

  int count = 0;
  bool const probe_now = (config.read_info_mode == 1);
  std::vector<std::filesystem::path> audio_batch;
  for (auto const& f : files)
  {
    std::wstring ext = f.extension().wstring();
    for (wchar_t& ch : ext)
      ch = static_cast<wchar_t>(std::towlower(ch));
    if (ext == L".cue" || ext == L".m3u" || ext == L".m3u8")
      count += playlists.addFileWithProbe(pid, f, probe_now);
    else if (tt::playlist::PlaylistManager::isSupportedAudioExtension(f))
      audio_batch.push_back(f);
  }
  if (!audio_batch.empty())
  {
    if (probe_now && audio_batch.size() > 3)
    {
      std::vector<tt::playlist::TrackItem> items;
      showImportProgressDialog(
          playlist_win.isVisible() ? playlist_win.hwnd() : player_win.hwnd(),
          instance, config.font_family, playlists, audio_batch, true, items);
      for (auto& it : items)
      {
        if (playlists.addTrack(pid, std::move(it)) >= 0)
          ++count;
      }
    }
    else
    {
      for (auto const& f : audio_batch)
        count += playlists.addFileWithProbe(pid, f, probe_now);
    }
  }

  if (count > 0)
  {
    playlist_view.invalidateLayoutCache();
    syncPlaylistScrollState();
  }
  playlist_win.redraw();
}

void PlayerApp::openFolderDialog()
{
  if (auto res = tt::win::openFolderDialogWithSubfolders(player_win.hwnd(), L"选择音乐文件夹", true))
  {
    auto const pid = playlists.activePlaylistId();
    auto const files = tt::playlist::PlaylistManager::collectAudioFilesInDirectory(res->path, res->include_subfolders);
    bool const probe_now = (config.read_info_mode == 1);
    if (!files.empty())
    {
      if (probe_now && files.size() > 3)
      {
        std::vector<tt::playlist::TrackItem> items;
        showImportProgressDialog(
            playlist_win.isVisible() ? playlist_win.hwnd() : player_win.hwnd(),
            instance, config.font_family, playlists, files, true, items);
        for (auto& it : items)
          playlists.addTrack(pid, std::move(it));
      }
      else
      {
        for (auto const& f : files)
          playlists.addFileWithProbe(pid, f, probe_now);
      }
      playlist_view.invalidateLayoutCache();
      syncPlaylistScrollState();
    }
    playlist_win.redraw();
  }
}

void PlayerApp::handleCmdlineFiles(std::vector<std::filesystem::path> const& paths)
{
  if (paths.empty())
    return;

  if (paths.size() == 1 && paths.front().extension() == L".skn")
  {
    loadSkin(paths.front());
    return;
  }

  if (!config.cmdline_target_list.empty())
  {
    std::uint64_t target_id = 0;
    for (auto const& pl : playlists.playlists())
    {
      if (pl.name == config.cmdline_target_list)
      {
        target_id = pl.id;
        break;
      }
    }
    if (target_id == 0)
      target_id = playlists.createPlaylist(config.cmdline_target_list);
    if (target_id != 0)
      switchActivePlaylist(target_id);
  }

  if (config.cmdline_clear_playlist)
    playlists.clearPlaylist(playlists.activePlaylistId());

  handleDroppedPaths(paths, true);
}

void PlayerApp::handleDroppedPaths(std::vector<std::filesystem::path> const& paths, bool auto_play)
{
  if (paths.empty())
    return;

  if (paths.size() == 1 && paths.front().extension() == L".skn")
  {
    loadSkin(paths.front());
    return;
  }

  auto const pid = playlists.activePlaylistId();
  auto* pl = playlists.findPlaylist(pid);
  int const first_idx = pl ? static_cast<int>(pl->tracks.size()) : 0;
  int added = 0;
  bool const probe_now = (config.read_info_mode == 1);
  std::error_code ec;
  std::vector<std::filesystem::path> audio_batch;

  for (auto const& p : paths)
  {
    if (std::filesystem::is_directory(p, ec))
    {
      auto sub = tt::playlist::PlaylistManager::collectAudioFilesInDirectory(p, true);
      audio_batch.insert(audio_batch.end(), std::make_move_iterator(sub.begin()), std::make_move_iterator(sub.end()));
    }
    else
    {
      std::wstring ext = p.extension().wstring();
      for (wchar_t& ch : ext)
        ch = static_cast<wchar_t>(std::towlower(ch));
      if (ext == L".cue" || ext == L".m3u" || ext == L".m3u8")
        added += playlists.addFileWithProbe(pid, p, probe_now);
      else if (tt::playlist::PlaylistManager::isSupportedAudioExtension(p))
        audio_batch.push_back(p);
    }
  }
  if (!audio_batch.empty())
  {
    if (probe_now && audio_batch.size() > 3)
    {
      std::vector<tt::playlist::TrackItem> items;
      showImportProgressDialog(
          playlist_win.isVisible() ? playlist_win.hwnd() : player_win.hwnd(),
          instance, config.font_family, playlists, audio_batch, true, items);
      for (auto& it : items)
      {
        if (playlists.addTrack(pid, std::move(it)) >= 0)
          ++added;
      }
    }
    else
    {
      for (auto const& f : audio_batch)
        added += playlists.addFileWithProbe(pid, f, probe_now);
    }
  }

  if (auto_play && added > 0)
    playTrackAt(pid, first_idx);
  if (added > 0)
    syncPlaylistScrollState();
  playlist_win.redraw();
}

void PlayerApp::handleControlCommand(
    tt::core::CommandId cmd,
    std::wstring const& tag,
    float value,
    bool is_preview,
    SkinHost* sender)
{
  switch (cmd)
  {
    case tt::core::CommandId::Play:
    case tt::core::CommandId::Pause:
    case tt::core::CommandId::PlayPause:
      playPauseToggle();
      break;

    case tt::core::CommandId::Stop:
      stopPlayback();
      break;

    case tt::core::CommandId::Previous:
      playPrev();
      break;

    case tt::core::CommandId::Next:
      playNext(false);
      break;

    case tt::core::CommandId::OpenFile:
      openFilesDialog(false);
      break;

    case tt::core::CommandId::Mute:
      config.muted = !config.muted;
      audio.setMute(config.muted);
      updateLiveState();
      break;

    case tt::core::CommandId::Volume:
      config.volume = std::clamp(value, 0.0f, 1.0f);
      audio.setVolume(config.volume);
      if (config.muted && config.volume > 0.0f)
      {
        config.muted = false;
        audio.setMute(false);
      }
      player_win.setSliderValue(L"volume", config.volume);
      mini_win.setSliderValue(L"volume", config.volume);
      break;

    case tt::core::CommandId::Seek:
    {
      auto const snap = audio.snapshot();
      tt::audio::TimeUs const dur = snap.duration_us.value_or(current_duration_us);
      if (dur > 0)
      {
        tt::audio::TimeUs const target = static_cast<tt::audio::TimeUs>(static_cast<double>(dur) * value);
        if (!is_preview)
          audio.seek(target);
        std::wstring const led = detail::formatLedTime(target, dur, config.countdown_time);
        player_win.renderState().led_text = led;
        mini_win.renderState().led_text = led;
      }
      break;
    }

    case tt::core::CommandId::TogglePlaylist:
      config.show_playlist = !config.show_playlist;
      playlist_win.setVisible(!config.mini_mode && config.show_playlist);
      break;

    case tt::core::CommandId::ToggleEqualizer:
      config.show_equalizer = !config.show_equalizer;
      eq_win.setVisible(!config.mini_mode && config.show_equalizer);
      break;

    case tt::core::CommandId::ToggleLyrics:
      if (config.mini_mode)
        config.mini_show_lyrics = !config.mini_show_lyrics;
      else
        config.show_lyrics = !config.show_lyrics;
      applyDesktopLyricsConfig();
      applyWindowLyricsState();
      break;

    case tt::core::CommandId::ToggleAlwaysOnTop:
      if (sender == &lyric_win && !config.mini_mode)
      {
        config.lyric_topmost = !config.lyric_topmost;
        applyTopmostForCurrentMode();
        config.saveToXml(detail::exeDirectory() / L"TTPlayer.xml");
      }
      else
      {
        if (config.mini_mode)
          config.mini_always_on_top = !config.mini_always_on_top;
        else
          config.always_on_top = !config.always_on_top;
        applyTopmostForCurrentMode();
      }
      break;

    case tt::core::CommandId::ToggleDesktopLyrics:
      config.desklrc_mode = !config.desklrc_mode;
      if (config.mini_mode)
        config.mini_show_lyrics = true;
      else
        config.show_lyrics = true;
      applyDesktopLyricsConfig();
      applyWindowLyricsState();
      config.saveToXml(detail::exeDirectory() / L"TTPlayer.xml");
      break;

    case tt::core::CommandId::ToggleMiniMode:
      config.mini_mode = !config.mini_mode;
      player_win.setVisible(!config.mini_mode);
      mini_win.setVisible(config.mini_mode);
      playlist_win.setVisible(!config.mini_mode && config.show_playlist);
      eq_win.setVisible(!config.mini_mode && config.show_equalizer);
      applyDesktopLyricsConfig();
      applyWindowLyricsState();
      applyTopmostForCurrentMode();
      break;

    case tt::core::CommandId::CyclePlayMode:
    {
      SkinHost* host = sender ? sender : &player_win;
      HWND owner = host->hwnd();
      RECT btn_rc = host->controlScreenRect(tag);
      POINT pt{btn_rc.left, btn_rc.bottom};
      if (btn_rc.right == 0 && btn_rc.bottom == 0)
        GetCursorPos(&pt);

      int const dpi = owner ? tt::win::windowDpi(owner) : 96;
      int const icon_px = std::max(16, MulDiv(16, dpi, 96));
      HMENU mode_menu = CreatePopupMenu();
      auto addMode = [&](UINT id, wchar_t const* text, UINT svg_id, bool checked) {
        UINT flags = MF_STRING | (checked ? MF_CHECKED : 0);
        AppendMenuW(mode_menu, flags, id, text);
        menu_icons.setMenuItemIcon(mode_menu, id, instance, gfx, svg_id, icon_px);
      };
      auto const cur_mode = playlists.playMode();
      addMode(detail::CmdModeSingle, L"单曲播放(&S)", TT_IDR_SVG_MODE_SINGLE, cur_mode == tt::playlist::PlayMode::Single);
      addMode(detail::CmdModeSingleLoop, L"单曲循环(&I)", TT_IDR_SVG_MODE_SINGLE_LOOP, cur_mode == tt::playlist::PlayMode::SingleLoop);
      addMode(detail::CmdModeSeq, L"顺序播放(&N)", TT_IDR_SVG_MODE_SEQ, cur_mode == tt::playlist::PlayMode::Sequential);
      addMode(detail::CmdModeLoop, L"循环播放(&C)", TT_IDR_SVG_MODE_LOOP, cur_mode == tt::playlist::PlayMode::Loop);
      addMode(detail::CmdModeRandom, L"随机播放(&R)", TT_IDR_SVG_MODE_RANDOM, cur_mode == tt::playlist::PlayMode::Random);
      AppendMenuW(mode_menu, MF_SEPARATOR, 0, nullptr);
      addMode(detail::CmdFollowCursor, L"播放跟随光标", TT_IDR_SVG_FOLLOW_CURSOR, config.follow_cursor);
      addMode(detail::CmdAutoSwitchList, L"自动切换列表", TT_IDR_SVG_AUTO_SWITCH, config.auto_switch_list);

      SetForegroundWindow(owner);
      UINT const picked = static_cast<UINT>(TrackPopupMenuEx(
          mode_menu, TPM_RETURNCMD | TPM_LEFTBUTTON,
          pt.x, pt.y, owner, nullptr));
      DestroyMenu(mode_menu);

      switch (picked)
      {
        case detail::CmdModeSingle: setPlayMode(tt::playlist::PlayMode::Single); break;
        case detail::CmdModeSingleLoop: setPlayMode(tt::playlist::PlayMode::SingleLoop); break;
        case detail::CmdModeSeq: setPlayMode(tt::playlist::PlayMode::Sequential); break;
        case detail::CmdModeLoop: setPlayMode(tt::playlist::PlayMode::Loop); break;
        case detail::CmdModeRandom: setPlayMode(tt::playlist::PlayMode::Random); break;
        case detail::CmdFollowCursor: config.follow_cursor = !config.follow_cursor; break;
        case detail::CmdAutoSwitchList: config.auto_switch_list = !config.auto_switch_list; break;
        default: break;
      }
      break;
    }

    case tt::core::CommandId::Minimize:
    {
      SkinHost* main_w = config.mini_mode ? &mini_win : &player_win;
      if (config.minimize_to_tray)
      {
        for (SkinHost* h : all_windows)
        {
          if (h->hwnd() && IsWindowVisible(h->hwnd()))
            ShowWindow(h->hwnd(), SW_HIDE);
        }
      }
      else if (main_w->hwnd())
      {
        ShowWindow(main_w->hwnd(), SW_MINIMIZE);
      }
      break;
    }

    case tt::core::CommandId::Close:
      if (sender == &playlist_win)
      {
        config.show_playlist = false;
        playlist_win.setVisible(false);
      }
      else if (sender == &eq_win)
      {
        config.show_equalizer = false;
        eq_win.setVisible(false);
      }
      else if (sender == &lyric_win)
      {
        if (lyric_editor.isOpen() && !lyric_editor.close(true))
          break;
        config.show_lyrics = false;
        applyWindowLyricsState();
      }
      else if (config.close_to_tray)
      {
        if (!tray_added)
          addTrayIcon();
        for (SkinHost* h : all_windows)
        {
          if (h->hwnd() && IsWindowVisible(h->hwnd()))
            ShowWindow(h->hwnd(), SW_HIDE);
        }
      }
      else
      {
        PostQuitMessage(0);
      }
      break;

    case tt::core::CommandId::Options:
      openOptionsDialog(sender ? sender->hwnd() : player_win.hwnd());
      break;

    case tt::core::CommandId::EqBand:
    {
      int const band = detail::eqIndexFromTag(tag);
      float const db = (value - 0.5f) * 24.0f; // [0..1] -> [-12..+12 dB]
      if (band >= 0)
      {
        config.eq.enabled = true;
        config.eq_profile = -1;
        config.eq.bands_db[band] = db;
        audio.setEq(config.eq);
        eq_win.setButtonToggled(L"enabled", true);
      }
      else if (tag == L"preamp")
      {
        config.eq.enabled = true;
        config.eq_profile = -1;
        config.eq.preamp_db = db;
        audio.setEq(config.eq);
        eq_win.setButtonToggled(L"enabled", true);
      }
      else if (tag == L"balance")
      {
        int const step = std::clamp(static_cast<int>(std::lround((std::clamp(value, 0.0f, 1.0f) - 0.5f) * 20.0f)), -10, 10);
        config.balance = step * 10;
        audio.setBalance(static_cast<float>(config.balance) / 100.0f);
        eq_win.setSliderValue(L"balance", static_cast<float>(step + 10) / 20.0f);
      }
      else if (tag == L"surround")
      {
        int const level = std::clamp(static_cast<int>(std::lround(std::clamp(value, 0.0f, 1.0f) * 16.0f)), 0, 16);
        config.surround = level;
        audio.setSurround(level);
        eq_win.setSliderValue(L"surround", static_cast<float>(level) / 16.0f);
      }
      break;
    }

    case tt::core::CommandId::EqEnable:
      config.eq.enabled = !config.eq.enabled;
      audio.setEq(config.eq);
      eq_win.setButtonToggled(L"enabled", config.eq.enabled);
      break;

    case tt::core::CommandId::EqReset:
      config.eq.preamp_db = 0.0f;
      for (int i = 0; i < tt::audio::kEqBandCount; ++i)
        config.eq.bands_db[i] = 0.0f;
      config.eq_profile = -1;
      audio.setEq(config.eq);
      updateEqSlidersFromConfig();
      break;

    case tt::core::CommandId::EqProfile:
    {
      RECT btn_rc = eq_win.controlScreenRect(L"profile");
      POINT pt{btn_rc.left, btn_rc.bottom};
      if (btn_rc.right == 0 && btn_rc.bottom == 0)
        GetCursorPos(&pt);
      showContextMenu(pt, &eq_win);
      break;
    }

    default:
      if (sender == &lyric_win && tag == L"ontop")
      {
        config.lyric_topmost = !config.lyric_topmost;
        applyTopmostForCurrentMode();
      }
      else if (sender == &lyric_win && tag == L"desklrc")
      {
        config.desklrc_mode = !config.desklrc_mode;
        applyDesktopLyricsConfig();
        applyWindowLyricsState();
        config.saveToXml(detail::exeDirectory() / L"TTPlayer.xml");
      }
      else if (tag.rfind(L"mode_", 0) == 0)
      {
        int const next_m = (static_cast<int>(playlists.playMode()) + 1) % 5;
        setPlayMode(static_cast<tt::playlist::PlayMode>(next_m));
      }
      break;
  }
}

void PlayerApp::updateEqSlidersFromConfig()
{
  eq_win.setSliderValue(L"preamp", std::clamp(config.eq.preamp_db / 24.0f + 0.5f, 0.0f, 1.0f));
  eq_win.setSliderValue(L"balance", std::clamp(static_cast<float>(config.balance + 100) / 200.0f, 0.0f, 1.0f));
  eq_win.setSliderValue(L"surround", std::clamp(static_cast<float>(config.surround) / 16.0f, 0.0f, 1.0f));
  for (int i = 0; i < tt::audio::kEqBandCount; ++i)
  {
    eq_win.setSliderValue(
        detail::eqTagFromIndex(i),
        std::clamp(config.eq.bands_db[i] / 24.0f + 0.5f, 0.0f, 1.0f));
  }
  eq_win.setButtonToggled(L"enabled", config.eq.enabled);
}

void PlayerApp::applyEqPreset(int profile_idx)
{
  if (profile_idx < 0 || profile_idx >= 13)
    return;
  config.eq.enabled = true;
  config.eq_profile = profile_idx;
  for (int i = 0; i < tt::audio::kEqBandCount; ++i)
    config.eq.bands_db[i] = detail::kEqPresets[profile_idx].bands[i];
  audio.setEq(config.eq);
  updateEqSlidersFromConfig();
}

void PlayerApp::applyAlphaPercent(int percent)
{
  config.alpha_percent = std::clamp(percent, 30, 100);
  std::uint8_t const alpha = static_cast<std::uint8_t>(std::lround(static_cast<double>(config.alpha_percent) * 2.55));
  for (SkinHost* h : all_windows)
    h->setAlpha(alpha);
}

void PlayerApp::raiseVisibleSiblings()
{
  for (SkinHost* h : {&playlist_win, &eq_win, &mini_win})
  {
    if (h->isVisible() && h->hwnd())
      SetWindowPos(h->hwnd(), HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
  }
}

void PlayerApp::setPlayMode(tt::playlist::PlayMode mode)
{
  playlists.setPlayMode(mode);
  updateLiveState();
}

std::wstring PlayerApp::playModeToTag(tt::playlist::PlayMode mode)
{
  switch (mode)
  {
    case tt::playlist::PlayMode::Single: return L"mode_single";
    case tt::playlist::PlayMode::SingleLoop: return L"mode_loop";
    case tt::playlist::PlayMode::Sequential: return L"mode_slider";
    case tt::playlist::PlayMode::Loop: return L"mode_circle";
    case tt::playlist::PlayMode::Random: return L"mode_random";
  }
  return L"mode_circle";
}

bool PlayerApp::dispatchAppMessage(MSG const& msg)
{
  if (msg.message == kMsgTrackEnded)
  {
    std::uint64_t const gen = static_cast<std::uint64_t>(msg.wParam) |
                              (static_cast<std::uint64_t>(msg.lParam) << 32);
    if (gen == active_audio_gen)
    {
      consecutive_audio_errors = 0;
      if (config.track_interval_sec > 0)
        pending_next_at = std::chrono::steady_clock::now() + std::chrono::seconds(config.track_interval_sec);
      else
        playNext(true);
    }
    return true;
  }
  if (msg.message == kMsgAudioError)
  {
    std::uint64_t const gen = static_cast<std::uint64_t>(msg.wParam) |
                              (static_cast<std::uint64_t>(msg.lParam) << 32);
    if (gen == active_audio_gen)
    {
      ++consecutive_audio_errors;
      auto const* pl = playlists.playingPlaylist();
      int const max_tries = pl ? std::max(1, static_cast<int>(pl->tracks.size())) : 1;
      if (config.stop_on_error || consecutive_audio_errors >= max_tries)
      {
        consecutive_audio_errors = 0;
        stopPlayback();
      }
      else
      {
        playNext(true);
      }
    }
    return true;
  }
  if (msg.message == kMsgTrackProbed)
  {
    applyProbedResults();
    return true;
  }
  if (taskbar_created_msg != 0 && msg.message == taskbar_created_msg)
  {
    tray_added = false;
    addTrayIcon();
    return true;
  }
  if (msg.message == WM_TIMER && msg.hwnd == player_win.hwnd() && msg.wParam == kTimerId)
  {
    updateLiveState();
    return true;
  }
  if ((msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN) && tryDispatchLocalHotKey(msg))
    return true;
  return false;
}

void PlayerApp::updateLiveState()
{
  if (pending_next_at && std::chrono::steady_clock::now() >= *pending_next_at)
  {
    pending_next_at.reset();
    playNext(true);
    return;
  }

  auto const snap = audio.snapshot();
  bool const playing = (snap.state == tt::audio::AudioState::Playing);
  tt::audio::TimeUs const dur = snap.duration_us.value_or(current_duration_us);
  tt::audio::TimeUs const pos = snap.audible_us;

  float progress = 0.0f;
  if (dur > 0)
    progress = std::clamp(static_cast<float>(pos) / static_cast<float>(dur), 0.0f, 1.0f);

  std::wstring const led = detail::formatLedTime(pos, dur, config.countdown_time);
  std::wstring const mode_tag = playModeToTag(playlists.playMode());

  std::wstring info_cur = L"千千静听 - 就绪";
  std::wstring info_nxt;
  if (!info_items.empty())
  {
    if (info_item_index >= info_items.size())
      info_item_index = 0;
    info_cur = info_items[info_item_index];
    if (info_items.size() > 1)
    {
      size_t const nxt_idx = (info_item_index + 1) % info_items.size();
      info_nxt = info_items[nxt_idx];
      if (playing)
      {
        if (info_vertical_offset > 0.0f)
        {
          info_vertical_offset += 1.6f;
          if (info_vertical_offset >= 14.0f)
          {
            info_vertical_offset = 0.0f;
            info_item_index = nxt_idx;
            info_hold_ticks = 0;
            info_cur = info_items[info_item_index];
            info_nxt = info_items[(info_item_index + 1) % info_items.size()];
            for (SkinHost* host : {&player_win, &mini_win})
              host->renderState().info_scroll_px = 0.0f;
          }
        }
        else if (config.title_slide_enabled)
        {
          ++info_hold_ticks;
          if (info_hold_ticks >= std::max(1, config.title_slide_sec) * 30)
            info_vertical_offset = 1.0f;
        }
      }
    }
  }
  else if (!current_track_title.empty())
  {
    info_cur = current_track_title;
  }

  if ((playing || snap.state == tt::audio::AudioState::Paused) && audio.channels() > 0)
  {
    int const live_ch = audio.channels();
    if (live_ch != current_track_channels)
    {
      current_track_channels = live_ch;
      if (auto* pl = playlists.activePlaylist(); pl && pl->playing_index >= 0 && pl->playing_index < static_cast<int>(pl->tracks.size()))
      {
        auto& item = pl->tracks[static_cast<size_t>(pl->playing_index)];
        if (item.channels != live_ch)
        {
          item.channels = live_ch;
          std::wstring ext = item.file.extension().wstring();
          if (!ext.empty() && ext.front() == L'.')
            ext.erase(ext.begin());
          for (wchar_t& ch : ext)
            ch = static_cast<wchar_t>(std::towupper(ch));
          std::wstring const khz = detail::formatSampleRateKhz(item.sample_rate > 0 ? item.sample_rate : audio.sampleRate());
          current_track_status = tt::core::formatString(
              L"%ls %ls %dKbps %ls",
              ext.c_str(),
              khz.c_str(),
              item.bitrate_kbps,
              detail::formatChannelLabel(live_ch).c_str());
          for (auto& info : info_items)
          {
            if (info.rfind(L"格式: ", 0) == 0)
              info = L"格式: " + current_track_status;
          }
        }
      }
    }
  }

  std::wstring stereo_text = detail::formatChannelLabel(current_track_channels);
  std::wstring status_text = L"状态: 停止";
  if (snap.state == tt::audio::AudioState::Playing)
    status_text = L"状态: 播放";
  else if (snap.state == tt::audio::AudioState::Paused)
    status_text = L"状态: 暂停";

  ULONGLONG const now_ms = GetTickCount64();
  float dt_sec = 0.033f;
  if (last_visual_tick_ms != 0 && now_ms > last_visual_tick_ms)
    dt_sec = static_cast<float>(now_ms - last_visual_tick_ms) * 0.001f;
  last_visual_tick_ms = now_ms;

  bool const paused = (snap.state == tt::audio::AudioState::Paused);
  last_visual_dt_sec = dt_sec;
  last_is_playing = playing;
  last_is_paused = paused;
  desktop_lyrics_win.updatePlayback(snap.audible_us, playing, paused);
  if (lyric_win.isVisible())
    lyric_win.redraw();
  int const bars = config.spectrum_bars;
  if (playing)
  {
    audio.getSpectrum(spectrum_bins, bars);
    if (visual_mode == tt::visual::VisualMode::Oscilloscope)
      audio.getWaveform(waveform_samples, config.scope_samples);
    else if (visual_mode == tt::visual::VisualMode::Starfield)
      audio.getStereoWaveform(waveform_samples, 512);
  }
  else
  {
    spectrum_bins.assign(static_cast<size_t>(bars), 0.0f);
    if (!paused)
      waveform_samples.clear();
  }

  spectrum_analyzer.update(
      spectrum_bins,
      dt_sec,
      playing,
      paused,
      bars,
      config.spectrum_peak_hold);

  for (SkinHost* host : {&player_win, &mini_win})
  {
    auto& rs = host->renderState();
    rs.is_playing = playing;
    rs.is_muted = config.muted;
    rs.active_play_mode_tag = mode_tag;
    rs.visual_mode = visual_mode;
    if (!host->isSliderDragging(L"progress"))
    {
      rs.led_text = led;
      host->setSliderValue(L"progress", progress);
    }
    if (!host->isSliderDragging(L"volume"))
      host->setSliderValue(L"volume", config.volume);
    rs.live_info_text = info_cur;
    rs.live_info_next_text = info_nxt;
    rs.info_vertical_offset_px = info_vertical_offset;
    rs.live_status_text = status_text;
    rs.live_stereo_text = stereo_text;
    if (playing && info_vertical_offset <= 0.0f && config.title_slide_enabled)
      rs.info_scroll_px += 0.9f;
    rs.spectrum_bins = spectrum_analyzer.bins();
    rs.spectrum_peaks = spectrum_analyzer.peaks();
    rs.spectrum_peak_hold = config.spectrum_peak_hold;
    rs.waveform_samples = waveform_samples;
    rs.visual_dt_sec = dt_sec;
    rs.is_paused = paused;
    rs.scope_line_width = config.scope_line_width;
    rs.dream_logical_pixels = tt::visual::dreamLogicalPixelsFor(config.dream_logical_preset);
    if (host->isVisible())
      host->redraw();
  }
  if (lyric_editor.isOpen())
    lyric_editor.refreshToolbarState();

  if (fullscreen_mode != tt::visual::FullscreenMode::None && fullscreen_win.isVisible())
    renderFullscreen();

  queueVisibleTrackProbes();

  // Taskbar scrolling title (without track index or suffix)
  HWND active_main = config.mini_mode ? mini_win.hwnd() : player_win.hwnd();
  if (active_main)
  {
    std::wstring desired_title = L"千千静听";
    if (!current_taskbar_title.empty())
    {
      if (playing && config.scroll_taskbar_title && detail::measureVisualWidth(current_taskbar_title) > 22)
      {
        std::wstring base = current_taskbar_title + L"   ";
        ++taskbar_scroll_ticks;
        if (taskbar_scroll_ticks >= 10)
        {
          taskbar_scroll_ticks = 0;
          if (!base.empty())
            taskbar_scroll_offset = (taskbar_scroll_offset + 1) % base.size();
        }
        desired_title = base.substr(taskbar_scroll_offset) + base.substr(0, taskbar_scroll_offset);
      }
      else
      {
        taskbar_scroll_offset = 0;
        desired_title = current_taskbar_title;
      }
    }
    if (desired_title != last_taskbar_title)
    {
      last_taskbar_title = desired_title;
      SetWindowTextW(active_main, desired_title.c_str());
    }
  }
}

void PlayerApp::showContextMenu(POINT screen_pt, SkinHost* sender, HWND owner_override)
{
  HWND owner = owner_override ? owner_override : ((sender && sender->hwnd()) ? sender->hwnd() : player_win.hwnd());
  int const dpi = owner ? tt::win::windowDpi(owner) : 96;
  int const icon_px = std::max(16, MulDiv(16, dpi, 96));

  HMENU root = CreatePopupMenu();
  auto addItem = [&](HMENU m, UINT id, wchar_t const* text, UINT svg_id, bool checked = false, bool enabled = true) {
    UINT flags = MF_STRING | (checked ? MF_CHECKED : 0) | (enabled ? MF_ENABLED : MF_GRAYED);
    AppendMenuW(m, flags, id, text);
    if (svg_id != 0)
      menu_icons.setMenuItemIcon(m, id, instance, gfx, svg_id, icon_px);
  };
  auto addPopup = [&](HMENU parent, HMENU sub, wchar_t const* text, UINT svg_id) {
    int const pos = GetMenuItemCount(parent);
    AppendMenuW(parent, MF_POPUP, reinterpret_cast<UINT_PTR>(sub), text);
    if (svg_id != 0 && pos >= 0)
      menu_icons.setMenuItemIcon(parent, static_cast<UINT>(pos), instance, gfx, svg_id, icon_px, true);
  };

  auto populateEqMenu = [&](HMENU eq_menu) {
    addItem(eq_menu, detail::CmdEqPresetBase + 0, L"推荐", TT_IDR_SVG_EQUALIZER, config.eq.enabled && config.eq_profile == 0);
    addItem(eq_menu, detail::CmdEqCustom, L"自定义", 0, config.eq.enabled && config.eq_profile == -1);
    HMENU preset_sub = CreatePopupMenu();
    for (int i = 1; i < 13; ++i)
    {
      bool const sel = (config.eq.enabled && config.eq_profile == i);
      AppendMenuW(preset_sub, MF_STRING | (sel ? MF_CHECKED : 0), detail::CmdEqPresetBase + i, detail::kEqPresets[i].name);
    }
    AppendMenuW(eq_menu, MF_POPUP, reinterpret_cast<UINT_PTR>(preset_sub), L"可选类别");
    AppendMenuW(eq_menu, MF_SEPARATOR, 0, nullptr);
    addItem(eq_menu, detail::CmdEqReset, L"重设均衡器", TT_IDR_SVG_RELOAD);
    addItem(eq_menu, detail::CmdEqToggle, L"启用均衡器", TT_IDR_SVG_EQUALIZER, config.eq.enabled);
  };

  int clicked_list_index = -1;
  auto* active_pl = playlists.activePlaylist();
  bool const has_sel = active_pl && !active_pl->selected_indices.empty();

  auto populateAddMenu = [&](HMENU m) {
    addItem(m, detail::CmdOpenFiles, L"文件(&F)...", TT_IDR_SVG_OPEN_FILE);
    addItem(m, detail::CmdAddFolder, L"文件夹(&P)...", TT_IDR_SVG_OPEN_FOLDER);
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    addItem(m, detail::CmdPlaylistTodoPlaceholder, L"添加 URL... (TODO)", 0, false, false);
  };

  auto populateDeleteMenu = [&](HMENU m) {
    bool const has_tracks = active_pl && !active_pl->tracks.empty();
    addItem(m, detail::CmdDeleteSelected, L"选中的文件(&S)", TT_IDR_SVG_DELETE, false, has_sel);
    addItem(m, detail::CmdDeleteDuplicates, L"重复的文件(&D)", 0, false, active_pl && active_pl->tracks.size() > 1);
    addItem(m, detail::CmdDeleteInvalid, L"错误的文件(&I)", 0, false, has_tracks);
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    addItem(m, detail::CmdClearPlaylist, L"全部删除(&A)", TT_IDR_SVG_DELETE, false, has_tracks);
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    addItem(m, detail::CmdPlaylistDeleteFiles, L"物理删除(&P)", 0, false, !config.disable_delete_file && has_sel);
  };

  auto populateSortMenu = [&](HMENU m) {
    bool const can_sort = active_pl && active_pl->tracks.size() > 1;
    addItem(m, detail::CmdSortByTitle, L"按显示标题(&T)", 0, false, can_sort);
    addItem(m, detail::CmdSortByFilename, L"按文件名(&N)", 0, false, can_sort);
    addItem(m, detail::CmdSortByPath, L"按路径名(&P)", 0, false, can_sort);
    addItem(m, detail::CmdSortByAlbum, L"按专辑名(&A)", 0, false, can_sort);
    addItem(m, detail::CmdSortByRating, L"按星级(&R)", 0, false, can_sort);
    addItem(m, detail::CmdSortByFileTime, L"按文件时间(&T)", 0, false, can_sort);
    addItem(m, detail::CmdSortByTrackNum, L"按音轨序号(&I)", 0, false, can_sort);
    addItem(m, detail::CmdSortByDuration, L"按播放长度(&D)", 0, false, can_sort);
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    addItem(m, detail::CmdSortShuffle, L"随机乱序(&S)", 0, false, can_sort);
  };

  auto populateLeftListMenu = [&](HMENU m, int hit_idx) {
    auto const& all_lists = playlists.playlists();
    bool const hit_valid_list = (hit_idx >= 0 && hit_idx < static_cast<int>(all_lists.size()));
    bool const is_default_list = (hit_idx == 0);
    bool const can_switch_here = hit_valid_list && (all_lists[static_cast<size_t>(hit_idx)].id != playlists.activePlaylistId());

    addItem(m, detail::CmdSwitchListHere, L"切换列表(&W)", 0, false, can_switch_here);
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    addItem(m, detail::CmdNewPlaylist, L"新建列表(&N)", TT_IDR_SVG_PLAYLIST);
    addItem(m, detail::CmdImportM3u8, L"添加列表(&A)...", TT_IDR_SVG_OPEN_FILE);

    HMENU switch_sub = CreatePopupMenu();
    for (size_t i = 0; i < all_lists.size(); ++i)
    {
      bool const cur = (all_lists[i].id == playlists.activePlaylistId());
      AppendMenuW(switch_sub, MF_STRING | (cur ? MF_CHECKED : 0), detail::CmdSwitchListBase + static_cast<UINT>(i), all_lists[i].name.c_str());
    }
    AppendMenuW(m, MF_POPUP, reinterpret_cast<UINT_PTR>(switch_sub), L"切换列表");

    addItem(m, detail::CmdExportM3u8, L"保存列表(&S)...", TT_IDR_SVG_SAVE, false, hit_valid_list);
    addItem(m, detail::CmdDeletePlaylist, L"删除列表(&D)", TT_IDR_SVG_DELETE, false, hit_valid_list && !is_default_list);
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    addItem(m, detail::CmdRenamePlaylist, L"重命名(&R)", TT_IDR_SVG_LYRIC_EDIT, false, hit_valid_list);
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    addItem(m, detail::CmdSortPlaylistsByName, L"按名称排序", TT_IDR_SVG_FOLLOW_CURSOR, false, all_lists.size() > 2);
  };

  if (sender == &playlist_win)
  {
    tt::core::PointI const design_pt = playlist_win.screenToDesignPoint(screen_pt);
    tt::core::RectI const list_rc = playlist_win.playlistListBoundsPublic();
    bool const in_left_pane = list_rc.contains(design_pt) &&
                              design_pt.x < (list_rc.left() + playlist_view.leftPaneWidth());

    if (in_left_pane)
    {
      clicked_list_index = playlist_view.hitTestListIndex(design_pt, list_rc, static_cast<int>(playlists.playlists().size()));
      populateLeftListMenu(root, clicked_list_index);
    }
    else
    {
      int const hit_row = playlist_view.hitTestRow(design_pt, list_rc, active_pl ? static_cast<int>(active_pl->tracks.size()) : 0);
      if (hit_row < 0)
      {
        // Right-click on empty area in right pane: same submenus as playlist bottom toolbar
        HMENU add_sub = CreatePopupMenu();
        populateAddMenu(add_sub);
        AppendMenuW(root, MF_POPUP, reinterpret_cast<UINT_PTR>(add_sub), L"添加");

        HMENU del_sub = CreatePopupMenu();
        populateDeleteMenu(del_sub);
        AppendMenuW(root, MF_POPUP, reinterpret_cast<UINT_PTR>(del_sub), L"删除");

        HMENU list_sub = CreatePopupMenu();
        int cur_idx = 0;
        for (size_t i = 0; i < playlists.playlists().size(); ++i)
        {
          if (playlists.playlists()[i].id == playlists.activePlaylistId())
          {
            cur_idx = static_cast<int>(i);
            break;
          }
        }
        clicked_list_index = cur_idx;
        populateLeftListMenu(list_sub, cur_idx);
        AppendMenuW(root, MF_POPUP, reinterpret_cast<UINT_PTR>(list_sub), L"列表");

        HMENU sort_sub = CreatePopupMenu();
        populateSortMenu(sort_sub);
        AppendMenuW(root, MF_POPUP, reinterpret_cast<UINT_PTR>(sort_sub), L"排序");

        HMENU find_sub = CreatePopupMenu();
        bool const has_tracks = active_pl && !active_pl->tracks.empty();
        addItem(find_sub, detail::CmdLocatePlaying, L"定位当前播放曲目", TT_IDR_SVG_FIND, false, active_pl && active_pl->playing_index >= 0);
        AppendMenuW(find_sub, MF_SEPARATOR, 0, nullptr);
        addItem(find_sub, detail::CmdQuickLocate, L"快速定位...", TT_IDR_SVG_FIND, false, has_tracks);
        addItem(find_sub, detail::CmdFindTrack, L"查找歌曲...", TT_IDR_SVG_FIND, false, has_tracks);
        addItem(find_sub, detail::CmdFindNext, L"查找下一个\tF3", 0, false, has_tracks && playlist_find_query.hasAnyTerm());
        AppendMenuW(root, MF_POPUP, reinterpret_cast<UINT_PTR>(find_sub), L"查找");

        HMENU edit_sub = CreatePopupMenu();
        addItem(edit_sub, detail::CmdSelectAll, L"全部选择(&A)", 0, false, has_tracks);
        addItem(edit_sub, detail::CmdInvertSelection, L"反向选择(&I)", 0, false, has_tracks);
        addItem(edit_sub, detail::CmdClearSelection, L"取消选择", 0, false, has_sel);
        AppendMenuW(edit_sub, MF_SEPARATOR, 0, nullptr);
        addItem(edit_sub, detail::CmdFileProperties, L"文件属性...", TT_IDR_SVG_FILE_INFO, false, has_sel);
        AppendMenuW(root, MF_POPUP, reinterpret_cast<UINT_PTR>(edit_sub), L"编辑");

        HMENU mode_sub = CreatePopupMenu();
        auto const cur_mode = playlists.playMode();
        addItem(mode_sub, detail::CmdModeSingle, L"单曲播放(&S)", TT_IDR_SVG_MODE_SINGLE, cur_mode == tt::playlist::PlayMode::Single);
        addItem(mode_sub, detail::CmdModeSingleLoop, L"单曲循环(&I)", TT_IDR_SVG_MODE_SINGLE_LOOP, cur_mode == tt::playlist::PlayMode::SingleLoop);
        addItem(mode_sub, detail::CmdModeSeq, L"顺序播放(&N)", TT_IDR_SVG_MODE_SEQ, cur_mode == tt::playlist::PlayMode::Sequential);
        addItem(mode_sub, detail::CmdModeLoop, L"循环播放(&C)", TT_IDR_SVG_MODE_LOOP, cur_mode == tt::playlist::PlayMode::Loop);
        addItem(mode_sub, detail::CmdModeRandom, L"随机播放(&R)", TT_IDR_SVG_MODE_RANDOM, cur_mode == tt::playlist::PlayMode::Random);
        AppendMenuW(mode_sub, MF_SEPARATOR, 0, nullptr);
        addItem(mode_sub, detail::CmdFollowCursor, L"播放跟随光标", TT_IDR_SVG_FOLLOW_CURSOR, config.follow_cursor);
        addItem(mode_sub, detail::CmdAutoSwitchList, L"自动切换列表", TT_IDR_SVG_AUTO_SWITCH, config.auto_switch_list);
        AppendMenuW(root, MF_POPUP, reinterpret_cast<UINT_PTR>(mode_sub), L"播放模式");
      }
      else
      {
        addItem(root, detail::CmdPlaySelectedTrack, L"播放(&P)", TT_IDR_SVG_PLAY, false, has_sel);
        addItem(root, detail::CmdFileProperties, L"文件属性(&I)...", TT_IDR_SVG_FILE_INFO, false, has_sel);
        {
          HMENU rate_sub = CreatePopupMenu();
          int cur_rating = -1;
          if (active_pl && active_pl->selected_indices.size() == 1)
          {
            int const sidx = active_pl->selected_indices.front();
            if (sidx >= 0 && sidx < static_cast<int>(active_pl->tracks.size()))
              cur_rating = active_pl->tracks[static_cast<size_t>(sidx)].rating;
          }
          addItem(rate_sub, detail::CmdRate0, L"无星级", 0, cur_rating == 0, has_sel);
          addItem(rate_sub, detail::CmdRate1, L"★☆☆☆☆ (1 星)", 0, cur_rating == 1, has_sel);
          addItem(rate_sub, detail::CmdRate2, L"★★☆☆☆ (2 星)", 0, cur_rating == 2, has_sel);
          addItem(rate_sub, detail::CmdRate3, L"★★★☆☆ (3 星)", 0, cur_rating == 3, has_sel);
          addItem(rate_sub, detail::CmdRate4, L"★★★★☆ (4 星)", 0, cur_rating == 4, has_sel);
          addItem(rate_sub, detail::CmdRate5, L"★★★★★ (5 星)", 0, cur_rating == 5, has_sel);
          AppendMenuW(root, MF_POPUP | (has_sel ? MF_ENABLED : MF_GRAYED), reinterpret_cast<UINT_PTR>(rate_sub), L"评级(&R)");
        }
        AppendMenuW(root, MF_SEPARATOR, 0, nullptr);
        addItem(root, detail::CmdDeleteSelected, L"删除(&E)", TT_IDR_SVG_DELETE, false, has_sel);
        addItem(root, detail::CmdPlaylistDeleteFiles, L"物理删除(&P)", 0, false, !config.disable_delete_file && has_sel);
        addItem(root, detail::CmdClearPlaylist, L"清空列表", TT_IDR_SVG_DELETE, false, active_pl && !active_pl->tracks.empty());
        AppendMenuW(root, MF_SEPARATOR, 0, nullptr);
        addItem(root, detail::CmdPlaylistTodoPlaceholder, L"转换格式(&C)... (M4 TODO)", TT_IDR_SVG_CONVERT, false, false);
        AppendMenuW(root, MF_SEPARATOR, 0, nullptr);
        addItem(root, detail::CmdBrowseFile, L"浏览文件(&F)...", TT_IDR_SVG_OPEN_FOLDER, false, has_sel);
        AppendMenuW(root, MF_SEPARATOR, 0, nullptr);
        addItem(root, detail::CmdOptionsPlaceholder, L"选项(&O)...", TT_IDR_SVG_OPTIONS);
      }
    }
  }
  else if (sender == &eq_win)
  {
    // Match original standalone equalizer profile popup (flat list)
    addItem(root, detail::CmdEqPresetBase + 0, L"推荐配置", TT_IDR_SVG_EQUALIZER, config.eq.enabled && config.eq_profile == 0);
    addItem(root, detail::CmdEqCustom, L"自定义", 0, config.eq.enabled && config.eq_profile == -1);
    AppendMenuW(root, MF_SEPARATOR, 0, nullptr);
    for (int i = 1; i < 13; ++i)
    {
      bool const sel = (config.eq.enabled && config.eq_profile == i);
      AppendMenuW(root, MF_STRING | (sel ? MF_CHECKED : 0), detail::CmdEqPresetBase + i, detail::kEqPresets[i].name);
    }
  }
  else
  {
    auto buildVisualMenu = [&](HMENU vis_menu) {
      addItem(vis_menu, detail::CmdVisualStarfield, L"梦幻星空(&G)", TT_IDR_SVG_STARFIELD, visual_mode == tt::visual::VisualMode::Starfield);
      addItem(vis_menu, detail::CmdVisualSpectrum, L"频谱分析(&S)", TT_IDR_SVG_VISUAL, visual_mode == tt::visual::VisualMode::Spectrum);
      addItem(vis_menu, detail::CmdVisualOscilloscope, L"示波显示(&O)", TT_IDR_SVG_OSCILLOSCOPE, visual_mode == tt::visual::VisualMode::Oscilloscope);
      AppendMenuW(vis_menu, MF_SEPARATOR, 0, nullptr);
      addItem(vis_menu, detail::CmdVisualAlbumCover, L"专辑封面(&T)", TT_IDR_SVG_ALBUM_COVER, visual_mode == tt::visual::VisualMode::AlbumCover);
      addItem(vis_menu, detail::CmdVisualOff, L"不显示(&N)", 0, visual_mode == tt::visual::VisualMode::Off);
      AppendMenuW(vis_menu, MF_SEPARATOR, 0, nullptr);
      bool const fs_enabled = (audio.snapshot().state == tt::audio::AudioState::Playing) ||
                              (fullscreen_mode != tt::visual::FullscreenMode::None);
      HMENU vis_fs_menu = CreatePopupMenu();
      addItem(vis_fs_menu, detail::CmdFullscreenLyrics, L"歌词全屏", 0, fullscreen_mode == tt::visual::FullscreenMode::LyricsOnly, fs_enabled);
      addItem(vis_fs_menu, detail::CmdFullscreenVisual, L"视觉全屏", 0, fullscreen_mode == tt::visual::FullscreenMode::VisualOnly, fs_enabled);
      AppendMenuW(vis_fs_menu, MF_SEPARATOR, 0, nullptr);
      addItem(vis_fs_menu, detail::CmdFullscreenCombined, L"歌词视觉同屏", 0, fullscreen_mode == tt::visual::FullscreenMode::Combined, fs_enabled);
      addPopup(vis_menu, vis_fs_menu, L"全屏显示", TT_IDR_SVG_FULLSCREEN);
      addItem(vis_menu, detail::CmdFsToggleDisplayMode,
              config.fs_display_mode == 1 ? L"切换全屏模式" : L"返回窗口模式", 0);
      AppendMenuW(vis_menu, MF_SEPARATOR, 0, nullptr);
      addItem(vis_menu, detail::CmdFsLyricFadeCurrent, L"淡入淡出", 0, config.fs_lyric_fade_current);
      addItem(vis_menu, detail::CmdFsLyricKaraoke, L"卡拉OK模式", 0, config.fs_lyric_karaoke);
      addItem(vis_menu, detail::CmdFsLyricTransparent, L"背景透明穿透", 0, config.fs_lyric_transparent);
      addItem(vis_menu, detail::CmdFsLyricAutoFont, L"自动字体大小", 0, config.fs_lyric_auto_font);
      AppendMenuW(vis_menu, MF_SEPARATOR, 0, nullptr);
      addItem(vis_menu, detail::CmdVisualOptions, L"选项(&P)...", TT_IDR_SVG_OPTIONS);
    };

    if (sender && sender->hitTestVisualAtScreenPoint(screen_pt))
    {
      buildVisualMenu(root);
    }
    else
    {
    addItem(root, detail::CmdOptionsPlaceholder, L"千千选项...", TT_IDR_SVG_OPTIONS);
    AppendMenuW(root, MF_SEPARATOR, 0, nullptr);

    // 播放控制子菜单
    HMENU play_menu = CreatePopupMenu();
    bool const playing = (audio.snapshot().state == tt::audio::AudioState::Playing);
    addItem(play_menu, detail::CmdPlayPause, playing ? L"暂停(&P)" : L"播放(&P)", playing ? TT_IDR_SVG_PAUSE : TT_IDR_SVG_PLAY);
    addItem(play_menu, detail::CmdStop, L"停止(&S)", TT_IDR_SVG_STOP);
    AppendMenuW(play_menu, MF_SEPARATOR, 0, nullptr);
    addItem(play_menu, detail::CmdSeekBack5s, L"快退5秒(&B)", TT_IDR_SVG_PREV);
    addItem(play_menu, detail::CmdSeekFwd5s, L"快进5秒(&F)", TT_IDR_SVG_NEXT);
    AppendMenuW(play_menu, MF_SEPARATOR, 0, nullptr);
    addItem(play_menu, detail::CmdPrev, L"上一首(&R)", TT_IDR_SVG_PREV);
    addItem(play_menu, detail::CmdNext, L"下一首(&N)", TT_IDR_SVG_NEXT);
    AppendMenuW(play_menu, MF_SEPARATOR, 0, nullptr);
    addItem(play_menu, detail::CmdOpenFiles, L"播放文件(&O)...", TT_IDR_SVG_OPEN_FILE);
    addItem(play_menu, detail::CmdAddFolder, L"播放文件夹...", TT_IDR_SVG_OPEN_FOLDER);
    addItem(play_menu, detail::CmdPlaylistTodoPlaceholder, L"播放 URL... (TODO)", 0, false, false);
    addItem(play_menu, detail::CmdCloseFile, L"关闭文件(&C)", TT_IDR_SVG_EXIT);
    addPopup(root, play_menu, L"播放控制", TT_IDR_SVG_PLAY);

    // 音量控制子菜单
    HMENU vol_menu = CreatePopupMenu();
    addItem(vol_menu, detail::CmdMute, L"静音", TT_IDR_SVG_MUTE, config.muted);
    AppendMenuW(vol_menu, MF_SEPARATOR, 0, nullptr);
    addItem(vol_menu, detail::CmdVol100, L"100% 音量", TT_IDR_SVG_VOLUME, !config.muted && config.volume >= 0.95f);
    addItem(vol_menu, detail::CmdVol75, L"75% 音量", TT_IDR_SVG_VOLUME, !config.muted && config.volume >= 0.70f && config.volume < 0.80f);
    addItem(vol_menu, detail::CmdVol50, L"50% 音量", TT_IDR_SVG_VOLUME, !config.muted && config.volume >= 0.45f && config.volume < 0.55f);
    addItem(vol_menu, detail::CmdVol25, L"25% 音量", TT_IDR_SVG_VOLUME, !config.muted && config.volume >= 0.20f && config.volume < 0.30f);
    addPopup(root, vol_menu, L"音量控制", TT_IDR_SVG_VOLUME);

    // 播放模式子菜单
    HMENU mode_menu = CreatePopupMenu();
    auto const cur_mode = playlists.playMode();
    addItem(mode_menu, detail::CmdModeSingle, L"单曲播放", TT_IDR_SVG_MODE_SINGLE, cur_mode == tt::playlist::PlayMode::Single);
    addItem(mode_menu, detail::CmdModeSingleLoop, L"单曲循环", TT_IDR_SVG_MODE_SINGLE_LOOP, cur_mode == tt::playlist::PlayMode::SingleLoop);
    addItem(mode_menu, detail::CmdModeSeq, L"顺序播放", TT_IDR_SVG_MODE_SEQ, cur_mode == tt::playlist::PlayMode::Sequential);
    addItem(mode_menu, detail::CmdModeLoop, L"列表循环", TT_IDR_SVG_MODE_LOOP, cur_mode == tt::playlist::PlayMode::Loop);
    addItem(mode_menu, detail::CmdModeRandom, L"随机播放", TT_IDR_SVG_MODE_RANDOM, cur_mode == tt::playlist::PlayMode::Random);
    AppendMenuW(mode_menu, MF_SEPARATOR, 0, nullptr);
    addItem(mode_menu, detail::CmdFollowCursor, L"播放跟随光标", TT_IDR_SVG_FOLLOW_CURSOR, config.follow_cursor);
    addItem(mode_menu, detail::CmdAutoSwitchList, L"自动切换列表", TT_IDR_SVG_AUTO_SWITCH, config.auto_switch_list);
    addPopup(root, mode_menu, L"播放模式", TT_IDR_SVG_MODE_LOOP);

    AppendMenuW(root, MF_SEPARATOR, 0, nullptr);

    // 视觉效果子菜单
    HMENU vis_menu = CreatePopupMenu();
    buildVisualMenu(vis_menu);
    addPopup(root, vis_menu, L"视觉效果", TT_IDR_SVG_VISUAL);

    // 均衡器子菜单
    HMENU eq_menu = CreatePopupMenu();
    populateEqMenu(eq_menu);
    addPopup(root, eq_menu, L"均衡器", TT_IDR_SVG_EQUALIZER);

    AppendMenuW(root, MF_SEPARATOR, 0, nullptr);

    // 音频输出设备子菜单
    auto const devices = audio.enumerateDevices(tt::audio::OutputMode::Shared);
    HMENU dev_menu = CreatePopupMenu();
    for (size_t i = 0; i < devices.size(); ++i)
    {
      std::wstring const uid = (devices[i].id == -1)
          ? L""
          : (!devices[i].driver.empty() ? devices[i].driver : devices[i].name);
      bool const sel = (config.output_mode == tt::audio::OutputMode::Shared && config.output_device_uid == uid);
      AppendMenuW(dev_menu, MF_STRING | (sel ? MF_CHECKED : 0), detail::CmdDeviceBase + static_cast<UINT>(i), devices[i].name.c_str());
    }
    addPopup(root, dev_menu, L"音频输出设备", TT_IDR_SVG_VOLUME);

    // 更换皮肤子菜单
    auto const skins = discoverSkinFiles();
    HMENU skin_menu = CreatePopupMenu();
    addItem(skin_menu, detail::CmdSkinDefaultBuiltin, L"内置默认皮肤", TT_IDR_SVG_SKIN, config.skin_path == L"<DEFAULT_SKIN>");
    if (!skins.empty())
      AppendMenuW(skin_menu, MF_SEPARATOR, 0, nullptr);
    for (size_t i = 0; i < skins.size(); ++i)
    {
      bool const sel = (config.skin_path == skins[i].wstring());
      AppendMenuW(skin_menu, MF_STRING | (sel ? MF_CHECKED : 0), detail::CmdSkinFileBase + static_cast<UINT>(i), skins[i].stem().wstring().c_str());
    }
    AppendMenuW(skin_menu, MF_SEPARATOR, 0, nullptr);
    addItem(skin_menu, detail::CmdOpenSkinBrowse, L"浏览其他皮肤 (.skn)...", TT_IDR_SVG_OPEN_FILE);
    addPopup(root, skin_menu, L"皮肤", TT_IDR_SVG_SKIN);

    // 透明子菜单
    HMENU alpha_menu = CreatePopupMenu();
    static int const kAlphas[6] = {100, 90, 80, 70, 60, 50};
    for (int i = 0; i < 6; ++i)
    {
      wchar_t buf[16]{};
      swprintf_s(buf, L"%d%%", kAlphas[i]);
      AppendMenuW(alpha_menu, MF_STRING | (config.alpha_percent == kAlphas[i] ? MF_CHECKED : 0), detail::CmdAlphaBase + i, buf);
    }
    addPopup(root, alpha_menu, L"透明", TT_IDR_SVG_ALPHA);

    // 查看子菜单
    HMENU view_menu = CreatePopupMenu();
    bool const cur_show_lrc = config.mini_mode ? config.mini_show_lyrics : config.show_lyrics;
    addItem(view_menu, detail::CmdToggleLyricsPlaceholder, L"歌词秀(&L)\tF2", TT_IDR_SVG_LYRICS, cur_show_lrc);
    addItem(view_menu, detail::CmdToggleEqualizer, L"均衡器(&E)\tF3", TT_IDR_SVG_EQUALIZER, config.show_equalizer);
    addItem(view_menu, detail::CmdTogglePlaylist, L"播放列表(&P)\tF4", TT_IDR_SVG_PLAYLIST, config.show_playlist);
    AppendMenuW(view_menu, MF_SEPARATOR, 0, nullptr);
    addItem(view_menu, detail::CmdCurrentFileProperties, L"文件属性(&I)", TT_IDR_SVG_FILE_INFO, false, active_pl && !active_pl->tracks.empty());
    AppendMenuW(view_menu, MF_SEPARATOR, 0, nullptr);
    addItem(view_menu, detail::CmdToggleMini, L"迷你模式(&M)", TT_IDR_SVG_MINIMIZE, config.mini_mode);
    addItem(view_menu, detail::CmdRearrangeWindows, L"重新排列(&R)", TT_IDR_SVG_FIND);
    bool const cur_topmost = config.mini_mode ? config.mini_always_on_top : config.always_on_top;
    addItem(view_menu, detail::CmdToggleTopmost, L"总在最前(&T)", TT_IDR_SVG_ONTOP, cur_topmost);
    addPopup(root, view_menu, L"查看", TT_IDR_SVG_FIND);

    AppendMenuW(root, MF_SEPARATOR, 0, nullptr);
    addItem(root, detail::CmdToggleDeskLrcMode,
            config.desklrc_mode ? L"返回窗口歌词" : L"切换桌面歌词",
            TT_IDR_SVG_LYRICS, config.desklrc_mode);
    bool const desk_locked = config.desklrc_mode && config.desklrc_locked;
    addItem(root, detail::CmdLockDeskLrc,
            desk_locked ? L"解锁桌面歌词" : L"锁定桌面歌词",
            desk_locked ? TT_IDR_SVG_UNLOCK : TT_IDR_SVG_LOCK,
            false, config.desklrc_mode);
    {
      bool const has_lyrics = !current_lyrics.empty();
      bool const has_cur = has_lyrics &&
          current_lyrics.lineAt(audio.snapshot().audible_us, current_lyric_advance_us).has_value();
      HMENU adjust_menu = CreatePopupMenu();
      populateLyricAdjustMenu(adjust_menu, has_lyrics, has_cur, detail::CmdLyricAdjustCurAdv);
      addPopup(root, adjust_menu, L"调整歌词", TT_IDR_SVG_LYRIC_ADJUST);
    }

    AppendMenuW(root, MF_SEPARATOR, 0, nullptr);
    addItem(root, detail::CmdMinimizePlayer, L"最小化", TT_IDR_SVG_MINIMIZE);
    bool const fs_enabled = (audio.snapshot().state == tt::audio::AudioState::Playing) ||
                            (fullscreen_mode != tt::visual::FullscreenMode::None);
    HMENU fs_menu = CreatePopupMenu();
    addItem(fs_menu, detail::CmdFullscreenLyrics, L"歌词全屏", 0, fullscreen_mode == tt::visual::FullscreenMode::LyricsOnly, fs_enabled);
    addItem(fs_menu, detail::CmdFullscreenVisual, L"视觉全屏", 0, fullscreen_mode == tt::visual::FullscreenMode::VisualOnly, fs_enabled);
    AppendMenuW(fs_menu, MF_SEPARATOR, 0, nullptr);
    addItem(fs_menu, detail::CmdFullscreenCombined, L"歌词视觉同屏", 0, fullscreen_mode == tt::visual::FullscreenMode::Combined, fs_enabled);
    addPopup(root, fs_menu, L"全屏显示", TT_IDR_SVG_FULLSCREEN);
    addItem(root, detail::CmdFsToggleDisplayMode,
            config.fs_display_mode == 1 ? L"切换全屏模式" : L"返回窗口模式", 0);
    addItem(root, detail::CmdAbout, L"关于...", TT_IDR_SVG_FILE_INFO);
    addItem(root, detail::CmdExit, L"退出(&X)", TT_IDR_SVG_EXIT);
    }
  }

  SetForegroundWindow(owner);
  UINT const picked = static_cast<UINT>(TrackPopupMenuEx(
      root, TPM_RETURNCMD | TPM_RIGHTBUTTON,
      screen_pt.x, screen_pt.y, owner, nullptr));
  DestroyMenu(root);

  if (picked == 0)
    return;

  if (picked >= detail::CmdSwitchListBase && picked < detail::CmdSkinFileBase)
  {
    auto const& all_lists = playlists.playlists();
    size_t const idx = picked - detail::CmdSwitchListBase;
    if (idx < all_lists.size())
      switchActivePlaylist(all_lists[idx].id);
    return;
  }
  if (picked >= detail::CmdEqPresetBase && picked < detail::CmdEqPresetBase + 13)
  {
    applyEqPreset(static_cast<int>(picked - detail::CmdEqPresetBase));
    return;
  }
  if (picked >= detail::CmdAlphaBase && picked < detail::CmdAlphaBase + 6)
  {
    static int const kAlphas[6] = {100, 90, 80, 70, 60, 50};
    applyAlphaPercent(kAlphas[picked - detail::CmdAlphaBase]);
    return;
  }
  if (picked >= detail::CmdSkinFileBase && picked < detail::CmdDeviceBase)
  {
    auto const skins = discoverSkinFiles();
    size_t const idx = picked - detail::CmdSkinFileBase;
    if (idx < skins.size())
      loadSkin(skins[idx]);
    return;
  }
  if (picked >= detail::CmdDeviceBase && picked < detail::CmdDeviceBase + 100)
  {
    auto const devices = audio.enumerateDevices(tt::audio::OutputMode::Shared);
    size_t const idx = picked - detail::CmdDeviceBase;
    if (idx < devices.size())
    {
      std::wstring const new_uid = (devices[idx].id == -1)
          ? L""
          : (!devices[idx].driver.empty() ? devices[idx].driver : devices[idx].name);
      bool const changed =
          (config.output_mode != tt::audio::OutputMode::Shared ||
           config.output_device_uid != new_uid ||
           audio.outputMode() != tt::audio::OutputMode::Shared ||
           audio.currentDeviceId() != devices[idx].id);
      config.output_mode = tt::audio::OutputMode::Shared;
      config.output_device_uid = new_uid;
      if (changed)
        reopenAudioOutputAndResume(true);
    }
    return;
  }

  if (dispatchLyricAdjustCommand(
          picked,
          detail::CmdLyricAdjustCurAdv,
          [this](LyricAdjustScope scope, std::int64_t delta_us) {
            adjustLyricsTiming(scope, delta_us);
          },
          [this, owner]() {
            promptAdjustAllLyrics(owner);
          }))
  {
    return;
  }

  switch (picked)
  {
    case detail::CmdOpenFiles: openFilesDialog(false); break;
    case detail::CmdAddFolder: openFolderDialog(); break;
    case detail::CmdPlayPause: playPauseToggle(); break;
    case detail::CmdStop: stopPlayback(); break;
    case detail::CmdSeekBack5s:
    {
      auto const snap = audio.snapshot();
      tt::audio::TimeUs const target = std::max<tt::audio::TimeUs>(0, snap.audible_us - 5000000LL);
      audio.seek(target);
      updateLiveState();
      break;
    }
    case detail::CmdSeekFwd5s:
    {
      auto const snap = audio.snapshot();
      tt::audio::TimeUs const dur = snap.duration_us.value_or(current_duration_us);
      tt::audio::TimeUs target = snap.audible_us + 5000000LL;
      if (dur > 0)
        target = std::min(dur, target);
      audio.seek(target);
      updateLiveState();
      break;
    }
    case detail::CmdCloseFile:
      stopPlayback();
      current_track_title.clear();
      current_track_status.clear();
      current_duration_us = 0;
      info_items.clear();
      if (auto* pl = playlists.activePlaylist())
        pl->playing_index = -1;
      updateLiveState();
      if (playlist_win.isVisible())
        playlist_win.redraw();
      break;
    case detail::CmdPrev: playPrev(); break;
    case detail::CmdNext: playNext(false); break;
    case detail::CmdMute:
      config.muted = !config.muted;
      audio.setMute(config.muted);
      updateLiveState();
      break;
    case detail::CmdVol100: handleControlCommand(tt::core::CommandId::Volume, L"volume", 1.0f, false, sender); break;
    case detail::CmdVol75: handleControlCommand(tt::core::CommandId::Volume, L"volume", 0.75f, false, sender); break;
    case detail::CmdVol50: handleControlCommand(tt::core::CommandId::Volume, L"volume", 0.50f, false, sender); break;
    case detail::CmdVol25: handleControlCommand(tt::core::CommandId::Volume, L"volume", 0.25f, false, sender); break;
    case detail::CmdModeSingle: setPlayMode(tt::playlist::PlayMode::Single); break;
    case detail::CmdModeSingleLoop: setPlayMode(tt::playlist::PlayMode::SingleLoop); break;
    case detail::CmdModeSeq: setPlayMode(tt::playlist::PlayMode::Sequential); break;
    case detail::CmdModeLoop: setPlayMode(tt::playlist::PlayMode::Loop); break;
    case detail::CmdModeRandom: setPlayMode(tt::playlist::PlayMode::Random); break;
    case detail::CmdFollowCursor:
      config.follow_cursor = !config.follow_cursor;
      break;
    case detail::CmdAutoSwitchList:
      config.auto_switch_list = !config.auto_switch_list;
      break;
    case detail::CmdTogglePlaylist:
      config.show_playlist = !config.show_playlist;
      playlist_win.setVisible(!config.mini_mode && config.show_playlist);
      break;
    case detail::CmdToggleLyricsPlaceholder:
      handleControlCommand(tt::core::CommandId::ToggleLyrics, L"lyric", 1.0f, false, sender);
      break;
    case detail::CmdToggleEqualizer:
      config.show_equalizer = !config.show_equalizer;
      eq_win.setVisible(!config.mini_mode && config.show_equalizer);
      break;
    case detail::CmdToggleMini:
      handleControlCommand(tt::core::CommandId::ToggleMiniMode, L"mini", 1.0f, false, sender);
      break;
    case detail::CmdRearrangeWindows:
      layoutDefaultWindowPositions();
      break;
    case detail::CmdToggleTopmost:
      if (config.mini_mode)
        config.mini_always_on_top = !config.mini_always_on_top;
      else
        config.always_on_top = !config.always_on_top;
      applyTopmostForCurrentMode();
      break;
    case detail::CmdToggleDeskLrcMode:
      handleControlCommand(tt::core::CommandId::ToggleDesktopLyrics, L"desklrc", 1.0f, false, sender);
      break;
    case detail::CmdLockDeskLrc:
      if (config.desklrc_mode)
      {
        config.desklrc_locked = !config.desklrc_locked;
        applyDesktopLyricsConfig();
        config.saveToXml(detail::exeDirectory() / L"TTPlayer.xml");
      }
      break;
    case detail::CmdSkinDefaultBuiltin:
      loadDefaultSkin();
      break;
    case detail::CmdOpenSkinBrowse:
      if (auto p = tt::win::openSkinFileDialog(owner))
        loadSkin(*p);
      break;
    case detail::CmdDeleteSelected:
      if (auto const* pl = playlists.activePlaylist())
      {
        playlists.removeTracks(pl->id, pl->selected_indices);
        playlist_win.redraw();
      }
      break;
    case detail::CmdPlaylistDeleteFiles:
      deleteSelectedFilesPhysically(owner);
      break;
    case detail::CmdDeleteDuplicates:
      if (auto* pl = playlists.activePlaylist())
      {
        std::vector<int> dup_indices;
        for (size_t i = 0; i < pl->tracks.size(); ++i)
        {
          for (size_t j = 0; j < i; ++j)
          {
            if (pl->tracks[i].file == pl->tracks[j].file && pl->tracks[i].begin_us == pl->tracks[j].begin_us)
            {
              dup_indices.push_back(static_cast<int>(i));
              break;
            }
          }
        }
        if (!dup_indices.empty())
        {
          playlists.removeTracks(pl->id, dup_indices);
          playlist_win.redraw();
        }
      }
      break;
    case detail::CmdDeleteInvalid:
      if (auto* pl = playlists.activePlaylist())
      {
        std::vector<int> inv;
        for (size_t i = 0; i < pl->tracks.size(); ++i)
        {
          if (!pl->tracks[i].available)
            inv.push_back(static_cast<int>(i));
        }
        if (!inv.empty())
        {
          playlists.removeTracks(pl->id, inv);
          playlist_win.redraw();
        }
      }
      break;
    case detail::CmdSortByTitle:
    case detail::CmdSortByFilename:
    case detail::CmdSortByPath:
    case detail::CmdSortByAlbum:
    case detail::CmdSortByRating:
    case detail::CmdSortByFileTime:
    case detail::CmdSortByTrackNum:
    case detail::CmdSortByDuration:
    case detail::CmdSortShuffle:
      executePlaylistSort(picked);
      break;
    case detail::CmdRate0:
    case detail::CmdRate1:
    case detail::CmdRate2:
    case detail::CmdRate3:
    case detail::CmdRate4:
    case detail::CmdRate5:
      if (auto* pl = playlists.activePlaylist(); pl && !pl->selected_indices.empty())
      {
        int const stars = static_cast<int>(picked - detail::CmdRate0);
        for (int idx : pl->selected_indices)
        {
          if (idx >= 0 && idx < static_cast<int>(pl->tracks.size()))
            pl->tracks[static_cast<size_t>(idx)].rating = stars;
        }
        playlist_view.invalidateLayoutCache();
        playlist_win.redraw();
      }
      break;
    case detail::CmdPlaySelectedTrack:
      if (auto const* pl = playlists.activePlaylist(); pl && !pl->selected_indices.empty())
        playTrackAt(pl->id, pl->selected_indices.front());
      break;
    case detail::CmdSwitchListHere:
      if (clicked_list_index >= 0 && clicked_list_index < static_cast<int>(playlists.playlists().size()))
        switchActivePlaylist(playlists.playlists()[static_cast<size_t>(clicked_list_index)].id);
      break;
    case detail::CmdNewPlaylist:
    {
      auto const id = playlists.createPlaylist(L"新建列表");
      switchActivePlaylist(id);
      int const new_idx = static_cast<int>(playlists.playlists().size()) - 1;
      playlist_win.beginPlaylistInlineEdit(
          new_idx, playlist_view.rowHeight(), playlist_view.leftPaneWidth(), L"新建列表",
          [this, id](std::wstring const& txt, bool accepted) {
            if (accepted && !txt.empty())
              playlists.renamePlaylist(id, txt);
            playlist_view.invalidateLayoutCache();
            playlist_win.redraw();
          });
      break;
    }
    case detail::CmdDeletePlaylist:
    {
      auto const& all_lists = playlists.playlists();
      std::uint64_t target_id = playlists.activePlaylistId();
      if (clicked_list_index >= 0 && clicked_list_index < static_cast<int>(all_lists.size()))
        target_id = all_lists[static_cast<size_t>(clicked_list_index)].id;
      if (playlists.removePlaylist(target_id))
      {
        playlist_view.invalidateLayoutCache();
        playlist_win.redraw();
      }
      break;
    }
    case detail::CmdRenamePlaylist:
    {
      auto const& all_lists = playlists.playlists();
      if (clicked_list_index >= 0 && clicked_list_index < static_cast<int>(all_lists.size()))
      {
        auto const target_id = all_lists[static_cast<size_t>(clicked_list_index)].id;
        std::wstring const cur_name = all_lists[static_cast<size_t>(clicked_list_index)].name;
        int const edit_idx = clicked_list_index;
        playlist_win.beginPlaylistInlineEdit(
            edit_idx, playlist_view.rowHeight(), playlist_view.leftPaneWidth(), cur_name,
            [this, target_id](std::wstring const& txt, bool accepted) {
              if (accepted && !txt.empty())
                playlists.renamePlaylist(target_id, txt);
              playlist_view.invalidateLayoutCache();
              playlist_win.redraw();
            });
      }
      break;
    }
    case detail::CmdSaveAllPlaylists:
      playlists.saveToDirectory(exeDirectory() / L"PlayList");
      break;
    case detail::CmdSortPlaylistsByName:
      playlists.sortPlaylistsByName(playlist_list_sort_ascending);
      playlist_list_sort_ascending = !playlist_list_sort_ascending;
      playlist_win.redraw();
      break;
    case detail::CmdExportM3u8:
    {
      auto const& all_lists = playlists.playlists();
      tt::playlist::Playlist const* target_pl = playlists.activePlaylist();
      if (clicked_list_index >= 0 && clicked_list_index < static_cast<int>(all_lists.size()))
        target_pl = &all_lists[static_cast<size_t>(clicked_list_index)];
      if (target_pl)
      {
        if (auto dst = tt::win::savePlaylistFileDialog(owner, target_pl->name))
          playlists.exportM3u8(target_pl->id, *dst);
      }
      break;
    }
    case detail::CmdBrowseFile:
      if (auto const* pl = playlists.activePlaylist(); pl && !pl->selected_indices.empty())
      {
        int const idx = pl->selected_indices.front();
        if (idx >= 0 && idx < static_cast<int>(pl->tracks.size()))
        {
          std::wstring const param = L"/select,\"" + pl->tracks[static_cast<size_t>(idx)].file.wstring() + L"\"";
          ShellExecuteW(owner, L"open", L"explorer.exe", param.c_str(), nullptr, SW_SHOWNORMAL);
        }
      }
      break;
    case detail::CmdClearPlaylist:
      playlists.clearPlaylist(playlists.activePlaylistId());
      playlist_win.redraw();
      break;
    case detail::CmdImportM3u8:
      importPlaylistFiles(owner);
      break;
    case detail::CmdEqToggle:
      handleControlCommand(tt::core::CommandId::EqEnable, L"enabled", 1.0f, false, sender);
      break;
    case detail::CmdEqReset:
      handleControlCommand(tt::core::CommandId::EqReset, L"reset", 1.0f, false, sender);
      break;
    case detail::CmdEqCustom:
      config.eq.enabled = true;
      config.eq_profile = -1;
      audio.setEq(config.eq);
      eq_win.setButtonToggled(L"enabled", true);
      break;
    case detail::CmdQuickLocate:
      showPlaylistFindDialog(
          instance, owner, true, playlist_find_query,
          [this](PlaylistFindQuery const& q, bool select_all) { return executePlaylistFind(q, select_all); },
          config.font_family, tt::win::resolveDarkMode(config.ui_theme));
      break;
    case detail::CmdFindTrack:
      showPlaylistFindDialog(
          instance, owner, false, playlist_find_query,
          [this](PlaylistFindQuery const& q, bool select_all) { return executePlaylistFind(q, select_all); },
          config.font_family, tt::win::resolveDarkMode(config.ui_theme));
      break;
    case detail::CmdFindNext:
      if (playlist_find_query.hasAnyTerm())
        executePlaylistFind(playlist_find_query, playlist_find_query.quick);
      break;
    case detail::CmdFileProperties:
      if (auto* pl = playlists.activePlaylist(); pl && !pl->selected_indices.empty())
      {
        int const idx = pl->selected_indices.front();
        if (idx >= 0 && idx < static_cast<int>(pl->tracks.size()))
        {
          if (showFilePropertiesDialog(instance, owner, *pl, idx, config.font_family, &config.mp3_read_priority))
          {
            playlist_view.invalidateLayoutCache();
            playlist_win.redraw();
          }
        }
      }
      break;
    case detail::CmdMinimizePlayer:
      handleControlCommand(tt::core::CommandId::Minimize, L"minimize", 1.0f, false, sender);
      break;
    case detail::CmdCurrentFileProperties:
      onMainInfoDoubleClick();
      break;
    case detail::CmdVisualStarfield:
      visual_mode = tt::visual::VisualMode::Starfield;
      config.visual_mode = visual_mode;
      updateLiveState();
      break;
    case detail::CmdVisualSpectrum:
      visual_mode = tt::visual::VisualMode::Spectrum;
      config.visual_mode = visual_mode;
      updateLiveState();
      break;
    case detail::CmdVisualOscilloscope:
      visual_mode = tt::visual::VisualMode::Oscilloscope;
      config.visual_mode = visual_mode;
      updateLiveState();
      break;
    case detail::CmdVisualAlbumCover:
      visual_mode = tt::visual::VisualMode::AlbumCover;
      config.visual_mode = visual_mode;
      updateLiveState();
      break;
    case detail::CmdVisualOff:
      visual_mode = tt::visual::VisualMode::Off;
      config.visual_mode = visual_mode;
      updateLiveState();
      break;
    case detail::CmdVisualOptions:
      openOptionsDialog(owner, 4);
      break;
    case detail::CmdFullscreenLyrics:
      enterFullscreen(tt::visual::FullscreenMode::LyricsOnly);
      break;
    case detail::CmdFullscreenVisual:
      enterFullscreen(tt::visual::FullscreenMode::VisualOnly);
      break;
    case detail::CmdFullscreenCombined:
      enterFullscreen(tt::visual::FullscreenMode::Combined);
      break;
    case detail::CmdFsLyricFadeCurrent:
    case detail::CmdFsLyricKaraoke:
    case detail::CmdFsLyricTransparent:
    case detail::CmdFsLyricAutoFont:
    case detail::CmdFsToggleDisplayMode:
      toggleFullscreenLyricOption(picked);
      break;
    case detail::CmdFullscreenExit:
      exitFullscreen();
      break;
    case detail::CmdFullscreenOptions:
      openOptionsDialog(fullscreen_win.hwnd() ? fullscreen_win.hwnd() : owner, 10);
      break;
    case detail::CmdOptionsPlaceholder:
      openOptionsDialog(owner, 1);
      break;
    case detail::CmdAbout:
      MessageBoxW(
          owner,
          L"千千静听 (TTPlayer-Rebuild)\n"
          L"纯离线高分屏音乐播放器\n"
          L"音频引擎: BASS + BASS_FX + TagLib\n"
          L"图形引擎: Direct3D 11 + Direct2D 1.3 + DirectWrite 3",
          L"关于千千静听",
          MB_ICONINFORMATION);
      break;
    case detail::CmdExit:
      PostQuitMessage(0);
      break;
  }
}

void PlayerApp::addTrayIcon()
{
  if (tray_added || !player_win.hwnd())
    return;

  NOTIFYICONDATAW nid{};
  nid.cbSize = sizeof(nid);
  nid.hWnd = player_win.hwnd();
  nid.uID = detail::kTrayIconId;
  nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
  nid.uCallbackMessage = SkinHost::kTrayCallbackMsg;
  nid.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(TT_IDR_APP_ICON));
  wcscpy_s(nid.szTip, L"千千静听");
  tray_added = (Shell_NotifyIconW(NIM_ADD, &nid) != FALSE);
}

void PlayerApp::removeTrayIcon()
{
  if (!tray_added || !player_win.hwnd())
    return;

  NOTIFYICONDATAW nid{};
  nid.cbSize = sizeof(nid);
  nid.hWnd = player_win.hwnd();
  nid.uID = detail::kTrayIconId;
  Shell_NotifyIconW(NIM_DELETE, &nid);
  tray_added = false;
}

void PlayerApp::handleTrayNotification(LPARAM lparam)
{
  UINT const ev = LOWORD(lparam);
  if (ev == WM_LBUTTONUP)
  {
    SkinHost* main_w = config.mini_mode ? &mini_win : &player_win;
    HWND const hw = main_w->hwnd();
    if (hw)
    {
      auto isAppWindow = [this](HWND w) {
        for (SkinHost* h : all_windows)
        {
          if (h->hwnd() == w)
            return true;
        }
        return false;
      };
      bool in_background = (!IsWindowVisible(hw) || IsIconic(hw));
      if (!in_background)
      {
        for (HWND prev = GetWindow(hw, GW_HWNDPREV); prev; prev = GetWindow(prev, GW_HWNDPREV))
        {
          if (!IsWindowVisible(prev) || IsIconic(prev) || isAppWindow(prev))
            continue;
          LONG_PTR const ex = GetWindowLongPtrW(prev, GWL_EXSTYLE);
          if ((ex & WS_EX_TOPMOST) || (ex & WS_EX_TOOLWINDOW) || (ex & WS_EX_NOACTIVATE))
            continue;
          RECT pr{};
          GetWindowRect(prev, &pr);
          if (pr.right <= pr.left || pr.bottom <= pr.top)
            continue;
          wchar_t cls[64]{};
          GetClassNameW(prev, cls, 64);
          if (_wcsicmp(cls, L"Shell_TrayWnd") == 0 ||
              _wcsicmp(cls, L"NotifyIconOverflowWindow") == 0 ||
              _wcsicmp(cls, L"TopLevelWindowForOverflowXamlIsland") == 0 ||
              _wcsicmp(cls, L"Windows.UI.Core.CoreWindow") == 0)
            continue;
          in_background = true;
          break;
        }
      }

      if (in_background)
      {
        if (IsIconic(hw))
          ShowWindow(hw, SW_RESTORE);
        else
          ShowWindow(hw, SW_SHOW);
        if (!config.mini_mode)
        {
          if (config.show_playlist && playlist_win.hwnd())
            playlist_win.setVisible(true);
          if (config.show_equalizer && eq_win.hwnd())
            eq_win.setVisible(true);
        }
        SetForegroundWindow(hw);
        raiseVisibleSiblings();
      }
      else
      {
        handleControlCommand(tt::core::CommandId::Minimize, L"minimize", 1.0f, false, main_w);
      }
    }
  }
  else if (ev == WM_RBUTTONUP || ev == WM_CONTEXTMENU)
  {
    static HWND tray_menu_hwnd = nullptr;
    if (!tray_menu_hwnd)
    {
      tray_menu_hwnd = CreateWindowExW(
          WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP,
          0, 0, 0, 0, nullptr, nullptr, instance, nullptr);
    }
    if (tray_menu_hwnd)
      SetForegroundWindow(tray_menu_hwnd);
    POINT pt{};
    GetCursorPos(&pt);
    showContextMenu(pt, nullptr, tray_menu_hwnd);
  }
}

void PlayerApp::onPlaylistTrackDragMove(tt::core::PointI pt, tt::core::RectI const& list_bounds)
{
  if (!config.enable_drag_drop)
  {
    playlist_view.setDragDropIndicator(-1);
    return;
  }
  auto const* pl = playlists.activePlaylist();
  if (!pl)
    return;
  int const ins = playlist_view.hitTestInsertIndex(pt, list_bounds, static_cast<int>(pl->tracks.size()));
  playlist_view.setDragDropIndicator(ins);
}

void PlayerApp::onPlaylistTrackDragDrop(tt::core::PointI pt, tt::core::RectI const& list_bounds)
{
  playlist_view.setDragDropIndicator(-1);
  if (!config.enable_drag_drop)
    return;
  auto* pl = playlists.activePlaylist();
  if (!pl || pl->selected_indices.empty())
    return;
  int const ins = playlist_view.hitTestInsertIndex(pt, list_bounds, static_cast<int>(pl->tracks.size()));
  if (playlists.moveTracksTo(pl->id, pl->selected_indices, ins))
    playlist_view.invalidateLayoutCache();
}

void PlayerApp::onPlaylistTypeChar(wchar_t ch, int view_height)
{
  auto* pl = playlists.activePlaylist();
  if (!pl || pl->tracks.empty())
    return;

  ULONGLONG const now = GetTickCount64();
  if (now - type_ahead_tick > 1000)
    type_ahead_buf.clear();
  type_ahead_tick = now;
  type_ahead_buf.push_back(static_cast<wchar_t>(std::towlower(ch)));

  auto toLower = [](std::wstring s) {
    for (wchar_t& c : s)
      c = static_cast<wchar_t>(std::towlower(c));
    return s;
  };

  int const count = static_cast<int>(pl->tracks.size());
  int const start = (pl->focused_index >= 0 && type_ahead_buf.size() == 1)
      ? (pl->focused_index + 1) % count
      : std::max(0, pl->focused_index);

  for (int offset = 0; offset < count; ++offset)
  {
    int const idx = (start + offset) % count;
    std::wstring title = toLower(pl->tracks[static_cast<size_t>(idx)].displayTitle());
    if (title.find(type_ahead_buf) != std::wstring::npos)
    {
      pl->selected_indices = {idx};
      pl->focused_index = idx;
      playlist_view.ensureVisible(idx, count, view_height);
      syncPlaylistScrollState();
      return;
    }
  }
}

void PlayerApp::onPlaylistKeyDown(UINT vk, bool ctrl, bool shift, int view_height)
{
  if (playlist_view.focusedPane() == PlaylistView::FocusedPane::Left)
  {
    auto const& all_lists = playlists.playlists();
    if (all_lists.empty())
      return;
    int cur_idx = 0;
    for (int i = 0; i < static_cast<int>(all_lists.size()); ++i)
    {
      if (all_lists[static_cast<size_t>(i)].id == playlists.activePlaylistId())
      {
        cur_idx = i;
        break;
      }
    }

    if (vk == VK_DELETE)
    {
      if (cur_idx > 0)
      {
        auto const target_id = all_lists[static_cast<size_t>(cur_idx)].id;
        std::wstring const msg = L"确定要删除播放列表「" + all_lists[static_cast<size_t>(cur_idx)].name + L"」吗？";
        int const ans = MessageBoxW(
            playlist_win.hwnd(),
            msg.c_str(),
            L"删除播放列表",
            MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2);
        if (ans == IDYES && playlists.removePlaylist(target_id))
        {
          playlist_view.invalidateLayoutCache();
          syncPlaylistScrollState();
          playlist_win.redraw();
        }
      }
      return;
    }

    if (vk == VK_F2)
    {
      auto const target_id = all_lists[static_cast<size_t>(cur_idx)].id;
      std::wstring const cur_name = all_lists[static_cast<size_t>(cur_idx)].name;
      playlist_win.beginPlaylistInlineEdit(
          cur_idx, playlist_view.rowHeight(), playlist_view.leftPaneWidth(), cur_name,
          [this, target_id](std::wstring const& txt, bool accepted) {
            if (accepted && !txt.empty())
              playlists.renamePlaylist(target_id, txt);
            playlist_view.invalidateLayoutCache();
            playlist_win.redraw();
          });
      return;
    }

    if (vk == VK_RETURN)
    {
      auto const& target_pl = all_lists[static_cast<size_t>(cur_idx)];
      if (!target_pl.tracks.empty())
      {
        int const track_idx = (target_pl.playing_index >= 0 && target_pl.playing_index < static_cast<int>(target_pl.tracks.size()))
            ? target_pl.playing_index
            : 0;
        playTrackAt(target_pl.id, track_idx);
      }
      return;
    }

    int next_idx = cur_idx;
    switch (vk)
    {
      case VK_UP: next_idx = std::max(0, cur_idx - 1); break;
      case VK_DOWN: next_idx = std::min(static_cast<int>(all_lists.size()) - 1, cur_idx + 1); break;
      case VK_HOME: next_idx = 0; break;
      case VK_END: next_idx = static_cast<int>(all_lists.size()) - 1; break;
      default: return;
    }
    if (next_idx != cur_idx)
      switchActivePlaylist(all_lists[static_cast<size_t>(next_idx)].id);
    return;
  }

  auto* pl = playlists.activePlaylist();
  if (!pl || pl->tracks.empty())
    return;

  int const count = static_cast<int>(pl->tracks.size());
  int cur = (pl->focused_index >= 0 && pl->focused_index < count)
      ? pl->focused_index
      : (pl->selected_indices.empty() ? 0 : std::clamp(pl->selected_indices.front(), 0, count - 1));

  if (ctrl && (vk == 'A' || vk == 'a'))
  {
    pl->selected_indices.clear();
    pl->selected_indices.reserve(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i)
      pl->selected_indices.push_back(i);
    return;
  }

  if (vk == VK_RETURN)
  {
    int const target = !pl->selected_indices.empty() ? pl->selected_indices.front() : cur;
    if (target >= 0 && target < count)
      playTrackAt(pl->id, target);
    return;
  }

  if (vk == VK_F3)
  {
    if (playlist_find_query.hasAnyTerm())
      executePlaylistFind(playlist_find_query, playlist_find_query.quick);
    return;
  }

  if (vk == VK_DELETE)
  {
    if (!pl->selected_indices.empty())
    {
      playlists.removeTracks(pl->id, pl->selected_indices);
      playlist_view.invalidateLayoutCache();
      syncPlaylistScrollState();
    }
    return;
  }

  int page_rows = std::max(1, view_height / std::max(1, playlist_view.rowHeight()));
  int next = cur;
  switch (vk)
  {
    case VK_UP: next = std::max(0, cur - 1); break;
    case VK_DOWN: next = std::min(count - 1, cur + 1); break;
    case VK_HOME: next = 0; break;
    case VK_END: next = count - 1; break;
    case VK_PRIOR: next = std::max(0, cur - page_rows); break;
    case VK_NEXT: next = std::min(count - 1, cur + page_rows); break;
    default: return;
  }

  playlist_view.handleClick(*pl, next, false, shift);
  playlist_view.ensureVisible(next, count, view_height);
  syncPlaylistScrollState();
}

void PlayerApp::applyTopmostForCurrentMode()
{
  bool const top = config.mini_mode ? config.mini_always_on_top : config.always_on_top;
  for (SkinHost* h : all_windows)
  {
    if (h == &lyric_win)
      h->setTopmost(config.mini_mode ? top : (top || config.lyric_topmost));
    else
      h->setTopmost(top);
  }
  lyric_win.setButtonToggled(L"ontop", config.mini_mode ? top : config.lyric_topmost);
  lyric_win.setButtonToggled(L"desklrc", config.desklrc_mode);
}

void PlayerApp::scrollToActivePlaylistLastTrack()
{
  auto const* pl = playlists.activePlaylist();
  if (!pl || pl->tracks.empty())
  {
    playlist_view.setScrollOffset(0, 0, playlist_win.playlistListBoundsPublic().height);
    syncPlaylistScrollState();
    return;
  }
  int const total = static_cast<int>(pl->tracks.size());
  int const target = (pl->last_track_index >= 0 && pl->last_track_index < total)
      ? pl->last_track_index
      : 0;
  playlist_view.ensureVisible(target, total, playlist_win.playlistListBoundsPublic().height);
  syncPlaylistScrollState();
}

void PlayerApp::applyFontSettings()
{
  playlist_view.setFontFamily(config.playlist_font_family.empty() ? config.font_family : config.playlist_font_family);
  playlist_view.setFontSize(config.playlist_font_size);
  syncPlaylistScrollState();
  for (SkinHost* h : all_windows)
  {
    h->renderState().ui_font_family = config.font_family;
    if (h->isVisible())
      h->redraw();
  }
}

void PlayerApp::syncPlaylistTitleFormat()
{
  tt::playlist::TitleFormatOptions opts;
  opts.show_number = config.title_number;
  opts.use_tag_format = config.tag_format;
  opts.tag_format = config.tag_title_format;
  opts.default_format = config.default_title_format;
  playlist_view.setTitleFormatOptions(opts);
}

void PlayerApp::deleteSelectedFilesPhysically(HWND owner)
{
  if (config.disable_delete_file)
    return;
  auto* pl = playlists.activePlaylist();
  if (!pl || pl->selected_indices.empty())
    return;

  bool deletes_playing = false;
  if (playlists.playingPlaylistId() == pl->id && pl->playing_index >= 0)
  {
    for (int idx : pl->selected_indices)
    {
      if (idx == pl->playing_index)
      {
        deletes_playing = true;
        break;
      }
    }
  }
  if (deletes_playing)
    stopPlayback();

  std::vector<int> deleted_indices;
  std::error_code ec;
  for (int idx : pl->selected_indices)
  {
    if (idx < 0 || static_cast<size_t>(idx) >= pl->tracks.size())
      continue;
    std::filesystem::path const& p = pl->tracks[static_cast<size_t>(idx)].file;
    std::wstring const ws = p.wstring();
    if (ws.empty() || ws.rfind(L"http://", 0) == 0 || ws.rfind(L"https://", 0) == 0)
      continue;
    if (!std::filesystem::exists(p, ec))
    {
      deleted_indices.push_back(idx);
      continue;
    }

    std::wstring double_nul = ws;
    double_nul.push_back(L'\0');
    SHFILEOPSTRUCTW op{};
    op.hwnd = owner ? owner : playlist_win.hwnd();
    op.wFunc = FO_DELETE;
    op.pFrom = double_nul.c_str();
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT;
    if (SHFileOperationW(&op) == 0 && !op.fAnyOperationsAborted)
      deleted_indices.push_back(idx);
  }

  if (!deleted_indices.empty())
  {
    playlists.removeTracks(pl->id, deleted_indices);
    playlists.saveToDirectory(detail::exeDirectory() / L"PlayList");
    playlist_view.invalidateLayoutCache();
    playlist_win.redraw();
  }
}

void PlayerApp::adjustLyricsTiming(LyricAdjustScope scope, std::int64_t delta_us)
{
  if (current_lyrics.empty() || delta_us == 0)
    return;
  current_lyrics_modified = true;
  if (scope == LyricAdjustScope::AllLines)
  {
    current_lyrics.shiftLines(delta_us);
  }
  else
  {
    auto const pos_us = audio.snapshot().audible_us;
    auto const cur_idx = current_lyrics.lineAt(pos_us, current_lyric_advance_us);
    if (!cur_idx.has_value())
      return;
    size_t const start = *cur_idx;
    size_t const end = (scope == LyricAdjustScope::CurrentLine) ? (start + 1) : current_lyrics.lines.size();
    for (size_t i = start; i < end && i < current_lyrics.lines.size(); ++i)
    {
      current_lyrics.lines[i].time_us += delta_us;
      if (current_lyrics.lines[i].end_time_us.has_value())
        *current_lyrics.lines[i].end_time_us += delta_us;
    }
    if (scope == LyricAdjustScope::CurrentLine)
    {
      std::stable_sort(
          current_lyrics.lines.begin(),
          current_lyrics.lines.end(),
          [](tt::lyrics::LyricLine const& a, tt::lyrics::LyricLine const& b) {
            return a.time_us < b.time_us;
          });
    }
  }
  desktop_lyrics_win.setLyrics(&current_lyrics);
  applyDesktopLyricsConfig();
}

void PlayerApp::promptAdjustAllLyrics(HWND owner)
{
  if (current_lyrics.empty())
    return;
  if (auto ms = showAdjustLyricsOffsetDialog(
          owner, instance, config.font_family, tt::win::resolveDarkMode(config.ui_theme)))
    adjustLyricsTiming(LyricAdjustScope::AllLines, (*ms) * 1000LL);
}

void PlayerApp::importPlaylistFiles(HWND owner)
{
  auto files = tt::win::openPlaylistFilesDialog(owner, true);
  if (files.empty())
    return;
  std::uint64_t last_added_id = 0;
  for (auto const& path : files)
  {
    std::wstring name = path.stem().wstring();
    if (name.empty())
      name = L"新列表";
    std::uint64_t const new_id = playlists.createPlaylist(name);
    playlists.importM3u8(new_id, path);
    last_added_id = new_id;
  }
  if (last_added_id != 0)
    switchActivePlaylist(last_added_id);
  else
    playlist_win.redraw();
}

void PlayerApp::executePlaylistSort(UINT sort_cmd)
{
  auto* pl = playlists.activePlaylist();
  if (!pl || pl->tracks.size() <= 1)
    return;

  std::uint64_t playing_track_id = 0;
  if (pl->playing_index >= 0 && pl->playing_index < static_cast<int>(pl->tracks.size()))
    playing_track_id = pl->tracks[static_cast<size_t>(pl->playing_index)].id;

  if (sort_cmd == detail::CmdSortShuffle)
  {
    playlist_last_sort_cmd = 0;
    playlist_sort_ascending = false;
    std::mt19937 g{std::random_device{}()};
    std::shuffle(pl->tracks.begin(), pl->tracks.end(), g);
  }
  else
  {
    bool const ascending = (sort_cmd == playlist_last_sort_cmd) ? !playlist_sort_ascending : true;
    playlist_last_sort_cmd = sort_cmd;
    playlist_sort_ascending = ascending;

    tt::playlist::TitleFormatOptions fmt_opts;
    fmt_opts.show_number = false;
    fmt_opts.use_tag_format = config.tag_format;
    fmt_opts.tag_format = config.tag_title_format;
    fmt_opts.default_format = config.default_title_format;

    if (sort_cmd == detail::CmdSortByFileTime)
    {
      for (auto& tr : pl->tracks)
      {
        if (tr.file_mtime == 0 && tr.available)
          tr.file_mtime = tt::playlist::queryFileMtime(tr.file);
      }
    }

    std::stable_sort(pl->tracks.begin(), pl->tracks.end(), [&](auto const& a, auto const& b) {
      int cmp = 0;
      switch (sort_cmd)
      {
        case detail::CmdSortByTitle:
        {
          std::wstring const ta = tt::playlist::formatPlaylistTitle(a, fmt_opts, -1);
          std::wstring const tb = tt::playlist::formatPlaylistTitle(b, fmt_opts, -1);
          cmp = _wcsicmp(ta.c_str(), tb.c_str());
          break;
        }
        case detail::CmdSortByFilename:
          cmp = _wcsicmp(a.file.filename().c_str(), b.file.filename().c_str());
          break;
        case detail::CmdSortByPath:
          cmp = _wcsicmp(a.file.c_str(), b.file.c_str());
          break;
        case detail::CmdSortByAlbum:
          cmp = _wcsicmp(a.album.c_str(), b.album.c_str());
          break;
        case detail::CmdSortByRating:
          cmp = (a.rating < b.rating) ? -1 : ((a.rating > b.rating) ? 1 : 0);
          break;
        case detail::CmdSortByFileTime:
          cmp = (a.file_mtime < b.file_mtime) ? -1 : ((a.file_mtime > b.file_mtime) ? 1 : 0);
          break;
        case detail::CmdSortByTrackNum:
          cmp = (a.track_number < b.track_number) ? -1 : ((a.track_number > b.track_number) ? 1 : 0);
          break;
        case detail::CmdSortByDuration:
          cmp = (a.duration_us < b.duration_us) ? -1 : ((a.duration_us > b.duration_us) ? 1 : 0);
          break;
        default:
          return false;
      }
      return ascending ? (cmp < 0) : (cmp > 0);
    });
  }

  pl->playing_index = -1;
  if (playing_track_id != 0)
  {
    for (size_t i = 0; i < pl->tracks.size(); ++i)
    {
      if (pl->tracks[i].id == playing_track_id)
      {
        pl->playing_index = static_cast<int>(i);
        break;
      }
    }
  }
  pl->selected_indices.clear();
  playlist_view.invalidateLayoutCache();
  if (pl->playing_index >= 0)
  {
    playlist_view.ensureVisible(
        pl->playing_index,
        static_cast<int>(pl->tracks.size()),
        playlist_win.playlistListBoundsPublic().height);
    syncPlaylistScrollState();
  }
  playlist_win.redraw();
}

bool PlayerApp::executePlaylistFind(PlaylistFindQuery const& q, bool select_all)
{
  auto* pl = playlists.activePlaylist();
  if (!pl || pl->tracks.empty() || !q.hasAnyTerm())
    return false;

  tt::playlist::TitleFormatOptions fmt_opts;
  fmt_opts.show_number = false;
  fmt_opts.use_tag_format = config.tag_format;
  fmt_opts.tag_format = config.tag_title_format;
  fmt_opts.default_format = config.default_title_format;

  auto toLow = [](std::wstring s) {
    for (wchar_t& ch : s)
      ch = static_cast<wchar_t>(std::towlower(ch));
    return s;
  };
  auto isWordChar = [](wchar_t ch) {
    return std::iswalnum(ch) || ch == L'_';
  };
  auto fieldMatch = [&](std::wstring const& haystack_raw, std::wstring const& needle_raw) -> bool {
    if (needle_raw.empty())
      return true;
    std::wstring const hay = q.match_case ? haystack_raw : toLow(haystack_raw);
    std::wstring const ned = q.match_case ? needle_raw : toLow(needle_raw);
    if (!q.whole_word)
      return hay.find(ned) != std::wstring::npos;
    size_t pos = 0;
    while ((pos = hay.find(ned, pos)) != std::wstring::npos)
    {
      bool const left_ok = (pos == 0) || !isWordChar(hay[pos - 1]);
      bool const right_ok = (pos + ned.size() >= hay.size()) || !isWordChar(hay[pos + ned.size()]);
      if (left_ok && right_ok)
        return true;
      ++pos;
    }
    return false;
  };

  auto matchesTrack = [&](tt::playlist::TrackItem const& tr) -> bool {
    if (q.quick)
    {
      std::wstring const disp = tt::playlist::formatPlaylistTitle(tr, fmt_opts, -1);
      return fieldMatch(disp, q.title) || fieldMatch(tr.file.filename().wstring(), q.title);
    }
    if (!q.title.empty())
    {
      std::wstring const disp = tt::playlist::formatPlaylistTitle(tr, fmt_opts, -1);
      if (!fieldMatch(tr.title.empty() ? disp : tr.title, q.title) && !fieldMatch(disp, q.title))
        return false;
    }
    if (!q.artist.empty() && !fieldMatch(tr.artist, q.artist))
      return false;
    if (!q.album.empty() && !fieldMatch(tr.album, q.album))
      return false;
    return true;
  };

  int const count = static_cast<int>(pl->tracks.size());
  bool const all = select_all || q.quick;
  if (all)
  {
    std::vector<int> matched;
    for (int i = 0; i < count; ++i)
    {
      if (matchesTrack(pl->tracks[static_cast<size_t>(i)]))
        matched.push_back(i);
    }
    pl->selected_indices = matched;
    if (!matched.empty())
    {
      pl->focused_index = matched.front();
      playlist_view.ensureVisible(matched.front(), count, playlist_win.playlistListBoundsPublic().height);
      syncPlaylistScrollState();
    }
    playlist_win.redraw();
    return !matched.empty();
  }

  int const cur = !pl->selected_indices.empty()
      ? std::clamp(pl->selected_indices.front(), 0, count - 1)
      : (q.search_down ? -1 : count);
  for (int step = 1; step <= count; ++step)
  {
    int const idx = q.search_down
        ? ((cur + step + count) % count)
        : ((cur - step + count * 2) % count);
    if (matchesTrack(pl->tracks[static_cast<size_t>(idx)]))
    {
      pl->selected_indices = {idx};
      pl->focused_index = idx;
      playlist_view.ensureVisible(idx, count, playlist_win.playlistListBoundsPublic().height);
      syncPlaylistScrollState();
      playlist_win.redraw();
      return true;
    }
  }
  return false;
}

void PlayerApp::applyDesktopLyricsConfig()
{
  DesktopLyricsStyle st;
  st.font_family = config.desklrc_font_family.empty() ? config.font_family : config.desklrc_font_family;
  st.font_size = config.desklrc_font_size;
  st.font_weight = config.desklrc_font_weight;
  st.font_italic = config.desklrc_font_italic;
  st.color_text = config.desklrc_color_text;
  st.color_hilight = config.desklrc_color_hilight;
  st.color_outline = config.desklrc_color_outline;
  st.color_bg = config.desklrc_color_bg;
  st.align = config.desklrc_align;
  st.text_alpha = config.desklrc_text_alpha;
  st.bg_alpha = config.desklrc_bg_alpha;
  st.outline = config.desklrc_outline;
  st.shadow = config.desklrc_shadow;
  st.smooth = config.desklrc_smooth;
  st.show_bg = config.desklrc_show_bg;
  st.auto_width = config.desklrc_auto_width;
  st.two_lines = config.desklrc_two_lines;
  st.karaoke_sweep = config.desklrc_karaoke;
  st.locked = config.desklrc_locked;
  st.topmost = config.desklrc_topmost;
  st.bg_passthrough = config.desklrc_bg_passthrough;
  st.lyric_advance_us = current_lyric_advance_us;
  st.dark_menu = tt::win::resolveDarkMode(config.ui_theme);
  desktop_lyrics_win.applyStyle(st);
  bool const active_show = config.mini_mode ? config.mini_show_lyrics : config.show_lyrics;
  bool const should_show = !fs_panels_hidden && config.desklrc_mode && active_show && (!config.lyric_auto_visible || !current_lyrics.empty());
  desktop_lyrics_win.setVisible(should_show);
}

void PlayerApp::applyWindowLyricsState()
{
  applying_lyric_state = true;
  struct Guard {
    bool& flag;
    ~Guard() { flag = false; }
  } guard{applying_lyric_state};

  bool const has_lrc_win = (current_skin.findWindow(tt::skin::SkinWindowKind::Lyric) != nullptr);
  bool const auto_ok = (!config.lyric_auto_visible || !current_lyrics.empty());
  bool const want_mini_lrc = config.mini_mode;
  bool const was_mini_lrc = lyric_win.renderState().mini_lyric_mode;

  if (want_mini_lrc)
  {
    int const mini_h = std::max(16, mini_win.designSize().height);
    bool const should_show = !fs_panels_hidden && has_lrc_win && !config.desklrc_mode && config.mini_show_lyrics && auto_ok;

    if (!was_mini_lrc)
    {
      if (lyric_win.hwnd() && lyric_win.isVisible())
      {
        POINT const p = lyric_win.position();
        tt::core::SizeI const dsz = lyric_win.activeDesignSize();
        config.lyric_pos = {true, p.x, p.y, dsz.width, dsz.height};
      }
      lyric_win.setMiniLyricMode(true, mini_h);
    }
    else
    {
      lyric_win.setMiniLyricMode(true, mini_h);
    }

    if (should_show)
    {
      if (config.mini_lyric_pos.valid && config.mini_lyric_pos.width >= 50)
      {
        lyric_win.setDesignSizeOverride(config.mini_lyric_pos.width, mini_h);
        lyric_win.setPosition(config.mini_lyric_pos.x, config.mini_lyric_pos.y);
      }
      else
      {
        int const default_w = 300;
        lyric_win.setDesignSizeOverride(default_w, mini_h);
        RECT mr{};
        if (mini_win.hwnd() && GetWindowRect(mini_win.hwnd(), &mr))
        {
          RECT lr{};
          GetWindowRect(lyric_win.hwnd(), &lr);
          int const lrc_px_w = std::max(50, static_cast<int>(lr.right - lr.left));
          int nx = mr.right;
          int ny = mr.top;
          HMONITOR mon = MonitorFromWindow(mini_win.hwnd(), MONITOR_DEFAULTTONEAREST);
          MONITORINFO mi{};
          mi.cbSize = sizeof(mi);
          if (GetMonitorInfoW(mon, &mi) && nx + lrc_px_w > mi.rcWork.right)
          {
            if (mr.left - lrc_px_w >= mi.rcWork.left)
              nx = mr.left - lrc_px_w;
            else
              nx = std::max<int>(mi.rcWork.left, mi.rcWork.right - lrc_px_w);
          }
          lyric_win.setPosition(nx, ny);
        }
      }
    }

    lyric_win.renderState().hide_skin_chrome = (config.lyric_transparent && config.lyric_trans_skin);
    lyric_win.renderState().clear_lyric_bg = config.lyric_transparent;
    lyric_win.setVisible(should_show);
    if (should_show)
      lyric_win.redraw();
    mini_win.setButtonToggled(L"lyric", config.mini_show_lyrics && auto_ok);
    player_win.setButtonToggled(L"lyric", config.show_lyrics && auto_ok);
    return;
  }

  if (was_mini_lrc)
  {
    if (lyric_win.hwnd() && lyric_win.isVisible())
    {
      POINT const p = lyric_win.position();
      tt::core::SizeI const dsz = lyric_win.activeDesignSize();
      config.mini_lyric_pos = {true, p.x, p.y, dsz.width, dsz.height};
    }
    WindowPosConfig const saved_normal_pos = config.lyric_pos;
    lyric_win.setMiniLyricMode(false, 0);
    tt::core::SizeI const def_sz = lyric_win.designSize();
    if (saved_normal_pos.valid)
    {
      int const w = saved_normal_pos.width > 0 ? saved_normal_pos.width : def_sz.width;
      int const h = saved_normal_pos.height > 0 ? saved_normal_pos.height : def_sz.height;
      lyric_win.setDesignSizeOverride(w, h);
      lyric_win.setPosition(saved_normal_pos.x, saved_normal_pos.y);
    }
    else
    {
      lyric_win.setDesignSizeOverride(def_sz.width, def_sz.height);
      RECT pr{};
      if (player_win.hwnd() && GetWindowRect(player_win.hwnd(), &pr))
        lyric_win.setPosition(pr.right, pr.top);
    }
  }

  bool const should_show = !fs_panels_hidden && has_lrc_win && !config.desklrc_mode && config.show_lyrics && auto_ok;
  lyric_win.renderState().hide_skin_chrome = (config.lyric_transparent && config.lyric_trans_skin);
  lyric_win.renderState().clear_lyric_bg = config.lyric_transparent;
  lyric_win.setVisible(should_show);

  if (should_show && config.lyric_auto_width && lyric_win.hwnd() && gfx.dwriteFactory())
  {
    tt::skin::SkinWindow const* sw = current_skin.findWindow(tt::skin::SkinWindowKind::Lyric);
    if (sw && sw->has_resize_rect)
    {
      tt::core::SizeI const min_sz = lyric_win.designSize();
      tt::core::SizeI const cur_sz = lyric_win.activeDesignSize();
      tt::core::RectI const area_rc = lyric_win.lyricAreaBoundsPublic();
      int const chrome_w = std::max(0, cur_sz.width - area_rc.width);

      std::wstring const fam = config.lyric_font_family.empty() ? config.font_family : config.lyric_font_family;
      auto const user_fonts = tt::core::parseFontFamilyList(fam);
      wchar_t const* primary_font = user_fonts.empty() ? tt::core::kDefaultFontChain[0] : user_fonts[0].c_str();
      float const px = static_cast<float>(std::clamp(config.lyric_font_size, 8, 48));
      tt::win::ComPtr<IDWriteTextFormat> fmt;
      float widest = 0.0f;
      if (SUCCEEDED(gfx.dwriteFactory()->CreateTextFormat(
              primary_font, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
              px, L"zh-CN", fmt.GetAddressOf())) && fmt)
      {
        fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        for (auto const& ln : current_lyrics.lines)
        {
          if (ln.text.empty())
            continue;
          tt::win::ComPtr<IDWriteTextLayout> tl;
          if (SUCCEEDED(gfx.dwriteFactory()->CreateTextLayout(
                  ln.text.c_str(), static_cast<UINT32>(ln.text.size()),
                  fmt.Get(), 8192.0f, px * 2.0f, tl.GetAddressOf())) && tl)
          {
            DWRITE_TEXT_METRICS tm{};
            if (SUCCEEDED(tl->GetMetrics(&tm)))
              widest = std::max(widest, tm.widthIncludingTrailingWhitespace);
          }
        }
      }

      float const scale = std::max(0.5f, lyric_win.effectiveScale());
      HMONITOR mon = MonitorFromWindow(lyric_win.hwnd(), MONITOR_DEFAULTTONEAREST);
      MONITORINFO mi{};
      mi.cbSize = sizeof(mi);
      int max_design_w = 1920;
      RECT work{0, 0, 1920, 1080};
      if (GetMonitorInfoW(mon, &mi))
      {
        work = mi.rcWork;
        max_design_w = std::max(min_sz.width, static_cast<int>(std::floor(static_cast<float>(work.right - work.left) / scale)));
      }
      int const pad_w = 24;
      int const content_w = (widest > 1.0f) ? static_cast<int>(std::ceil(widest)) + pad_w : 0;
      int const target_w = std::clamp(std::max(min_sz.width, chrome_w + content_w), min_sz.width, max_design_w);
      if (target_w != cur_sz.width)
      {
        RECT lr{};
        RECT pr{};
        GetWindowRect(lyric_win.hwnd(), &lr);
        if (player_win.hwnd())
          GetWindowRect(player_win.hwnd(), &pr);
        int const new_px_w = static_cast<int>(std::lround(static_cast<float>(target_w) * scale));
        bool const keep_left = (pr.left < lr.right) && (lr.right != work.right) &&
            (lr.right != pr.right || pr.left <= lr.left);
        int const new_left = keep_left ? lr.left : (lr.right - new_px_w);
        lyric_win.setDesignSizeOverride(target_w, cur_sz.height);
        lyric_win.setPosition(new_left, lr.top);
      }
    }
  }

  if (should_show)
    lyric_win.redraw();
  player_win.setButtonToggled(L"lyric", config.show_lyrics && auto_ok);
  mini_win.setButtonToggled(L"lyric", config.mini_show_lyrics && auto_ok);
  lyric_win.setButtonToggled(L"ontop", config.lyric_topmost);
  lyric_win.setButtonToggled(L"desklrc", config.desklrc_mode);
  syncLyricEditorBounds();
}

void PlayerApp::onSkinWindowMovedOrSized(SkinHost* sender)
{
  if (sender == &lyric_win)
  {
    if (!applying_lyric_state && lyric_win.hwnd() && lyric_win.isVisible())
    {
      POINT const p = lyric_win.position();
      tt::core::SizeI const dsz = lyric_win.activeDesignSize();
      if (lyric_win.renderState().mini_lyric_mode)
        config.mini_lyric_pos = {true, p.x, p.y, dsz.width, dsz.height};
      else
        config.lyric_pos = {true, p.x, p.y, dsz.width, dsz.height};
    }
    syncLyricEditorBounds();
  }
}

void PlayerApp::onSystemThemeChanged()
{
  tt::win::applyAppTheme(config.ui_theme);
}

void PlayerApp::syncLyricEditorBounds()
{
  if (!lyric_editor.hwnd())
    return;
  bool const vis = lyric_editor.isOpen() && lyric_win.isVisible();
  RECT const rc = lyric_win.lyricAreaScreenRect();
  lyric_editor.syncBounds(rc, vis, config.always_on_top || config.lyric_topmost);
}

void PlayerApp::enterLyricEditor()
{
  if (fullscreen_mode != tt::visual::FullscreenMode::None && fullscreen_win.isVisible())
    exitFullscreen();

  if (config.desklrc_mode)
  {
    config.desklrc_mode = false;
    applyDesktopLyricsConfig();
  }
  if (config.mini_mode)
    handleControlCommand(tt::core::CommandId::ToggleMiniMode, L"mini", 1.0f, false, &mini_win);
  if (!config.show_lyrics)
    config.show_lyrics = true;

  // Ensure lyric window is visible even when lyric_auto_visible is enabled and there are no lyrics yet
  lyric_win.renderState().hide_skin_chrome = (config.lyric_transparent && config.lyric_trans_skin);
  lyric_win.renderState().clear_lyric_bg = config.lyric_transparent;
  lyric_win.setVisible(true);
  player_win.setButtonToggled(L"lyric", true);

  std::wstring initial_text;
  std::filesystem::path edit_path = current_lyric_file_path;
  bool init_mod = current_lyrics_modified || (current_lyric_advance_us != 0);

  std::error_code ec;
  if (!edit_path.empty() && !init_mod && std::filesystem::exists(edit_path, ec) && !ec)
  {
    std::ifstream ifs(edit_path, std::ios::binary);
    if (ifs.is_open())
    {
      std::string bytes((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
      initial_text = tt::core::decodeBytes(bytes, tt::core::TextEncoding::Auto).text;
    }
  }
  else if (!current_lyrics.empty())
  {
    if (!current_lyrics.title.empty()) initial_text += L"[ti:" + current_lyrics.title + L"]\r\n";
    if (!current_lyrics.artist.empty()) initial_text += L"[ar:" + current_lyrics.artist + L"]\r\n";
    if (!current_lyrics.album.empty()) initial_text += L"[al:" + current_lyrics.album + L"]\r\n";
    if (!current_lyrics.author.empty()) initial_text += L"[by:" + current_lyrics.author + L"]\r\n";
    for (auto const& ln : current_lyrics.lines)
    {
      std::int64_t const eff_us = std::max<std::int64_t>(0, ln.time_us - current_lyrics.offset_us - current_lyric_advance_us);
      std::int64_t const total_ms = (eff_us + 500LL) / 1000LL;
      wchar_t tbuf[32]{};
      swprintf_s(tbuf, L"[%02lld:%02lld.%02lld]",
          static_cast<long long>(total_ms / 60000LL),
          static_cast<long long>((total_ms / 1000LL) % 60LL),
          static_cast<long long>((total_ms % 1000LL) / 10LL));
      initial_text += tbuf;
      initial_text += ln.text;
      initial_text += L"\r\n";
    }
  }

  std::filesystem::path suggested_path = edit_path;
  if (suggested_path.empty())
  {
    if (auto const* pl = playlists.playingPlaylist();
        pl && pl->playing_index >= 0 && pl->playing_index < static_cast<int>(pl->tracks.size()))
    {
      suggested_path = pl->tracks[static_cast<size_t>(pl->playing_index)].file;
      suggested_path.replace_extension(L".lrc");
    }
  }

  LyricEditorStyle est;
  est.font_family = config.lyric_font_family.empty() ? config.font_family : config.lyric_font_family;
  est.font_size = config.lyric_font_size;
  est.font_weight = config.lyric_font_weight;
  est.font_italic = config.lyric_font_italic;
  est.skin_scale = lyric_win.effectiveScale();
  est.color_text = current_skin.lyric_colors.text;
  est.color_hilight = current_skin.lyric_colors.hilight;
  est.color_bg = current_skin.lyric_colors.bkgnd;
  est.dark_theme = tt::win::resolveDarkMode(config.ui_theme);

  LyricEditorCallbacks cb;
  cb.get_playback_us = [this]() -> std::int64_t {
    return audio.snapshot().audible_us;
  };
  cb.is_playing = [this]() -> bool {
    return audio.snapshot().state == tt::audio::AudioState::Playing;
  };
  cb.can_seek = [this]() -> bool {
    auto const st = audio.snapshot().state;
    return (st == tt::audio::AudioState::Playing || st == tt::audio::AudioState::Paused) && current_duration_us > 0;
  };
  cb.on_play = [this]() {
    if (audio.snapshot().state != tt::audio::AudioState::Playing)
      playPauseToggle();
  };
  cb.on_pause = [this]() {
    if (audio.snapshot().state == tt::audio::AudioState::Playing)
      playPauseToggle();
  };
  cb.on_seek_back = [this]() { executeHotKeyCommand(hotkey_cmd::kSeekBack); };
  cb.on_seek_forward = [this]() { executeHotKeyCommand(hotkey_cmd::kSeekForward); };
  cb.get_save_modified_mode = [this]() { return config.lyric_save_modified; };
  cb.get_save_compress = [this]() { return config.lyric_save_compress; };
  cb.on_exit_editor = [this](std::wstring const& final_text, std::filesystem::path const& final_path, bool saved) {
    if (saved)
    {
      current_lyric_file_path = final_path;
      current_lyrics_modified = false;
    }
    if (!final_text.empty() || saved)
    {
      current_lyrics = tt::lyrics::parseLrc(final_text, config.lyric_trim_spaces);
      current_lyric_advance_us = 0;
      desktop_lyrics_win.setLyrics(&current_lyrics);
    }
    applyWindowLyricsState();
    applyDesktopLyricsConfig();
    renderFullscreen();
  };

  RECT const area_rc = lyric_win.lyricAreaScreenRect();
  lyric_editor.open(
      instance,
      lyric_win.hwnd(),
      &gfx,
      area_rc,
      config.always_on_top || config.lyric_topmost,
      initial_text,
      edit_path,
      suggested_path,
      init_mod,
      est,
      std::move(cb));
}

void PlayerApp::reloadCurrentLyrics()
{
  auto const* pl = playlists.playingPlaylist();
  if (!pl || pl->playing_index < 0 || pl->playing_index >= static_cast<int>(pl->tracks.size()))
    return;
  auto const& item = pl->tracks[static_cast<size_t>(pl->playing_index)];
  tt::core::TextEncoding enc_hint = tt::core::TextEncoding::Auto;
  switch (config.lyric_encoding)
  {
    case 1: enc_hint = tt::core::TextEncoding::Utf8; break;
    case 2: enc_hint = tt::core::TextEncoding::Gbk; break;
    case 3: enc_hint = tt::core::TextEncoding::Big5; break;
    case 4: enc_hint = tt::core::TextEncoding::ShiftJis; break;
    case 5: enc_hint = tt::core::TextEncoding::Utf16Le; break;
    default: enc_hint = tt::core::TextEncoding::Auto; break;
  }
  auto loaded = tt::lyrics::loadLyricsForTrack(
      item.file, item.artist, item.title, config.lyric_search_dirs, enc_hint,
      false, config.lyric_trim_spaces);
  current_lyrics = std::move(loaded.lyrics);
  current_lyric_file_path = std::move(loaded.file_path);
  current_lyrics_modified = false;
  current_lyric_advance_us = 0;
  desktop_lyrics_win.setLyrics(&current_lyrics);
  applyDesktopLyricsConfig();
  applyWindowLyricsState();
  renderFullscreen();
}

bool PlayerApp::onLyricDragBegin(int logical_x, int logical_y)
{
  if (!config.lyric_drag_seek || current_lyrics.empty())
    return false;
  lyric_view.beginDrag(logical_x, logical_y);
  return lyric_view.isDragging();
}

void PlayerApp::onLyricDragMove(int logical_x, int logical_y)
{
  lyric_view.updateDrag(logical_x, logical_y);
}

void PlayerApp::onLyricDragEnd()
{
  if (auto target_us = lyric_view.endDrag())
  {
    audio.seek(static_cast<tt::audio::TimeUs>(std::max<std::int64_t>(0, *target_us)));
    updateLiveState();
  }
}

void PlayerApp::onLyricDragCancel()
{
  lyric_view.cancelDrag();
}

void PlayerApp::showLyricContextMenu(POINT screen_pt)
{
  HWND owner = lyric_win.hwnd() ? lyric_win.hwnd() : player_win.hwnd();
  if (!owner)
    return;

  enum LyricCtxCmd : UINT {
    kLrcAssoc = 1001,
    kLrcEdit = 1002,
    kLrcReload = 1003,
    kLrcEmbed = 1004,
    kLrcDispKaraoke = 1010,
    kLrcDispTrans = 1011,
    kLrcDispFadeCur = 1012,
    kLrcTopmost = 1020,
    kLrcDeskMode = 1021,
    kLrcFsLyrics = 1030,
    kLrcFsVisual = 1031,
    kLrcFsCombined = 1032,
    kLrcOptions = 1040,
    kLrcAdjustBase = 1100,
  };

  int const dpi = tt::win::windowDpi(owner);
  int const icon_px = std::max(16, MulDiv(16, dpi, 96));
  HMENU menu = CreatePopupMenu();
  if (!menu)
    return;

  auto addItem = [&](HMENU target, UINT id, wchar_t const* text, UINT svg_id = 0, bool checked = false, bool enabled = true) {
    UINT flags = MF_STRING | (checked ? MF_CHECKED : 0) | (enabled ? 0 : MF_GRAYED);
    AppendMenuW(target, flags, id, text);
    if (svg_id != 0)
      menu_icons.setMenuItemIcon(target, id, instance, gfx, svg_id, icon_px);
  };
  auto addPopup = [&](HMENU target, HMENU sub, wchar_t const* text, UINT svg_id = 0) {
    int const pos = GetMenuItemCount(target);
    AppendMenuW(target, MF_POPUP, reinterpret_cast<UINT_PTR>(sub), text);
    if (svg_id != 0 && pos >= 0)
      menu_icons.setMenuItemIcon(target, static_cast<UINT>(pos), instance, gfx, svg_id, icon_px, true);
  };

  // Group 1: 调整歌词
  bool const has_lyrics = !current_lyrics.empty();
  bool const has_cur = has_lyrics &&
      current_lyrics.lineAt(audio.snapshot().audible_us, current_lyric_advance_us).has_value();
  HMENU adjust_menu = CreatePopupMenu();
  populateLyricAdjustMenu(adjust_menu, has_lyrics, has_cur, kLrcAdjustBase);
  addPopup(menu, adjust_menu, L"调整歌词", TT_IDR_SVG_LYRIC_ADJUST);

  // Group 2: 关联歌词(禁用) / 编辑歌词 / 重新载入
  AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  addItem(menu, kLrcEdit, L"编辑歌词(&E)", 0, false, true);
  addItem(menu, kLrcReload, L"重新载入(&R)", 0, false, playlists.playingPlaylist() != nullptr);

  // Group 3: 显示方式 / 总在最前 / 显示桌面歌词 / 全屏显示
  AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  HMENU disp_menu = CreatePopupMenu();
  addItem(disp_menu, kLrcDispKaraoke, L"卡拉OK方式", 0, config.lyric_karaoke);
  addItem(disp_menu, kLrcDispTrans, L"以背景色透明", 0, config.lyric_transparent);
  addItem(disp_menu, kLrcDispFadeCur, L"淡入淡出当前行", 0, config.lyric_fade_current);
  addPopup(menu, disp_menu, L"显示方式");

  bool const lrc_topmost_checked = config.mini_mode ? config.mini_always_on_top : config.lyric_topmost;
  addItem(menu, kLrcTopmost, L"总在最前(&T)", TT_IDR_SVG_ONTOP, lrc_topmost_checked);
  addItem(menu, kLrcDeskMode, L"显示桌面歌词", TT_IDR_SVG_LYRICS, config.desklrc_mode);

  bool const fs_enabled = (audio.snapshot().state == tt::audio::AudioState::Playing) ||
                          (fullscreen_mode != tt::visual::FullscreenMode::None);
  HMENU fs_menu = CreatePopupMenu();
  addItem(fs_menu, kLrcFsLyrics, L"歌词全屏", 0, fullscreen_mode == tt::visual::FullscreenMode::LyricsOnly, fs_enabled);
  addItem(fs_menu, kLrcFsVisual, L"视觉全屏", 0, fullscreen_mode == tt::visual::FullscreenMode::VisualOnly, fs_enabled);
  AppendMenuW(fs_menu, MF_SEPARATOR, 0, nullptr);
  addItem(fs_menu, kLrcFsCombined, L"视觉+歌词全屏", 0, fullscreen_mode == tt::visual::FullscreenMode::Combined, fs_enabled);
  addPopup(menu, fs_menu, L"全屏显示", TT_IDR_SVG_FULLSCREEN);

  // Group 5: 选项
  AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  addItem(menu, kLrcOptions, L"选项(&P)...", TT_IDR_SVG_OPTIONS);

  SetForegroundWindow(owner);
  UINT const picked = static_cast<UINT>(TrackPopupMenuEx(
      menu, TPM_RETURNCMD | TPM_LEFTBUTTON | TPM_RIGHTBUTTON,
      screen_pt.x, screen_pt.y, owner, nullptr));
  DestroyMenu(menu);
  if (picked == 0)
    return;

  if (dispatchLyricAdjustCommand(
          picked, kLrcAdjustBase,
          [this](LyricAdjustScope sc, std::int64_t du) { adjustLyricsTiming(sc, du); },
          [this, owner]() { promptAdjustAllLyrics(owner); }))
  {
    return;
  }

  switch (picked)
  {
    case kLrcEdit:
      enterLyricEditor();
      break;
    case kLrcReload:
      reloadCurrentLyrics();
      break;
    case kLrcDispKaraoke:
      config.lyric_karaoke = !config.lyric_karaoke;
      applyWindowLyricsState();
      config.saveToXml(detail::exeDirectory() / L"TTPlayer.xml");
      break;
    case kLrcDispTrans:
      config.lyric_transparent = !config.lyric_transparent;
      applyWindowLyricsState();
      config.saveToXml(detail::exeDirectory() / L"TTPlayer.xml");
      break;
    case kLrcDispFadeCur:
      config.lyric_fade_current = !config.lyric_fade_current;
      applyWindowLyricsState();
      config.saveToXml(detail::exeDirectory() / L"TTPlayer.xml");
      break;
    case kLrcTopmost:
      if (config.mini_mode)
        config.mini_always_on_top = !config.mini_always_on_top;
      else
        config.lyric_topmost = !config.lyric_topmost;
      applyTopmostForCurrentMode();
      config.saveToXml(detail::exeDirectory() / L"TTPlayer.xml");
      break;
    case kLrcDeskMode:
      handleControlCommand(tt::core::CommandId::ToggleDesktopLyrics, L"desklrc", 1.0f, false, &lyric_win);
      break;
    case kLrcFsLyrics:
      enterFullscreen(tt::visual::FullscreenMode::LyricsOnly);
      break;
    case kLrcFsVisual:
      enterFullscreen(tt::visual::FullscreenMode::VisualOnly);
      break;
    case kLrcFsCombined:
      enterFullscreen(tt::visual::FullscreenMode::Combined);
      break;
    case kLrcOptions:
      openOptionsDialog(owner, 6);
      break;
    default:
      break;
  }
}

void PlayerApp::openOptionsDialog(HWND owner, int initial_page)
{
  auto const shared_devs = audio.enumerateDevices(tt::audio::OutputMode::Shared);
  auto const wasapi_devs = audio.enumerateDevices(tt::audio::OutputMode::WasapiExclusive);
  int prev_buf = config.buffer_ms;
  auto prev_mix = config.mix_opts;
  int prev_fs_display_mode = config.fs_display_mode;

  OptionsDialogParams params;
  params.instance = instance;
  params.owner = owner;
  params.config = &config;
  params.gfx = &gfx;
  params.shared_devices = &shared_devs;
  params.wasapi_devices = &wasapi_devs;
  params.skin_files = discoverSkinFiles();
  params.playlist_colors = &current_skin.playlist_colors;
  params.visual_colors = &current_skin.visual_colors;
  params.lyric_colors = &current_skin.lyric_colors;
  params.on_apply_skin = [this](std::wstring const& sp) {
    if (sp.empty() || sp == L"<DEFAULT_SKIN>")
      loadDefaultSkin();
    else
      loadSkin(std::filesystem::path(sp));
  };
  auto applySavedConfig = [this, prev_buf = std::ref(prev_buf), prev_mix = std::ref(prev_mix), prev_fs_display_mode = std::ref(prev_fs_display_mode)]() mutable {
    applyTopmostForCurrentMode();
    tt::win::applyAppTheme(config.ui_theme);
    for (SkinHost* h : all_windows)
      h->setCustomScalePercent(config.ui_scale_percent);
    int const resolved_dev = resolveConfiguredDeviceId();
    bool const dev_changed =
        (config.output_mode != audio.outputMode() ||
         resolved_dev != audio.currentDeviceId());
    bool const stream_cfg_changed =
        (config.buffer_ms != prev_buf.get() ||
         config.mix_opts.channels != prev_mix.get().channels ||
         config.mix_opts.normalize_matrix != prev_mix.get().normalize_matrix ||
         config.mix_opts.resample_rate != prev_mix.get().resample_rate ||
         config.mix_opts.resample_quality != prev_mix.get().resample_quality);
    audio.setChannelMixOptions(config.mix_opts);
    audio.setReplayGainOptions({config.replay_gain_mode, config.replay_gain_preamp_db});
    audio.setBufferMs(config.buffer_ms);
    audio.setThreadPriorityLevel(config.thread_priority);
    audio.setPlaybackRate(config.playback_speed);
    if (dev_changed || stream_cfg_changed)
    {
      prev_buf.get() = config.buffer_ms;
      prev_mix.get() = config.mix_opts;
      reopenAudioOutputAndResume(dev_changed);
    }
    if (config.minimize_to_tray)
      addTrayIcon();
    else
      removeTrayIcon();
    playlists.setIgnoreMissingOnLoad(config.skip_invalid);
    playlists.setSaveTagsCache(true);
    syncPlaylistTitleFormat();
    applyFontSettings();
    applyDesktopLyricsConfig();
    visual_mode = config.visual_mode;
    SetTimer(player_win.hwnd(), 1, detail::computeVisualTimerMs(player_win.hwnd(), config.visual_fps), nullptr);
    bool const fs_mode_changed = (fullscreen_win.isVisible() &&
        ((config.fs_display_mode == 1) != (prev_fs_display_mode.get() == 1)));
    prev_fs_display_mode.get() = config.fs_display_mode;
    if (fullscreen_mode != tt::visual::FullscreenMode::None && fullscreen_win.isVisible())
    {
      bool const windowed = (config.fs_display_mode == 1);
      bool const want_desktop_trans = (fullscreen_mode == tt::visual::FullscreenMode::LyricsOnly) && config.fs_lyric_transparent;
      if (fs_mode_changed)
      {
        HMONITOR mon = MonitorFromWindow(fullscreen_win.hwnd(), MONITOR_DEFAULTTONEAREST);
        fullscreen_win.show(mon, windowed, tt::win::resolveDarkMode(config.ui_theme), want_desktop_trans);
      }
      else
      {
        fullscreen_win.setDesktopTransparent(want_desktop_trans);
      }
      syncFullscreenPanels(!windowed && !want_desktop_trans);
      renderFullscreen();
    }
    lyric_view.invalidateFormatCache();
    applyWindowLyricsState();
    updateLiveState();
    playlist_view.invalidateLayoutCache();
    playlist_win.redraw();
    detail::saveSkinSidecarXml(config.skin_path, player_win, mini_win, playlist_win, eq_win, lyric_win, config, current_skin.playlist_colors, current_skin.visual_colors, current_skin.lyric_colors);
    config.active_playlist_index = playlists.activePlaylistIndex();
    config.play_mode = static_cast<int>(playlists.playMode());
    config.saveToXml(detail::exeDirectory() / L"TTPlayer.xml");
    registerGlobalHotKeys(true);
  };
  params.on_live_mix_opts = [this](tt::audio::ChannelMixOptions const& opts) {
    audio.setChannelMixOptions(opts);
  };
  params.on_live_desklrc = [this](PlayerConfig const& live) {
    DesktopLyricsStyle st;
    st.font_family = live.desklrc_font_family.empty() ? config.font_family : live.desklrc_font_family;
    st.font_size = live.desklrc_font_size;
    st.font_weight = live.desklrc_font_weight;
    st.font_italic = live.desklrc_font_italic;
    st.color_text = live.desklrc_color_text;
    st.color_hilight = live.desklrc_color_hilight;
    st.color_outline = live.desklrc_color_outline;
    st.color_bg = live.desklrc_color_bg;
    st.align = live.desklrc_align;
    st.text_alpha = live.desklrc_text_alpha;
    st.bg_alpha = live.desklrc_bg_alpha;
    st.outline = live.desklrc_outline;
    st.shadow = live.desklrc_shadow;
    st.smooth = live.desklrc_smooth;
    st.show_bg = live.desklrc_show_bg;
    st.auto_width = live.desklrc_auto_width;
    st.two_lines = live.desklrc_two_lines;
    st.karaoke_sweep = live.desklrc_karaoke;
    st.locked = config.desklrc_locked;
    st.topmost = config.desklrc_topmost;
    st.bg_passthrough = config.desklrc_bg_passthrough;
    st.lyric_advance_us = current_lyric_advance_us;
    st.dark_menu = tt::win::resolveDarkMode(config.ui_theme);
    desktop_lyrics_win.applyStyle(st);
  };
  params.on_live_winlrc = [this](PlayerConfig const& live, tt::skin::LyricColors const& lrc_colors) {
    config.lyric_align = live.lyric_align;
    config.lyric_fade_mode = live.lyric_fade_mode;
    config.lyric_line_space = live.lyric_line_space;
    config.lyric_font_size = live.lyric_font_size;
    config.lyric_fade_current = live.lyric_fade_current;
    config.lyric_karaoke = live.lyric_karaoke;
    config.lyric_transparent = live.lyric_transparent;
    config.lyric_trans_skin = live.lyric_trans_skin;
    config.lyric_auto_width = live.lyric_auto_width;
    config.lyric_drag_seek = live.lyric_drag_seek;
    current_skin.lyric_colors = lrc_colors;
    applyWindowLyricsState();
  };
  params.on_live_fullscreen = [this](PlayerConfig const& live) {
    config.fs_lyric_font_size = live.fs_lyric_font_size;
    config.fs_lyric_align = live.fs_lyric_align;
    config.fs_lyric_fade_mode = live.fs_lyric_fade_mode;
    config.fs_lyric_line_space = live.fs_lyric_line_space;
    config.fs_lyric_fade_current = live.fs_lyric_fade_current;
    config.fs_lyric_karaoke = live.fs_lyric_karaoke;
    config.fs_lyric_transparent = live.fs_lyric_transparent;
    config.fs_lyric_auto_font = live.fs_lyric_auto_font;
    config.fs_lyric_color_text = live.fs_lyric_color_text;
    config.fs_lyric_color_hilight = live.fs_lyric_color_hilight;
    config.fs_lyric_color_bg = live.fs_lyric_color_bg;
    if (fullscreen_mode != tt::visual::FullscreenMode::None && fullscreen_win.isVisible())
    {
      bool const windowed = (config.fs_display_mode == 1);
      bool const want_desktop_trans = (fullscreen_mode == tt::visual::FullscreenMode::LyricsOnly) && config.fs_lyric_transparent;
      fullscreen_win.setDesktopTransparent(want_desktop_trans);
      syncFullscreenPanels(!windowed && !want_desktop_trans);
      renderFullscreen();
    }
  };
  params.on_live_playlist = [this](PlayerConfig const& live, tt::skin::PlaylistColors const& pl_colors) {
    config.playlist_font_size = live.playlist_font_size;
    config.title_number = live.title_number;
    current_skin.playlist_colors = pl_colors;
    playlist_view.setFontSize(config.playlist_font_size);
    syncPlaylistTitleFormat();
    syncPlaylistScrollState();
    if (playlist_win.isVisible())
      playlist_win.redraw();
  };
  params.on_app_message = [this](MSG const& msg) {
    return dispatchAppMessage(msg);
  };
  params.on_save = applySavedConfig;
  params.initial_page = initial_page;

  showOptionsDialog(params);
}

void PlayerApp::cycleVisualMode()
{
  using VM = tt::visual::VisualMode;
  if (visual_mode == VM::Starfield)
    visual_mode = VM::Spectrum;
  else if (visual_mode == VM::Spectrum)
    visual_mode = VM::Oscilloscope;
  else
    visual_mode = VM::Starfield;
  config.visual_mode = visual_mode;
  updateLiveState();
}

void PlayerApp::syncFullscreenPanels(bool hide_panels, bool restore_focus)
{
  if (hide_panels)
  {
    if (!fs_panels_hidden)
    {
      fs_saved_mini = config.mini_mode;
      fs_saved_player_vis = config.mini_mode ? mini_win.isVisible() : player_win.isVisible();
      fs_saved_playlist_vis = playlist_win.isVisible();
      fs_saved_eq_vis = eq_win.isVisible();
      fs_saved_lyric_vis = lyric_win.isVisible();
      fs_saved_desklrc_vis = config.desklrc_mode;
      fs_panels_hidden = true;
    }
    for (SkinHost* h : all_windows)
    {
      if (h->isVisible())
        h->setVisible(false);
    }
    desktop_lyrics_win.setVisible(false);
  }
  else if (fs_panels_hidden)
  {
    fs_panels_hidden = false;
    if (fs_saved_mini)
    {
      if (fs_saved_player_vis)
        mini_win.setVisible(true);
      if (fs_saved_lyric_vis)
        applyWindowLyricsState();
      if (restore_focus && mini_win.hwnd())
        SetForegroundWindow(mini_win.hwnd());
    }
    else
    {
      if (fs_saved_player_vis)
        player_win.setVisible(true);
      if (fs_saved_playlist_vis)
        playlist_win.setVisible(true);
      if (fs_saved_eq_vis)
        eq_win.setVisible(true);
      if (fs_saved_lyric_vis)
        applyWindowLyricsState();
      if (restore_focus)
      {
        if (player_win.hwnd())
          SetForegroundWindow(player_win.hwnd());
        raiseVisibleSiblings();
      }
    }
    if (fs_saved_desklrc_vis)
      applyDesktopLyricsConfig();
    applyTopmostForCurrentMode();
  }
}

void PlayerApp::toggleFullscreenLyricOption(UINT cmd)
{
  switch (cmd)
  {
    case detail::CmdFsLyricFadeCurrent:
      config.fs_lyric_fade_current = !config.fs_lyric_fade_current;
      break;
    case detail::CmdFsLyricKaraoke:
      config.fs_lyric_karaoke = !config.fs_lyric_karaoke;
      break;
    case detail::CmdFsLyricTransparent:
      config.fs_lyric_transparent = !config.fs_lyric_transparent;
      break;
    case detail::CmdFsLyricAutoFont:
      config.fs_lyric_auto_font = !config.fs_lyric_auto_font;
      break;
    case detail::CmdFsToggleDisplayMode:
      config.fs_display_mode = (config.fs_display_mode == 1) ? 0 : 1;
      break;
    default:
      return;
  }

  if (fullscreen_mode != tt::visual::FullscreenMode::None && fullscreen_win.isVisible())
  {
    bool const windowed = (config.fs_display_mode == 1);
    bool const want_desktop_trans = (fullscreen_mode == tt::visual::FullscreenMode::LyricsOnly) && config.fs_lyric_transparent;
    if (cmd == detail::CmdFsToggleDisplayMode)
    {
      HMONITOR mon = MonitorFromWindow(fullscreen_win.hwnd(), MONITOR_DEFAULTTONEAREST);
      fullscreen_win.show(mon, windowed, tt::win::resolveDarkMode(config.ui_theme), want_desktop_trans);
    }
    else
    {
      fullscreen_win.setDesktopTransparent(want_desktop_trans);
    }
    syncFullscreenPanels(!windowed && !want_desktop_trans);
    renderFullscreen();
  }
}

void PlayerApp::onSkinEscapeKey()
{
  if (fullscreen_mode == tt::visual::FullscreenMode::LyricsOnly &&
      config.fs_lyric_transparent && fullscreen_win.isVisible())
  {
    exitFullscreen();
  }
}

void PlayerApp::unregisterGlobalHotKeys()
{
  if (!player_win.hwnd())
  {
    registered_hotkey_ids.clear();
    return;
  }
  for (int id : registered_hotkey_ids)
    UnregisterHotKey(player_win.hwnd(), id);
  registered_hotkey_ids.clear();
}

void PlayerApp::registerGlobalHotKeys(bool report_failures)
{
  unregisterGlobalHotKeys();
  if (!player_win.hwnd() || !config.global_hotkeys_enabled)
    return;

  std::wstring failures;
  for (size_t i = 0; i < config.hotkeys.size(); ++i)
  {
    auto const& b = config.hotkeys[i];
    if (b.global.empty())
      continue;
    int const id = static_cast<int>(i + 1);
    UINT const mod = hotKeyModifiersToWin32(b.global.modifiers);
    if (RegisterHotKey(player_win.hwnd(), id, mod, static_cast<UINT>(b.global.vk)))
    {
      registered_hotkey_ids.push_back(id);
    }
    else if (report_failures)
    {
      failures += formatHotKeyChord(b.global) + L" (" + hotKeyCommandLabel(b.command) + L")\n";
    }
  }
  if (!failures.empty())
  {
    std::wstring msg = L"以下全局快捷键注册失败（可能被其他程序占用）：\n\n" + failures;
    HWND owner = player_win.hwnd();
    MessageBoxW(owner, msg.c_str(), L"全局快捷键", MB_OK | MB_ICONWARNING);
  }
}

void PlayerApp::onGlobalHotKey(int hotkey_id)
{
  if (hotkey_id <= 0)
    return;
  size_t const idx = static_cast<size_t>(hotkey_id - 1);
  if (idx < config.hotkeys.size())
    executeHotKeyCommand(config.hotkeys[idx].command);
}

bool PlayerApp::tryDispatchLocalHotKey(MSG const& msg)
{
  if (!msg.hwnd)
    return false;

  // Do not hijack keys while user is typing in native dialogs, hotkey controls, edit boxes, or comboboxes.
  wchar_t cls[64]{};
  GetClassNameW(msg.hwnd, cls, static_cast<int>(std::size(cls)));
  bool const is_hotkey_ctrl = (_wcsicmp(cls, HOTKEY_CLASSW) == 0);
  if (is_hotkey_ctrl)
    return false;

  HWND const root = GetAncestor(msg.hwnd, GA_ROOT);
  bool const is_player_surface =
      (root == player_win.hwnd()) || (root == mini_win.hwnd()) ||
      (root == playlist_win.hwnd()) || (root == eq_win.hwnd()) ||
      (root == lyric_win.hwnd()) || (root == fullscreen_win.hwnd()) ||
      (lyric_editor.hwnd() && root == lyric_editor.hwnd()) ||
      (desktop_lyrics_win.controlHwnd() && root == desktop_lyrics_win.controlHwnd()) ||
      (desktop_lyrics_win.barHwnd() && root == desktop_lyrics_win.barHwnd());
  if (!is_player_surface)
    return false;

  bool const is_text_input =
      (_wcsicmp(cls, L"Edit") == 0) ||
      (_wcsicmp(cls, L"RICHEDIT50W") == 0) ||
      (_wcsicmp(cls, L"RichEdit20W") == 0);

  UINT const vk = static_cast<UINT>(msg.wParam);
  bool const extended = (msg.lParam & (1L << 24)) != 0;
  std::uint8_t const cur_mod = currentHotKeyModifiers(extended);
  std::uint8_t const cur_mod_no_ext = static_cast<std::uint8_t>(cur_mod & ~HOTKEYF_EXT);

  for (auto const& b : config.hotkeys)
  {
    if (b.local.empty() || b.local.vk != vk)
      continue;
    std::uint8_t const bind_mod_no_ext = static_cast<std::uint8_t>(b.local.modifiers & ~HOTKEYF_EXT);
    if (bind_mod_no_ext != cur_mod_no_ext)
      continue;

    // Inside RichEdit/Edit (e.g. lyric editor), allow lyric tag commands, F1..F12 keys, and Alt-chords
    // without hijacking regular typing or standard Ctrl+C/V/X/Z/Y/A/F/H/S editing shortcuts.
    if (is_text_input)
    {
      bool const is_editor_tag_cmd =
          (b.command == hotkey_cmd::kLyricEditorInsertTag) ||
          (b.command == hotkey_cmd::kLyricEditorReplaceTag) ||
          (b.command == hotkey_cmd::kLyricEditorDeleteTag);
      bool const is_fn_key = (vk >= VK_F1 && vk <= VK_F12);
      bool const has_alt = (cur_mod_no_ext & HOTKEYF_ALT) != 0;
      if (!is_editor_tag_cmd && !is_fn_key && !has_alt)
        return false;
    }
    return executeHotKeyCommand(b.command);
  }
  return false;
}

bool PlayerApp::executeHotKeyCommand(int command)
{
  HWND const owner = (fullscreen_mode != tt::visual::FullscreenMode::None && fullscreen_win.hwnd())
      ? fullscreen_win.hwnd()
      : (config.mini_mode ? mini_win.hwnd() : player_win.hwnd());
  switch (command)
  {
    case hotkey_cmd::kOptions:
      openOptionsDialog(owner, 1);
      return true;
    case hotkey_cmd::kShowLyrics:
      config.show_lyrics = !config.show_lyrics;
      applyWindowLyricsState();
      return true;
    case hotkey_cmd::kShowEqualizer:
      config.show_equalizer = !config.show_equalizer;
      eq_win.setVisible(!config.mini_mode && config.show_equalizer);
      return true;
    case hotkey_cmd::kShowPlaylist:
      config.show_playlist = !config.show_playlist;
      playlist_win.setVisible(!config.mini_mode && config.show_playlist);
      return true;
    case hotkey_cmd::kPlayPause:
      playPauseToggle();
      return true;
    case hotkey_cmd::kStop:
      stopPlayback();
      return true;
    case hotkey_cmd::kSeekBack:
    {
      auto const s = audio.snapshot();
      if (s.state == tt::audio::AudioState::Playing || s.state == tt::audio::AudioState::Paused)
        audio.seek(s.audible_us > 5000000LL ? (s.audible_us - 5000000LL) : 0LL);
      return true;
    }
    case hotkey_cmd::kSeekForward:
    {
      auto const s = audio.snapshot();
      if (s.state == tt::audio::AudioState::Playing || s.state == tt::audio::AudioState::Paused)
      {
        std::int64_t const target = s.audible_us + 5000000LL;
        audio.seek(current_duration_us > 0 ? std::min(target, current_duration_us) : target);
      }
      return true;
    }
    case hotkey_cmd::kPrevTrack:
      playPrev();
      return true;
    case hotkey_cmd::kNextTrack:
      playNext(false);
      return true;
    case hotkey_cmd::kVolumeUp:
      config.volume = std::clamp(config.volume + 0.05f, 0.0f, 1.0f);
      audio.setVolume(config.volume);
      updateLiveState();
      return true;
    case hotkey_cmd::kVolumeDown:
      config.volume = std::clamp(config.volume - 0.05f, 0.0f, 1.0f);
      audio.setVolume(config.volume);
      updateLiveState();
      return true;
    case hotkey_cmd::kMute:
      config.muted = !config.muted;
      audio.setMute(config.muted);
      updateLiveState();
      return true;
    case hotkey_cmd::kFileProperties:
      if (auto* pl = playlists.activePlaylist())
      {
        int idx = !pl->selected_indices.empty() ? pl->selected_indices.front() : pl->playing_index;
        if (idx >= 0 && idx < static_cast<int>(pl->tracks.size()))
        {
          if (showFilePropertiesDialog(instance, owner, *pl, idx, config.font_family, &config.mp3_read_priority))
          {
            tt::audio::setMp3TagReadPriority(config.mp3_read_priority);
            playlist_view.invalidateLayoutCache();
            playlist_win.redraw();
          }
        }
      }
      return true;
    case hotkey_cmd::kOpenFiles:
      openFilesDialog(true);
      return true;
    case hotkey_cmd::kCloseFile:
      stopPlayback();
      return true;
    case hotkey_cmd::kToggleEq:
      config.eq.enabled = !config.eq.enabled;
      audio.setEq(config.eq);
      updateEqSlidersFromConfig();
      return true;
    case hotkey_cmd::kPlaylistAddFiles:
      openFilesDialog(false);
      return true;
    case hotkey_cmd::kPlaylistAddFolder:
      openFolderDialog();
      return true;
    case hotkey_cmd::kCyclePlayMode:
    {
      int const cur_m = static_cast<int>(playlists.playMode());
      int const next_m = (cur_m + 1) % 5;
      setPlayMode(static_cast<tt::playlist::PlayMode>(next_m));
      return true;
    }
    case hotkey_cmd::kMiniMode:
      handleControlCommand(tt::core::CommandId::ToggleMiniMode, L"mini", 1.0f, false, config.mini_mode ? &mini_win : &player_win);
      return true;
    case hotkey_cmd::kMinimizeOrRestore:
    {
      SkinHost* main_w = config.mini_mode ? &mini_win : &player_win;
      if (main_w->hwnd() && IsWindowVisible(main_w->hwnd()) && !IsIconic(main_w->hwnd()))
      {
        if (config.minimize_to_tray)
        {
          for (SkinHost* h : all_windows)
          {
            if (h->hwnd() && IsWindowVisible(h->hwnd()))
              ShowWindow(h->hwnd(), SW_HIDE);
          }
        }
        else
        {
          ShowWindow(main_w->hwnd(), SW_MINIMIZE);
        }
      }
      else
      {
        if (main_w->hwnd())
        {
          ShowWindow(main_w->hwnd(), SW_RESTORE);
          SetForegroundWindow(main_w->hwnd());
        }
        if (!config.mini_mode)
        {
          if (config.show_playlist) playlist_win.setVisible(true);
          if (config.show_equalizer) eq_win.setVisible(true);
          applyWindowLyricsState();
          raiseVisibleSiblings();
        }
      }
      return true;
    }
    case hotkey_cmd::kAlwaysOnTop:
      config.always_on_top = !config.always_on_top;
      applyTopmostForCurrentMode();
      return true;
    case hotkey_cmd::kLyricTransparent:
      config.lyric_transparent = !config.lyric_transparent;
      applyWindowLyricsState();
      return true;
    case hotkey_cmd::kPlaylistFind:
      showPlaylistFindDialog(
          instance, owner, false, playlist_find_query,
          [this](PlaylistFindQuery const& q, bool select_all) { return executePlaylistFind(q, select_all); },
          config.font_family, tt::win::resolveDarkMode(config.ui_theme));
      return true;
    case hotkey_cmd::kPlaylistFindNext:
      if (playlist_find_query.hasAnyTerm())
        executePlaylistFind(playlist_find_query, playlist_find_query.quick);
      return true;
    case hotkey_cmd::kPlaylistQuickLocate:
      showPlaylistFindDialog(
          instance, owner, true, playlist_find_query,
          [this](PlaylistFindQuery const& q, bool select_all) { return executePlaylistFind(q, select_all); },
          config.font_family, tt::win::resolveDarkMode(config.ui_theme));
      return true;
    case hotkey_cmd::kLyricEdit:
      enterLyricEditor();
      return true;
    case hotkey_cmd::kLyricEditorInsertTag:
      if (lyric_editor.isOpen())
      {
        lyric_editor.insertLineTag();
        return true;
      }
      return false;
    case hotkey_cmd::kLyricEditorReplaceTag:
      if (lyric_editor.isOpen())
      {
        lyric_editor.replaceLineTag();
        return true;
      }
      return false;
    case hotkey_cmd::kLyricEditorDeleteTag:
      if (lyric_editor.isOpen())
      {
        lyric_editor.deleteLineTag();
        return true;
      }
      return false;
    case hotkey_cmd::kLyricReload:
      reloadCurrentLyrics();
      return true;
    case hotkey_cmd::kLyricAdjustCurEarlier:
      adjustLyricsTiming(LyricAdjustScope::CurrentLine, -500000LL);
      return true;
    case hotkey_cmd::kLyricAdjustCurLater:
      adjustLyricsTiming(LyricAdjustScope::CurrentLine, 500000LL);
      return true;
    case hotkey_cmd::kLyricAdjustAfterEarlier:
      adjustLyricsTiming(LyricAdjustScope::CurrentAndAfter, -500000LL);
      return true;
    case hotkey_cmd::kLyricAdjustAfterLater:
      adjustLyricsTiming(LyricAdjustScope::CurrentAndAfter, 500000LL);
      return true;
    case hotkey_cmd::kLyricAdjustAllEarlier:
      adjustLyricsTiming(LyricAdjustScope::AllLines, -500000LL);
      return true;
    case hotkey_cmd::kLyricAdjustAllLater:
      adjustLyricsTiming(LyricAdjustScope::AllLines, 500000LL);
      return true;
    case hotkey_cmd::kLyricAdjustAllDialog:
      promptAdjustAllLyrics(owner);
      return true;
    case hotkey_cmd::kLyricCopy:
      if (!current_lyrics.empty())
      {
        std::wstring plain;
        for (auto const& ln : current_lyrics.lines)
        {
          plain += ln.text;
          plain += L"\r\n";
        }
        if (OpenClipboard(owner))
        {
          EmptyClipboard();
          size_t const bytes = (plain.size() + 1) * sizeof(wchar_t);
          if (HGLOBAL hmem = GlobalAlloc(GMEM_MOVEABLE, bytes))
          {
            if (void* dst = GlobalLock(hmem))
            {
              std::memcpy(dst, plain.c_str(), bytes);
              GlobalUnlock(hmem);
              SetClipboardData(CF_UNICODETEXT, hmem);
            }
          }
          CloseClipboard();
        }
      }
      return true;
    case hotkey_cmd::kToggleDesktopLyrics:
      config.desklrc_mode = !config.desklrc_mode;
      applyDesktopLyricsConfig();
      applyWindowLyricsState();
      return true;
    case hotkey_cmd::kToggleDesktopLyricLock:
      if (config.desklrc_mode)
      {
        config.desklrc_locked = !config.desklrc_locked;
        applyDesktopLyricsConfig();
      }
      return true;
    case hotkey_cmd::kToggleFullscreen:
      if (fullscreen_mode != tt::visual::FullscreenMode::None && fullscreen_win.isVisible())
        exitFullscreen();
      else if (audio.snapshot().state == tt::audio::AudioState::Playing)
        enterFullscreen(tt::visual::FullscreenMode::Combined);
      return true;
    case hotkey_cmd::kExit:
      PostQuitMessage(0);
      return true;
    default:
      return false;
  }
}

void PlayerApp::enterFullscreen(tt::visual::FullscreenMode mode)
{
  if (mode == tt::visual::FullscreenMode::None)
  {
    exitFullscreen();
    return;
  }

  // If currently Off, fall back to Spectrum when entering visual fullscreen
  if ((mode == tt::visual::FullscreenMode::VisualOnly || mode == tt::visual::FullscreenMode::Combined) &&
      visual_mode == tt::visual::VisualMode::Off)
  {
    visual_mode = tt::visual::VisualMode::Spectrum;
    config.visual_mode = visual_mode;
  }

  bool const already_fs = (fullscreen_mode != tt::visual::FullscreenMode::None && fullscreen_win.isVisible());
  fullscreen_mode = mode;

  bool const windowed = (config.fs_display_mode == 1);
  bool const want_desktop_trans = (fullscreen_mode == tt::visual::FullscreenMode::LyricsOnly) && config.fs_lyric_transparent;
  if (!already_fs)
  {
    HWND ref_hw = config.mini_mode ? mini_win.hwnd() : player_win.hwnd();
    HMONITOR mon = MonitorFromWindow(ref_hw, MONITOR_DEFAULTTONEAREST);

    if (!fullscreen_win.create(instance, &gfx, this))
    {
      fullscreen_mode = tt::visual::FullscreenMode::None;
      return;
    }
    if (!fullscreen_win.show(mon, windowed, tt::win::resolveDarkMode(config.ui_theme), want_desktop_trans))
    {
      fullscreen_mode = tt::visual::FullscreenMode::None;
      return;
    }
  }
  else
  {
    fullscreen_win.setDesktopTransparent(want_desktop_trans);
  }

  syncFullscreenPanels(!windowed && !want_desktop_trans);
  renderFullscreen();
}

void PlayerApp::exitFullscreen()
{
  if (fullscreen_mode == tt::visual::FullscreenMode::None)
    return;

  fullscreen_mode = tt::visual::FullscreenMode::None;
  fullscreen_win.hide();
  syncFullscreenPanels(false, true);
}

void PlayerApp::onFullscreenLyricSeek(std::int64_t target_pos_us)
{
  if (current_lyrics.empty())
    return;
  if (target_pos_us < 0)
    target_pos_us = 0;
  audio.seek(static_cast<tt::audio::TimeUs>(target_pos_us));
  updateLiveState();
}

void PlayerApp::renderFullscreen()
{
  if (fullscreen_mode == tt::visual::FullscreenMode::None || !fullscreen_win.isVisible())
    return;

  bool const want_desktop_trans = (fullscreen_mode == tt::visual::FullscreenMode::LyricsOnly) && config.fs_lyric_transparent;
  fullscreen_win.setDesktopTransparent(want_desktop_trans);

  RECT rc{};
  GetClientRect(fullscreen_win.hwnd(), &rc);
  float const w = static_cast<float>(std::max<LONG>(1, rc.right - rc.left));
  float const h = static_cast<float>(std::max<LONG>(1, rc.bottom - rc.top));

  tt::visual::FullscreenLayout const layout = tt::visual::computeFullscreenLayout(
      fullscreen_mode,
      visual_mode,
      config.fs_unified,
      config.fs_pos_relation,
      config.fs_lyric_percent,
      w,
      h);

  // Fullscreen lyric rendering
  FullscreenLyricOptions fs_lrc;
  fs_lrc.lyrics = &current_lyrics;
  fs_lrc.pos_us = audio.snapshot().audible_us;
  fs_lrc.advance_us = current_lyric_advance_us;
  if (auto const* pl = playlists.playingPlaylist();
      pl && pl->playing_index >= 0 && pl->playing_index < static_cast<int>(pl->tracks.size()))
  {
    tt::playlist::TitleFormatOptions fmt_opts;
    fmt_opts.show_number = false;
    fmt_opts.use_tag_format = config.tag_format;
    fmt_opts.tag_format = config.tag_title_format;
    fmt_opts.default_format = config.default_title_format;
    fs_lrc.fallback_text = tt::playlist::formatPlaylistTitle(
        pl->tracks[static_cast<size_t>(pl->playing_index)], fmt_opts, pl->playing_index);
  }
  else
  {
    fs_lrc.fallback_text = current_taskbar_title;
  }
  fs_lrc.font_family = config.fs_lyric_font_family.empty() ? config.font_family : config.fs_lyric_font_family;
  fs_lrc.font_size = config.fs_lyric_font_size;
  fs_lrc.align = config.fs_lyric_align;
  fs_lrc.fade_mode = config.fs_lyric_fade_mode;
  fs_lrc.line_space = config.fs_lyric_line_space;
  fs_lrc.fade_current = config.fs_lyric_fade_current;
  fs_lrc.karaoke = config.fs_lyric_karaoke;
  fs_lrc.transparent = config.fs_lyric_transparent;
  fs_lrc.auto_font = config.fs_lyric_auto_font;
  fs_lrc.color_text = config.fs_lyric_color_text;
  fs_lrc.color_hilight = config.fs_lyric_color_hilight;
  fs_lrc.color_bg = config.fs_lyric_color_bg;

  fullscreen_win.render(
      layout,
      visual_mode,
      current_skin.visual_colors,
      spectrum_analyzer.bins(),
      spectrum_analyzer.peaks(),
      config.spectrum_peak_hold,
      waveform_samples,
      last_visual_dt_sec,
      last_is_playing,
      last_is_paused,
      config.scope_line_width,
      config.fs_render_scale_percent,
      tt::visual::dreamLogicalPixelsFor(config.dream_logical_preset),
      fs_lrc);
}

void PlayerApp::showFullscreenContextMenu(POINT screen_pt)
{
  HWND owner = fullscreen_win.hwnd();
  if (!owner)
    return;

  int const dpi = tt::win::windowDpi(owner);
  int const icon_px = std::max(16, MulDiv(16, dpi, 96));

  HMENU root = CreatePopupMenu();
  auto addItem = [&](HMENU m, UINT id, wchar_t const* text, UINT svg_id, bool checked = false, bool enabled = true) {
    UINT flags = MF_STRING | (checked ? MF_CHECKED : 0) | (enabled ? MF_ENABLED : MF_GRAYED);
    AppendMenuW(m, flags, id, text);
    if (svg_id != 0)
      menu_icons.setMenuItemIcon(m, id, instance, gfx, svg_id, icon_px);
  };
  auto addPopup = [&](HMENU parent, HMENU sub, wchar_t const* text, UINT svg_id) {
    int const pos = GetMenuItemCount(parent);
    AppendMenuW(parent, MF_POPUP, reinterpret_cast<UINT_PTR>(sub), text);
    if (svg_id != 0 && pos >= 0)
      menu_icons.setMenuItemIcon(parent, static_cast<UINT>(pos), instance, gfx, svg_id, icon_px, true);
  };

  addItem(root, detail::CmdVisualStarfield, L"梦幻星空(&G)", TT_IDR_SVG_STARFIELD, visual_mode == tt::visual::VisualMode::Starfield);
  addItem(root, detail::CmdVisualSpectrum, L"频谱分析(&S)", TT_IDR_SVG_VISUAL, visual_mode == tt::visual::VisualMode::Spectrum);
  addItem(root, detail::CmdVisualOscilloscope, L"示波显示(&O)", TT_IDR_SVG_OSCILLOSCOPE, visual_mode == tt::visual::VisualMode::Oscilloscope);
  addItem(root, detail::CmdVisualAlbumCover, L"专辑封面(&T)", TT_IDR_SVG_ALBUM_COVER, visual_mode == tt::visual::VisualMode::AlbumCover);
  AppendMenuW(root, MF_SEPARATOR, 0, nullptr);

  HMENU fs_menu = CreatePopupMenu();
  addItem(fs_menu, detail::CmdFullscreenLyrics, L"歌词全屏", 0, fullscreen_mode == tt::visual::FullscreenMode::LyricsOnly);
  addItem(fs_menu, detail::CmdFullscreenVisual, L"视觉全屏", 0, fullscreen_mode == tt::visual::FullscreenMode::VisualOnly);
  AppendMenuW(fs_menu, MF_SEPARATOR, 0, nullptr);
  addItem(fs_menu, detail::CmdFullscreenCombined, L"歌词视觉同屏", 0, fullscreen_mode == tt::visual::FullscreenMode::Combined);
  addPopup(root, fs_menu, L"全屏显示", TT_IDR_SVG_FULLSCREEN);
  addItem(root, detail::CmdFsToggleDisplayMode,
          config.fs_display_mode == 1 ? L"切换全屏模式" : L"返回窗口模式", 0);

  AppendMenuW(root, MF_SEPARATOR, 0, nullptr);
  addItem(root, detail::CmdFsLyricFadeCurrent, L"淡入淡出", 0, config.fs_lyric_fade_current);
  addItem(root, detail::CmdFsLyricKaraoke, L"卡拉OK模式", 0, config.fs_lyric_karaoke);
  addItem(root, detail::CmdFsLyricTransparent, L"背景透明穿透", 0, config.fs_lyric_transparent);
  addItem(root, detail::CmdFsLyricAutoFont, L"自动字体大小", 0, config.fs_lyric_auto_font);

  AppendMenuW(root, MF_SEPARATOR, 0, nullptr);
  addItem(root, detail::CmdFullscreenOptions, L"选项(&P)...", TT_IDR_SVG_OPTIONS);
  addItem(root, detail::CmdFullscreenExit, L"退出全屏(&X)", 0);

  SetForegroundWindow(owner);
  UINT const picked = static_cast<UINT>(TrackPopupMenuEx(
      root, TPM_RETURNCMD | TPM_RIGHTBUTTON,
      screen_pt.x, screen_pt.y, owner, nullptr));
  DestroyMenu(root);

  switch (picked)
  {
    case detail::CmdVisualStarfield:
      visual_mode = tt::visual::VisualMode::Starfield;
      config.visual_mode = visual_mode;
      updateLiveState();
      break;
    case detail::CmdVisualSpectrum:
      visual_mode = tt::visual::VisualMode::Spectrum;
      config.visual_mode = visual_mode;
      updateLiveState();
      break;
    case detail::CmdVisualOscilloscope:
      visual_mode = tt::visual::VisualMode::Oscilloscope;
      config.visual_mode = visual_mode;
      updateLiveState();
      break;
    case detail::CmdVisualAlbumCover:
      visual_mode = tt::visual::VisualMode::AlbumCover;
      config.visual_mode = visual_mode;
      updateLiveState();
      break;
    case detail::CmdFullscreenLyrics:
      enterFullscreen(tt::visual::FullscreenMode::LyricsOnly);
      break;
    case detail::CmdFullscreenVisual:
      enterFullscreen(tt::visual::FullscreenMode::VisualOnly);
      break;
    case detail::CmdFullscreenCombined:
      enterFullscreen(tt::visual::FullscreenMode::Combined);
      break;
    case detail::CmdFsLyricFadeCurrent:
    case detail::CmdFsLyricKaraoke:
    case detail::CmdFsLyricTransparent:
    case detail::CmdFsLyricAutoFont:
    case detail::CmdFsToggleDisplayMode:
      toggleFullscreenLyricOption(picked);
      break;
    case detail::CmdFullscreenOptions:
      openOptionsDialog(owner, 10);
      break;
    case detail::CmdFullscreenExit:
      exitFullscreen();
      break;
    default:
      break;
  }
}

void PlayerApp::startProbeWorker()
{
  if (probe_thread.joinable())
    return;
  probe_stop = false;
  probe_thread = std::thread([this]() {
    while (true)
    {
      ProbeTask task;
      {
        std::unique_lock<std::mutex> lk(probe_mutex);
        probe_cv.wait(lk, [this]() { return probe_stop || !probe_queue.empty(); });
        if (probe_stop)
          break;
        task = std::move(probe_queue.front());
        probe_queue.pop_front();
      }

      ProbeResult res;
      res.playlist_id = task.playlist_id;
      res.track_id = task.track_id;
      res.file_mtime = tt::playlist::queryFileMtime(task.file);
      res.ok = tt::audio::readTrackMetadata(task.file, res.meta, false);

      {
        std::lock_guard<std::mutex> lk(probe_mutex);
        probe_results.push_back(std::move(res));
      }
      if (player_win.hwnd())
        PostMessageW(player_win.hwnd(), kMsgTrackProbed, 0, 0);
    }
  });
}

void PlayerApp::stopProbeWorker()
{
  {
    std::lock_guard<std::mutex> lk(probe_mutex);
    probe_stop = true;
    probe_queue.clear();
  }
  probe_cv.notify_all();
  if (probe_thread.joinable())
    probe_thread.join();
}

void PlayerApp::queueVisibleTrackProbes()
{
  if (config.read_info_mode == 2 || !playlist_win.isVisible())
    return;

  auto const* pl = playlists.activePlaylist();
  if (!pl || pl->tracks.empty())
    return;

  auto const [first, last] = playlist_view.visibleTrackRange();
  if (last < first || first < 0)
    return;

  int const hi = std::min(last, static_cast<int>(pl->tracks.size()) - 1);
  bool pushed = false;
  {
    std::lock_guard<std::mutex> lk(probe_mutex);
    for (int i = first; i <= hi; ++i)
    {
      auto const& item = pl->tracks[static_cast<size_t>(i)];
      if ((item.info_loaded && item.file_mtime > 0) || !item.available)
        continue;
      if (probe_inflight_ids.find(item.id) != probe_inflight_ids.end())
        continue;
      probe_inflight_ids.insert(item.id);
      probe_queue.push_back({pl->id, item.id, item.file});
      pushed = true;
    }
  }
  if (pushed)
    probe_cv.notify_one();
}

void PlayerApp::applyProbedResults()
{
  std::deque<ProbeResult> batch;
  {
    std::lock_guard<std::mutex> lk(probe_mutex);
    batch.swap(probe_results);
  }
  if (batch.empty())
    return;

  bool changed = false;
  for (auto& res : batch)
  {
    if (auto* pl = playlists.findPlaylist(res.playlist_id))
    {
      for (auto& item : pl->tracks)
      {
        if (item.id != res.track_id)
          continue;
        if (res.file_mtime > 0)
          item.file_mtime = res.file_mtime;
        if (res.ok)
        {
          item.title = std::move(res.meta.title);
          item.artist = std::move(res.meta.artist);
          item.album = std::move(res.meta.album);
          item.genre = std::move(res.meta.genre);
          item.comment = std::move(res.meta.comment);
          item.year = static_cast<int>(res.meta.year);
          item.track_number = static_cast<int>(res.meta.track_number);
          item.duration_us = res.meta.duration_us;
          item.sample_rate = res.meta.sample_rate;
          item.channels = res.meta.channels;
          item.bitrate_kbps = res.meta.bitrate_kbps;
          item.extra_tags = std::move(res.meta.extra_tags);
        }
        item.info_loaded = true;
        changed = true;
        break;
      }
    }
  }

  if (changed)
  {
    playlist_view.invalidateLayoutCache();
    playlist_win.redraw();
  }
}

} // namespace tt::app
