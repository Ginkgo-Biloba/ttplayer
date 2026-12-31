#pragma once

#include "app/menu_icons.hpp"
#include "lyrics/lrc_parser.hpp"
#include "render/d2d_context.hpp"

#include <windows.h>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace tt::app {

struct LyricEditorStyle {
  std::wstring font_family;
  int font_size = 14;
  int font_weight = 400;
  bool font_italic = false;
  float skin_scale = 1.0f;
  std::uint32_t color_text = 0xFFD0D0D0U;
  std::uint32_t color_hilight = 0xFF40D0FFU;
  std::uint32_t color_bg = 0xFF101820U;
  bool dark_theme = false;
};

struct LyricEditorCallbacks {
  std::function<std::int64_t()> get_playback_us;
  std::function<bool()> is_playing;
  std::function<bool()> can_seek;
  std::function<void()> on_play;
  std::function<void()> on_pause;
  std::function<void()> on_seek_back;
  std::function<void()> on_seek_forward;
  std::function<bool(std::wstring const& text, std::filesystem::path const& path)> on_save_file;
  std::function<void(std::wstring const& text, std::filesystem::path const& path, bool saved)> on_exit_editor;
  std::function<int()> get_save_modified_mode; // 0=prompt, 1=auto, 2=never
  std::function<bool()> get_save_compress;
};

class LyricEditorOverlay {
public:
  LyricEditorOverlay() = default;
  ~LyricEditorOverlay();

  LyricEditorOverlay(LyricEditorOverlay const&) = delete;
  LyricEditorOverlay& operator=(LyricEditorOverlay const&) = delete;

  bool open(
      HINSTANCE instance,
      HWND owner_lyric_hwnd,
      tt::render::GraphicsContext* gfx,
      RECT const& screen_rect,
      bool topmost,
      std::wstring const& initial_text,
      std::filesystem::path const& file_path,
      std::filesystem::path const& suggested_save_path,
      bool initially_modified,
      LyricEditorStyle const& style,
      LyricEditorCallbacks callbacks);

  bool close(bool allow_cancel = true);
  void destroy();

  bool isOpen() const { return overlay_hwnd != nullptr && IsWindowVisible(overlay_hwnd) != FALSE; }
  HWND hwnd() const { return overlay_hwnd; }
  HWND editHwnd() const { return rich_hwnd; }

  void syncBounds(RECT const& screen_rect, bool visible, bool topmost);
  void applyStyle(LyricEditorStyle const& style);
  void refreshToolbarState();

  // Tag & editor operations callable from toolbar, menu, or custom hotkeys.
  void insertLineTag();
  void replaceLineTag();
  void deleteLineTag();
  void insertWordTag();
  void replaceWordTag();
  void deleteWordTag();
  void shiftAllTags(std::int64_t delta_us);
  void promptShiftAllTags();
  void expandAllLines();
  void compressAllLines();
  bool saveDocument(bool force_save_as = false);
  bool openFileIntoEditor();
  void showFindReplaceDialog(bool replace_mode);
  void showEditorContextMenu(POINT screen_pt);

  // Utility: expand or compress LRC text directly.
  static std::wstring expandLrcText(std::wstring_view text);
  static std::wstring compressLrcText(std::wstring_view text);

private:
  struct ToolbarBtn {
    UINT cmd = 0; // 0 = separator
    UINT svg_id = 0;
    wchar_t const* tip = nullptr;
    RECT rc{};
    bool enabled = true;
    HBITMAP icon_bmp = nullptr;
    int icon_px = 0;
  };

  static LRESULT CALLBACK overlayWndProcSetup(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
  static LRESULT CALLBACK overlayWndProcThunk(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
  LRESULT overlayWndProc(UINT msg, WPARAM wparam, LPARAM lparam);

  static LRESULT CALLBACK richSubclassProc(
      HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam, UINT_PTR subclass_id, DWORD_PTR ref_data);

  void layoutChildren();
  void rebuildToolbarButtons();
  void releaseToolbarIcons();
  void paintToolbar(HDC hdc, RECT const& rc);
  int hitTestToolbar(POINT pt) const;
  void updateTooltipForHover(int idx);
  void dispatchCommand(UINT cmd);

  std::wstring getText() const;
  void setText(std::wstring const& text, bool modified);
  bool isModified() const;
  void applyRichFormattingAll();
  void applyRichFormattingLines(LONG cp_min, LONG cp_max);
  void applyTagHighlightToRange(LONG cp_begin, LONG cp_end);
  void getLineRangeAt(LONG cp, LONG& line_start, LONG& line_end) const;
  void advanceCaretToNextLine(LONG after_cp);
  std::wstring formatCurrentTag(bool word_tag) const;
  bool findInRichEdit(std::wstring const& needle, bool match_case, bool search_down);

  HINSTANCE app_instance = nullptr;
  HWND owner_hwnd = nullptr;
  HWND overlay_hwnd = nullptr;
  HWND rich_hwnd = nullptr;
  HWND tooltip_hwnd = nullptr;
  tt::render::GraphicsContext* gfx = nullptr;
  MenuIconCache menu_icons;

  LyricEditorStyle style;
  LyricEditorCallbacks callbacks;
  std::filesystem::path current_path;
  std::filesystem::path suggested_path;
  bool newline_after_tag = true;
  bool formatting_guard = false;
  int toolbar_h_px = 26;
  int hover_btn = -1;
  int pressed_btn = -1;
  bool tracking_mouse = false;
  std::vector<ToolbarBtn> buttons;

  std::wstring last_find_text;
  std::wstring last_replace_text;
  bool last_match_case = false;
};

} // namespace tt::app
