#include "app/lyric_menu.hpp"

namespace tt::app {

void populateLyricAdjustMenu(
    HMENU menu,
    bool has_lyrics,
    bool has_current_line,
    UINT base_id)
{
  UINT const cur_flags = MF_STRING | ((has_lyrics && has_current_line) ? 0 : MF_GRAYED);
  UINT const all_flags = MF_STRING | (has_lyrics ? 0 : MF_GRAYED);
  AppendMenuW(menu, cur_flags, base_id + LyricAdjustCurAdv, L"本句提前0.5秒");
  AppendMenuW(menu, cur_flags, base_id + LyricAdjustCurDel, L"本句延后0.5秒");
  AppendMenuW(menu, cur_flags, base_id + LyricAdjustAfterAdv, L"其后提前0.5秒");
  AppendMenuW(menu, cur_flags, base_id + LyricAdjustAfterDel, L"其后延后0.5秒");
  AppendMenuW(menu, all_flags, base_id + LyricAdjustAllAdv, L"全部提前0.5秒");
  AppendMenuW(menu, all_flags, base_id + LyricAdjustAllDel, L"全部延后0.5秒");
  AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(menu, all_flags, base_id + LyricAdjustAllCustom, L"全部调整...");
}

bool dispatchLyricAdjustCommand(
    UINT cmd,
    UINT base_id,
    std::function<void(LyricAdjustScope scope, std::int64_t delta_us)> const& on_adjust,
    std::function<void()> const& on_custom)
{
  if (cmd < base_id || cmd >= base_id + LyricAdjustCmdCount)
    return false;

  switch (cmd - base_id)
  {
    case LyricAdjustCurAdv:
      if (on_adjust) on_adjust(LyricAdjustScope::CurrentLine, -500000LL);
      return true;
    case LyricAdjustCurDel:
      if (on_adjust) on_adjust(LyricAdjustScope::CurrentLine, 500000LL);
      return true;
    case LyricAdjustAfterAdv:
      if (on_adjust) on_adjust(LyricAdjustScope::CurrentAndAfter, -500000LL);
      return true;
    case LyricAdjustAfterDel:
      if (on_adjust) on_adjust(LyricAdjustScope::CurrentAndAfter, 500000LL);
      return true;
    case LyricAdjustAllAdv:
      if (on_adjust) on_adjust(LyricAdjustScope::AllLines, -500000LL);
      return true;
    case LyricAdjustAllDel:
      if (on_adjust) on_adjust(LyricAdjustScope::AllLines, 500000LL);
      return true;
    case LyricAdjustAllCustom:
      if (on_custom) on_custom();
      return true;
    default:
      return false;
  }
}

} // namespace tt::app
