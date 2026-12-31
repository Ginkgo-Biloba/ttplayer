#pragma once

#include <windows.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace tt::app {

// Stable Sonic/TTPlayer command IDs for customizable shortcuts & global hotkeys.
namespace hotkey_cmd {
inline constexpr int kOptions = 57664;
inline constexpr int kShowLyrics = 32100;
inline constexpr int kShowEqualizer = 32101;
inline constexpr int kShowPlaylist = 32102;
inline constexpr int kPlayPause = 32000;
inline constexpr int kStop = 32002;
inline constexpr int kSeekBack = 32003;
inline constexpr int kSeekForward = 32004;
inline constexpr int kPrevTrack = 32005;
inline constexpr int kNextTrack = 32006;
inline constexpr int kVolumeUp = 32010;
inline constexpr int kVolumeDown = 32011;
inline constexpr int kMute = 32007;
inline constexpr int kFileProperties = 32103;
inline constexpr int kOpenFiles = 57601;
inline constexpr int kCloseFile = 57602;
inline constexpr int kToggleEq = 32300;
inline constexpr int kPlaylistAddFiles = 32521;
inline constexpr int kPlaylistAddFolder = 32522;
inline constexpr int kCyclePlayMode = 32580;
inline constexpr int kMiniMode = 32212;
inline constexpr int kMinimizeOrRestore = 32213;
inline constexpr int kAlwaysOnTop = 32215;
inline constexpr int kLyricTransparent = 2151;
inline constexpr int kPlaylistFind = 32569;
inline constexpr int kPlaylistFindNext = 32570;
inline constexpr int kPlaylistQuickLocate = 32571;
inline constexpr int kLyricEdit = 32812;
inline constexpr int kLyricReload = 32804;
inline constexpr int kLyricAdjustCurEarlier = 32805;
inline constexpr int kLyricAdjustCurLater = 32806;
inline constexpr int kLyricAdjustAfterEarlier = 32807;
inline constexpr int kLyricAdjustAfterLater = 32808;
inline constexpr int kLyricAdjustAllEarlier = 32809;
inline constexpr int kLyricAdjustAllLater = 32810;
inline constexpr int kLyricAdjustAllDialog = 32811;
inline constexpr int kLyricCopy = 32820;
inline constexpr int kToggleDesktopLyrics = 32836;
inline constexpr int kToggleDesktopLyricLock = 32837;
inline constexpr int kLyricEditorInsertTag = 32840;
inline constexpr int kLyricEditorReplaceTag = 32841;
inline constexpr int kLyricEditorDeleteTag = 32842;
inline constexpr int kToggleFullscreen = 32230;
inline constexpr int kExit = 57665;
} // namespace hotkey_cmd

struct HotKeyChord {
  std::uint16_t vk = 0;       // Virtual key code (0 = unbound)
  std::uint8_t modifiers = 0; // HOTKEYF_SHIFT(1) | HOTKEYF_CONTROL(2) | HOTKEYF_ALT(4) | HOTKEYF_EXT(8)

  bool empty() const { return vk == 0; }
  bool operator==(HotKeyChord const& rhs) const { return vk == rhs.vk && modifiers == rhs.modifiers; }
  bool operator!=(HotKeyChord const& rhs) const { return !(*this == rhs); }
};

struct HotKeyBinding {
  int command = 0;
  HotKeyChord local;
  HotKeyChord global;
};

// Default Sonic/TTPlayer hotkey table.
std::vector<HotKeyBinding> defaultHotKeyBindings();

// Human-readable Chinese label for a hotkey command ID.
wchar_t const* hotKeyCommandLabel(int command);

// Formats a chord using Windows key names (e.g. "Ctrl + Alt + F5"). Returns empty string when unbound.
std::wstring formatHotKeyChord(HotKeyChord const& chord);

// Serializes/parses using Sonic format: "command:a(vk,mod),g(vk,mod)".
std::wstring serializeHotKeyBinding(HotKeyBinding const& binding);
bool parseHotKeyBinding(std::wstring_view text, HotKeyBinding& out);

// Converts HOTKEYF_* bitmask to Win32 RegisterHotKey MOD_* flags.
UINT hotKeyModifiersToWin32(std::uint8_t modifiers);

// Builds HOTKEYF_* modifier mask from current GetKeyState() + extended-key bit.
std::uint8_t currentHotKeyModifiers(bool extended_key);

// Subclasses a HOTKEY_CLASSW control so Backspace/Delete clears the chord cleanly.
void attachHotKeyControlEnhancement(HWND hk_ctrl);

} // namespace tt::app
