#pragma once

#include <windows.h>

#include <cstdint>
#include <functional>

namespace tt::app {

enum class LyricAdjustScope {
  CurrentLine,
  CurrentAndAfter,
  AllLines
};

// Relative command offsets from base_id for the 7-item "调整歌词" submenu.
enum LyricAdjustCmdOffset : UINT {
  LyricAdjustCurAdv = 0,
  LyricAdjustCurDel = 1,
  LyricAdjustAfterAdv = 2,
  LyricAdjustAfterDel = 3,
  LyricAdjustAllAdv = 4,
  LyricAdjustAllDel = 5,
  LyricAdjustAllCustom = 6,
  LyricAdjustCmdCount = 7
};

// Populates the shared "调整歌词" submenu (used by desktop lyrics, main menu, and windowed lyrics).
void populateLyricAdjustMenu(
    HMENU menu,
    bool has_lyrics,
    bool has_current_line,
    UINT base_id);

// Dispatches a command ID belonging to [base_id, base_id + LyricAdjustCmdCount).
// Returns true if the command was handled.
bool dispatchLyricAdjustCommand(
    UINT cmd,
    UINT base_id,
    std::function<void(LyricAdjustScope scope, std::int64_t delta_us)> const& on_adjust,
    std::function<void()> const& on_custom);

} // namespace tt::app
