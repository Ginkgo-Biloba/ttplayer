#include "app/hotkeys.hpp"

#include <commctrl.h>

#include <array>
#include <cstdio>

namespace tt::app {

namespace detail {

std::wstring virtualKeyName(UINT vk, bool extended)
{
  UINT const scan = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
  LONG key_data = static_cast<LONG>(scan << 16);
  if (extended)
    key_data |= (1L << 24);
  std::array<wchar_t, 128> buf{};
  if (GetKeyNameTextW(key_data, buf.data(), static_cast<int>(buf.size())) > 0)
    return buf.data();
  return std::to_wstring(vk);
}

LRESULT CALLBACK hotKeyControlSubclassProc(
    HWND hwnd,
    UINT msg,
    WPARAM wparam,
    LPARAM lparam,
    UINT_PTR subclass_id,
    DWORD_PTR)
{
  if (msg == WM_NCDESTROY)
  {
    RemoveWindowSubclass(hwnd, hotKeyControlSubclassProc, subclass_id);
    return DefSubclassProc(hwnd, msg, wparam, lparam);
  }
  if (msg == WM_GETDLGCODE && lparam)
  {
    auto const* key = reinterpret_cast<MSG const*>(lparam);
    if ((key->message == WM_KEYDOWN || key->message == WM_SYSKEYDOWN) &&
        (key->wParam == VK_BACK || key->wParam == VK_DELETE))
    {
      return DefSubclassProc(hwnd, msg, wparam, lparam) | DLGC_WANTMESSAGE;
    }
  }
  if (msg == WM_KEYDOWN && wparam == VK_BACK)
  {
    bool const has_mod = (GetKeyState(VK_CONTROL) < 0) || (GetKeyState(VK_SHIFT) < 0) || (GetKeyState(VK_MENU) < 0);
    if (!has_mod)
    {
      SendMessageW(hwnd, HKM_SETHOTKEY, 0, 0);
      return 0;
    }
  }
  return DefSubclassProc(hwnd, msg, wparam, lparam);
}

} // namespace detail

std::vector<HotKeyBinding> defaultHotKeyBindings()
{
  // Aligned with Sonic853_TTPlayer kDefaultHotKeyMap (HOTKEYF_SHIFT=1, CTRL=2, ALT=4, EXT=8).
  return {
      {hotkey_cmd::kOptions, {VK_F1, 0}, {0, 0}},
      {hotkey_cmd::kShowLyrics, {VK_F2, 0}, {0, 0}},
      {hotkey_cmd::kShowEqualizer, {VK_F3, 0}, {0, 0}},
      {hotkey_cmd::kShowPlaylist, {VK_F4, 0}, {0, 0}},
      {hotkey_cmd::kPlayPause, {VK_F5, 0}, {VK_F5, HOTKEYF_CONTROL | HOTKEYF_ALT}},
      {hotkey_cmd::kStop, {VK_F6, 0}, {VK_F6, HOTKEYF_CONTROL | HOTKEYF_ALT}},
      {hotkey_cmd::kSeekBack, {VK_F7, 0}, {VK_F7, HOTKEYF_CONTROL | HOTKEYF_ALT}},
      {hotkey_cmd::kSeekForward, {VK_F8, 0}, {VK_F8, HOTKEYF_CONTROL | HOTKEYF_ALT}},
      {hotkey_cmd::kPrevTrack, {VK_LEFT, HOTKEYF_CONTROL | HOTKEYF_EXT}, {VK_LEFT, HOTKEYF_CONTROL | HOTKEYF_ALT | HOTKEYF_EXT}},
      {hotkey_cmd::kNextTrack, {VK_RIGHT, HOTKEYF_CONTROL | HOTKEYF_EXT}, {VK_RIGHT, HOTKEYF_CONTROL | HOTKEYF_ALT | HOTKEYF_EXT}},
      {hotkey_cmd::kVolumeUp, {VK_UP, HOTKEYF_CONTROL | HOTKEYF_EXT}, {VK_UP, HOTKEYF_CONTROL | HOTKEYF_ALT | HOTKEYF_EXT}},
      {hotkey_cmd::kVolumeDown, {VK_DOWN, HOTKEYF_CONTROL | HOTKEYF_EXT}, {VK_DOWN, HOTKEYF_CONTROL | HOTKEYF_ALT | HOTKEYF_EXT}},
      {hotkey_cmd::kMute, {'S', HOTKEYF_CONTROL}, {'S', HOTKEYF_CONTROL | HOTKEYF_ALT}},
      {hotkey_cmd::kFileProperties, {'I', HOTKEYF_CONTROL}, {0, 0}},
      {hotkey_cmd::kOpenFiles, {'O', HOTKEYF_CONTROL}, {0, 0}},
      {hotkey_cmd::kCloseFile, {'C', HOTKEYF_ALT}, {0, 0}},
      {hotkey_cmd::kToggleEq, {'E', HOTKEYF_CONTROL}, {0, 0}},
      {hotkey_cmd::kPlaylistAddFiles, {'F', HOTKEYF_CONTROL}, {0, 0}},
      {hotkey_cmd::kPlaylistAddFolder, {'P', HOTKEYF_CONTROL}, {0, 0}},
      {hotkey_cmd::kCyclePlayMode, {0, 0}, {0, 0}},
      {hotkey_cmd::kMiniMode, {'M', HOTKEYF_CONTROL}, {'M', HOTKEYF_CONTROL | HOTKEYF_ALT}},
      {hotkey_cmd::kMinimizeOrRestore, {'W', HOTKEYF_ALT}, {'W', HOTKEYF_CONTROL | HOTKEYF_ALT}},
      {hotkey_cmd::kAlwaysOnTop, {'T', HOTKEYF_ALT}, {'T', HOTKEYF_CONTROL | HOTKEYF_ALT}},
      {hotkey_cmd::kLyricTransparent, {'B', HOTKEYF_ALT}, {'B', HOTKEYF_CONTROL | HOTKEYF_ALT}},
      {hotkey_cmd::kPlaylistFind, {0, 0}, {0, 0}},
      {hotkey_cmd::kPlaylistFindNext, {0, 0}, {0, 0}},
      {hotkey_cmd::kPlaylistQuickLocate, {'J', HOTKEYF_CONTROL}, {0, 0}},
      {hotkey_cmd::kLyricEdit, {0, 0}, {0, 0}},
      {hotkey_cmd::kLyricReload, {0, 0}, {0, 0}},
      {hotkey_cmd::kLyricAdjustCurEarlier, {0, 0}, {0, 0}},
      {hotkey_cmd::kLyricAdjustCurLater, {0, 0}, {0, 0}},
      {hotkey_cmd::kLyricAdjustAfterEarlier, {0, 0}, {0, 0}},
      {hotkey_cmd::kLyricAdjustAfterLater, {0, 0}, {0, 0}},
      {hotkey_cmd::kLyricAdjustAllEarlier, {0, 0}, {0, 0}},
      {hotkey_cmd::kLyricAdjustAllLater, {0, 0}, {0, 0}},
      {hotkey_cmd::kLyricAdjustAllDialog, {0, 0}, {0, 0}},
      {hotkey_cmd::kLyricCopy, {0, 0}, {0, 0}},
      {hotkey_cmd::kToggleDesktopLyrics, {'T', HOTKEYF_CONTROL}, {0, 0}},
      {hotkey_cmd::kToggleDesktopLyricLock, {'E', HOTKEYF_ALT}, {'E', HOTKEYF_CONTROL | HOTKEYF_ALT}},
      {hotkey_cmd::kLyricEditorInsertTag, {VK_F9, 0}, {0, 0}},
      {hotkey_cmd::kLyricEditorReplaceTag, {VK_F10, 0}, {0, 0}},
      {hotkey_cmd::kLyricEditorDeleteTag, {VK_DELETE, HOTKEYF_CONTROL | HOTKEYF_EXT}, {0, 0}},
      {hotkey_cmd::kToggleFullscreen, {'F', HOTKEYF_ALT}, {'F', HOTKEYF_CONTROL | HOTKEYF_ALT}},
      {hotkey_cmd::kExit, {'X', HOTKEYF_ALT}, {0, 0}},
  };
}

wchar_t const* hotKeyCommandLabel(int command)
{
  switch (command)
  {
    case hotkey_cmd::kOptions: return L"千千选项";
    case hotkey_cmd::kShowLyrics: return L"显示/隐藏歌词秀";
    case hotkey_cmd::kShowEqualizer: return L"显示/隐藏均衡器";
    case hotkey_cmd::kShowPlaylist: return L"显示/隐藏播放列表";
    case hotkey_cmd::kPlayPause: return L"播放/暂停";
    case hotkey_cmd::kStop: return L"停止";
    case hotkey_cmd::kSeekBack: return L"快退5秒";
    case hotkey_cmd::kSeekForward: return L"快进5秒";
    case hotkey_cmd::kPrevTrack: return L"上一首";
    case hotkey_cmd::kNextTrack: return L"下一首";
    case hotkey_cmd::kVolumeUp: return L"增大音量";
    case hotkey_cmd::kVolumeDown: return L"减小音量";
    case hotkey_cmd::kMute: return L"静音";
    case hotkey_cmd::kFileProperties: return L"文件属性";
    case hotkey_cmd::kOpenFiles: return L"打开文件";
    case hotkey_cmd::kCloseFile: return L"关闭文件";
    case hotkey_cmd::kToggleEq: return L"启用均衡器";
    case hotkey_cmd::kPlaylistAddFiles: return L"添加文件到列表";
    case hotkey_cmd::kPlaylistAddFolder: return L"添加文件夹到列表";
    case hotkey_cmd::kCyclePlayMode: return L"切换播放模式";
    case hotkey_cmd::kMiniMode: return L"迷你模式";
    case hotkey_cmd::kMinimizeOrRestore: return L"最小化/还原";
    case hotkey_cmd::kAlwaysOnTop: return L"总在最前";
    case hotkey_cmd::kLyricTransparent: return L"窗口歌词透明";
    case hotkey_cmd::kPlaylistFind: return L"查找歌曲";
    case hotkey_cmd::kPlaylistFindNext: return L"查找下一个";
    case hotkey_cmd::kPlaylistQuickLocate: return L"快速定位文件";
    case hotkey_cmd::kLyricEdit: return L"编辑歌词";
    case hotkey_cmd::kLyricReload: return L"重新载入歌词";
    case hotkey_cmd::kLyricAdjustCurEarlier: return L"本句提前0.5秒";
    case hotkey_cmd::kLyricAdjustCurLater: return L"本句延后0.5秒";
    case hotkey_cmd::kLyricAdjustAfterEarlier: return L"其后提前0.5秒";
    case hotkey_cmd::kLyricAdjustAfterLater: return L"其后延后0.5秒";
    case hotkey_cmd::kLyricAdjustAllEarlier: return L"全部提前0.5秒";
    case hotkey_cmd::kLyricAdjustAllLater: return L"全部延后0.5秒";
    case hotkey_cmd::kLyricAdjustAllDialog: return L"全部调整歌词";
    case hotkey_cmd::kLyricCopy: return L"复制歌词";
    case hotkey_cmd::kToggleDesktopLyrics: return L"显示/隐藏桌面歌词";
    case hotkey_cmd::kToggleDesktopLyricLock: return L"锁定/解锁桌面歌词";
    case hotkey_cmd::kLyricEditorInsertTag: return L"歌词编辑: 插入标签";
    case hotkey_cmd::kLyricEditorReplaceTag: return L"歌词编辑: 替换标签";
    case hotkey_cmd::kLyricEditorDeleteTag: return L"歌词编辑: 删除标签";
    case hotkey_cmd::kToggleFullscreen: return L"全屏/退出全屏";
    case hotkey_cmd::kExit: return L"退出";
    default: return L"未知命令";
  }
}

std::wstring formatHotKeyChord(HotKeyChord const& chord)
{
  if (chord.vk == 0)
    return {};
  std::wstring out;
  if ((chord.modifiers & HOTKEYF_CONTROL) != 0)
    out += L"Ctrl + ";
  if ((chord.modifiers & HOTKEYF_SHIFT) != 0)
    out += L"Shift + ";
  if ((chord.modifiers & HOTKEYF_ALT) != 0)
    out += L"Alt + ";
  bool const ext = (chord.modifiers & HOTKEYF_EXT) != 0 ||
                   chord.vk == VK_LEFT || chord.vk == VK_RIGHT ||
                   chord.vk == VK_UP || chord.vk == VK_DOWN ||
                   chord.vk == VK_DELETE || chord.vk == VK_INSERT ||
                   chord.vk == VK_HOME || chord.vk == VK_END ||
                   chord.vk == VK_PRIOR || chord.vk == VK_NEXT;
  out += detail::virtualKeyName(chord.vk, ext);
  return out;
}

std::wstring serializeHotKeyBinding(HotKeyBinding const& binding)
{
  wchar_t buf[96]{};
  swprintf_s(
      buf,
      L"%d:a(%u,%u),g(%u,%u)",
      binding.command,
      static_cast<unsigned>(binding.local.vk),
      static_cast<unsigned>(binding.local.modifiers),
      static_cast<unsigned>(binding.global.vk),
      static_cast<unsigned>(binding.global.modifiers));
  return buf;
}

bool parseHotKeyBinding(std::wstring_view text, HotKeyBinding& out)
{
  std::wstring s(text);
  int cmd = 0;
  unsigned a_vk = 0, a_mod = 0, g_vk = 0, g_mod = 0;
  if (swscanf_s(s.c_str(), L"%d:a(%u,%u),g(%u,%u)", &cmd, &a_vk, &a_mod, &g_vk, &g_mod) != 5)
    return false;
  out.command = cmd;
  out.local = {static_cast<std::uint16_t>(a_vk & 0xFFFFU), static_cast<std::uint8_t>(a_mod & 0xFFU)};
  out.global = {static_cast<std::uint16_t>(g_vk & 0xFFFFU), static_cast<std::uint8_t>(g_mod & 0xFFU)};
  return true;
}

UINT hotKeyModifiersToWin32(std::uint8_t modifiers)
{
  UINT out = 0;
  if ((modifiers & HOTKEYF_ALT) != 0) out |= MOD_ALT;
  if ((modifiers & HOTKEYF_CONTROL) != 0) out |= MOD_CONTROL;
  if ((modifiers & HOTKEYF_SHIFT) != 0) out |= MOD_SHIFT;
  return out;
}

std::uint8_t currentHotKeyModifiers(bool extended_key)
{
  std::uint8_t mod = 0;
  if (GetKeyState(VK_SHIFT) < 0) mod |= HOTKEYF_SHIFT;
  if (GetKeyState(VK_CONTROL) < 0) mod |= HOTKEYF_CONTROL;
  if (GetKeyState(VK_MENU) < 0) mod |= HOTKEYF_ALT;
  if (extended_key) mod |= HOTKEYF_EXT;
  return mod;
}

void attachHotKeyControlEnhancement(HWND hk_ctrl)
{
  if (!hk_ctrl)
    return;
  SetWindowSubclass(hk_ctrl, detail::hotKeyControlSubclassProc, 0x484B31, 0);
}

} // namespace tt::app
