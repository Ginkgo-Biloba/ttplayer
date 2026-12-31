#include "app/lyric_editor.hpp"

#include "app/dialogs.hpp"
#include "core/fonts.hpp"
#include "core/text.hpp"
#include "skin_viewer/resource_ids.hpp"
#include "win/dark_dialog.hpp"
#include "win/dpi.hpp"
#include "win/file_dialog.hpp"
#include "win/theme.hpp"

#include <commctrl.h>
#include <commdlg.h>
#include <richedit.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>

namespace tt::app {

namespace detail {

constexpr wchar_t const* kLyricEditorOverlayClass = L"TTPlayerLyricEditorOverlay";
constexpr UINT_PTR kRichSubclassId = 0x4C594544;

enum EditorCmd : UINT {
  EdCmdReturn = 6101,
  EdCmdOpen,
  EdCmdSave,
  EdCmdPlay,
  EdCmdPause,
  EdCmdSeekBack,
  EdCmdSeekForward,
  EdCmdInsertTag,
  EdCmdReplaceTag,
  EdCmdDeleteTag,
  EdCmdInsertWord,
  EdCmdReplaceWord,
  EdCmdDeleteWord,
  EdCmdNewLineToggle,
  EdCmdCut,
  EdCmdCopy,
  EdCmdPaste,
  EdCmdSelectAll,
  EdCmdUndo,
  EdCmdRedo,
  EdCmdFind,
  EdCmdReplace,
  EdCmdShiftAllEarlier,
  EdCmdShiftAllLater,
  EdCmdShiftAllCustom,
  EdCmdExpand,
  EdCmdCompress,
};

COLORREF argbToColorRef(std::uint32_t argb)
{
  return RGB((argb >> 16) & 0xFFU, (argb >> 8) & 0xFFU, argb & 0xFFU);
}

std::wstring firstFontName(std::wstring const& csv)
{
  auto list = tt::core::parseFontFamilyList(csv);
  if (!list.empty())
    return list.front();
  return tt::core::kDefaultFontChain[0];
}

// Parses timestamp inside "[...]" or "<...>" (without brackets). Returns true if valid mm:ss(.xx/.xxx).
bool parseBracketTimeUs(std::wstring_view inner, std::int64_t& out_us, bool& has_three_digits)
{
  size_t const colon = inner.find(L':');
  if (colon == std::wstring_view::npos || colon == 0 || colon + 1 >= inner.size())
    return false;
  for (size_t i = 0; i < colon; ++i)
  {
    if (inner[i] < L'0' || inner[i] > L'9')
      return false;
  }
  std::int64_t mins = 0;
  for (size_t i = 0; i < colon; ++i)
    mins = mins * 10 + (inner[i] - L'0');

  std::wstring_view rest = inner.substr(colon + 1);
  size_t const dot = rest.find(L'.');
  std::wstring_view sec_part = (dot == std::wstring_view::npos) ? rest : rest.substr(0, dot);
  if (sec_part.empty() || sec_part.size() > 2)
    return false;
  for (wchar_t ch : sec_part)
  {
    if (ch < L'0' || ch > L'9')
      return false;
  }
  std::int64_t secs = 0;
  for (wchar_t ch : sec_part)
    secs = secs * 10 + (ch - L'0');

  std::int64_t ms = 0;
  has_three_digits = false;
  if (dot != std::wstring_view::npos)
  {
    std::wstring_view frac = rest.substr(dot + 1);
    if (frac.empty() || frac.size() > 3)
      return false;
    for (wchar_t ch : frac)
    {
      if (ch < L'0' || ch > L'9')
        return false;
    }
    if (frac.size() == 1)
      ms = (frac[0] - L'0') * 100LL;
    else if (frac.size() == 2)
      ms = ((frac[0] - L'0') * 10LL + (frac[1] - L'0')) * 10LL;
    else
    {
      ms = (frac[0] - L'0') * 100LL + (frac[1] - L'0') * 10LL + (frac[2] - L'0');
      has_three_digits = true;
    }
  }

  out_us = (mins * 60LL + secs) * 1000000LL + ms * 1000LL;
  return true;
}

std::wstring formatBracketTime(std::int64_t time_us, bool word_tag, bool three_digits = false)
{
  if (time_us < 0)
    time_us = 0;
  std::int64_t const total_ms = (time_us + 500LL) / 1000LL;
  std::int64_t const mins = total_ms / 60000LL;
  std::int64_t const secs = (total_ms / 1000LL) % 60LL;
  std::int64_t const ms = total_ms % 1000LL;
  wchar_t buf[32]{};
  wchar_t const open = word_tag ? L'<' : L'[';
  wchar_t const close = word_tag ? L'>' : L']';
  if (three_digits)
    swprintf_s(buf, L"%lc%02lld:%02lld.%03lld%lc", open, static_cast<long long>(mins), static_cast<long long>(secs), static_cast<long long>(ms), close);
  else
    swprintf_s(buf, L"%lc%02lld:%02lld.%02lld%lc", open, static_cast<long long>(mins), static_cast<long long>(secs), static_cast<long long>(ms / 10LL), close);
  return buf;
}

bool writeUtf8BomFile(std::filesystem::path const& path, std::wstring const& text)
{
  std::wstring normalized;
  normalized.reserve(text.size() + 64);
  for (size_t i = 0; i < text.size(); ++i)
  {
    if (text[i] == L'\r')
    {
      normalized += L"\r\n";
      if (i + 1 < text.size() && text[i + 1] == L'\n')
        ++i;
    }
    else if (text[i] == L'\n')
    {
      normalized += L"\r\n";
    }
    else
    {
      normalized.push_back(text[i]);
    }
  }
  std::string const utf8 = tt::core::wideToUtf8(normalized);
  std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
  if (!ofs.is_open())
    return false;
  static constexpr unsigned char kBom[3] = {0xEF, 0xBB, 0xBF};
  ofs.write(reinterpret_cast<char const*>(kBom), 3);
  if (!utf8.empty())
    ofs.write(utf8.data(), static_cast<std::streamsize>(utf8.size()));
  return ofs.good();
}

struct FindReplaceState {
  HWND dlg = nullptr;
  HWND ed_find = nullptr;
  HWND ed_replace = nullptr;
  HWND chk_case = nullptr;
  bool replace_mode = false;
  tt::win::DarkDialogTheme theme;
  std::function<bool(std::wstring const&, bool)> on_find;
  std::function<bool(std::wstring const&, std::wstring const&, bool)> on_replace;
  std::function<int(std::wstring const&, std::wstring const&, bool)> on_replace_all;
  std::wstring* out_find = nullptr;
  std::wstring* out_replace = nullptr;
  bool* out_case = nullptr;
};

constexpr UINT_PTR kFrBtnFind = 7101;
constexpr UINT_PTR kFrBtnReplace = 7102;
constexpr UINT_PTR kFrBtnReplaceAll = 7103;
constexpr UINT_PTR kFrChkCase = 7104;

LRESULT CALLBACK findReplaceDlgProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
  auto* st = reinterpret_cast<FindReplaceState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  if (st)
  {
    LRESULT dark_res = 0;
    if (tt::win::handleDarkDialogMessage(st->theme, hwnd, msg, wparam, lparam, dark_res, kFrBtnFind))
      return dark_res;
  }
  switch (msg)
  {
    case WM_COMMAND:
    {
      UINT const id = LOWORD(wparam);
      if (id == IDCANCEL)
      {
        DestroyWindow(hwnd);
        return 0;
      }
      if (!st)
        break;
      auto readEd = [](HWND e) {
        if (!e) return std::wstring{};
        int const n = GetWindowTextLengthW(e);
        std::wstring s(static_cast<size_t>(std::max(0, n)), L'\0');
        if (n > 0)
          GetWindowTextW(e, s.data(), n + 1);
        return s;
      };
      std::wstring const find_s = readEd(st->ed_find);
      std::wstring const rep_s = readEd(st->ed_replace);
      bool const mcase = st->chk_case && (SendMessageW(st->chk_case, BM_GETCHECK, 0, 0) == BST_CHECKED);
      if (st->out_find) *st->out_find = find_s;
      if (st->out_replace) *st->out_replace = rep_s;
      if (st->out_case) *st->out_case = mcase;

      if (id == kFrBtnFind || id == IDOK)
      {
        if (!find_s.empty() && st->on_find && !st->on_find(find_s, mcase))
          MessageBoxW(hwnd, L"找不到指定的文本。", L"查找", MB_OK | MB_ICONINFORMATION);
        return 0;
      }
      if (id == kFrBtnReplace)
      {
        if (!find_s.empty() && st->on_replace && !st->on_replace(find_s, rep_s, mcase))
          MessageBoxW(hwnd, L"找不到指定的文本。", L"替换", MB_OK | MB_ICONINFORMATION);
        return 0;
      }
      if (id == kFrBtnReplaceAll)
      {
        if (!find_s.empty() && st->on_replace_all)
        {
          int const cnt = st->on_replace_all(find_s, rep_s, mcase);
          wchar_t mbuf[64]{};
          swprintf_s(mbuf, L"已完成 %d 处替换。", cnt);
          wchar_t const* m = (cnt > 0) ? mbuf : L"找不到指定的文本。";
          MessageBoxW(hwnd, m, L"全部替换", MB_OK | MB_ICONINFORMATION);
        }
        return 0;
      }
      break;
    }
    case WM_CLOSE:
      DestroyWindow(hwnd);
      return 0;
  }
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

} // namespace detail

LyricEditorOverlay::~LyricEditorOverlay()
{
  destroy();
}

bool LyricEditorOverlay::open(
    HINSTANCE instance,
    HWND owner_lyric_hwnd,
    tt::render::GraphicsContext* gfx_in,
    RECT const& screen_rect,
    bool topmost,
    std::wstring const& initial_text,
    std::filesystem::path const& file_path,
    std::filesystem::path const& suggested_save_path,
    bool initially_modified,
    LyricEditorStyle const& style_in,
    LyricEditorCallbacks callbacks_in)
{
  if (!owner_lyric_hwnd || !gfx_in)
    return false;

  app_instance = instance;
  owner_hwnd = owner_lyric_hwnd;
  gfx = gfx_in;
  style = style_in;
  callbacks = std::move(callbacks_in);
  current_path = file_path;
  suggested_path = suggested_save_path;

  static HMODULE rich_mod = LoadLibraryW(L"Msftedit.dll");
  if (!rich_mod)
    rich_mod = LoadLibraryW(L"Riched20.dll");
  if (!rich_mod)
    return false;

  if (!overlay_hwnd)
  {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = overlayWndProcSetup;
    wc.hInstance = app_instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = detail::kLyricEditorOverlayClass;
    RegisterClassExW(&wc);

    int const w = std::max(1, static_cast<int>(screen_rect.right - screen_rect.left));
    int const h = std::max(1, static_cast<int>(screen_rect.bottom - screen_rect.top));
    overlay_hwnd = CreateWindowExW(
        WS_EX_TOOLWINDOW | (topmost ? WS_EX_TOPMOST : 0),
        detail::kLyricEditorOverlayClass,
        L"歌词编辑",
        WS_POPUP | WS_CLIPCHILDREN,
        screen_rect.left,
        screen_rect.top,
        w,
        h,
        owner_hwnd,
        nullptr,
        app_instance,
        this);
    if (!overlay_hwnd)
      return false;

    wchar_t const* rich_cls = GetModuleHandleW(L"Msftedit.dll") ? MSFTEDIT_CLASS : L"RichEdit20W";
    rich_hwnd = CreateWindowExW(
        0,
        rich_cls,
        L"",
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL |
            ES_MULTILINE | ES_AUTOVSCROLL | ES_AUTOHSCROLL | ES_WANTRETURN | ES_NOHIDESEL,
        0, 0, w, std::max(1, h - toolbar_h_px),
        overlay_hwnd,
        nullptr,
        app_instance,
        nullptr);
    if (!rich_hwnd)
    {
      destroy();
      return false;
    }

    SendMessageW(rich_hwnd, EM_SETEVENTMASK, 0, ENM_CHANGE | ENM_SELCHANGE);
    SendMessageW(rich_hwnd, EM_EXLIMITTEXT, 0, 1024 * 1024);
    SendMessageW(rich_hwnd, EM_SETTEXTMODE, TM_PLAINTEXT | TM_MULTILEVELUNDO, 0);
    SetWindowSubclass(rich_hwnd, richSubclassProc, detail::kRichSubclassId, reinterpret_cast<DWORD_PTR>(this));

    tooltip_hwnd = CreateWindowExW(
        WS_EX_TOPMOST,
        TOOLTIPS_CLASSW,
        nullptr,
        WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP,
        CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
        overlay_hwnd,
        nullptr,
        app_instance,
        nullptr);
    if (tooltip_hwnd)
    {
      TTTOOLINFOW ti{};
      ti.cbSize = sizeof(ti);
      ti.uFlags = TTF_SUBCLASS | TTF_IDISHWND;
      ti.hwnd = overlay_hwnd;
      ti.uId = reinterpret_cast<UINT_PTR>(overlay_hwnd);
      ti.lpszText = const_cast<LPWSTR>(L"");
      SendMessageW(tooltip_hwnd, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&ti));
    }
  }

  rebuildToolbarButtons();
  applyStyle(style);
  setText(initial_text, initially_modified);
  syncBounds(screen_rect, true, topmost);
  refreshToolbarState();
  SetFocus(rich_hwnd);
  return true;
}

bool LyricEditorOverlay::close(bool allow_cancel)
{
  if (!overlay_hwnd)
    return true;

  bool saved = false;
  if (isModified())
  {
    int const mode = callbacks.get_save_modified_mode ? callbacks.get_save_modified_mode() : 0;
    if (mode == 1)
    {
      saved = saveDocument(false);
    }
    else if (mode == 0)
    {
      UINT const flags = (allow_cancel ? MB_YESNOCANCEL : MB_YESNO) | MB_ICONQUESTION;
      int const ans = MessageBoxW(overlay_hwnd, L"歌词已修改，是否保存更改？", L"保存歌词", flags);
      if (ans == IDCANCEL && allow_cancel)
        return false;
      if (ans == IDYES)
      {
        if (!saveDocument(false) && allow_cancel)
          return false;
        saved = true;
      }
    }
  }

  std::wstring const final_text = getText();
  std::filesystem::path const final_path = current_path;
  ShowWindow(overlay_hwnd, SW_HIDE);
  if (callbacks.on_exit_editor)
    callbacks.on_exit_editor(final_text, final_path, saved);
  return true;
}

void LyricEditorOverlay::destroy()
{
  releaseToolbarIcons();
  menu_icons.clear();
  if (rich_hwnd)
  {
    RemoveWindowSubclass(rich_hwnd, richSubclassProc, detail::kRichSubclassId);
    rich_hwnd = nullptr;
  }
  if (tooltip_hwnd)
  {
    DestroyWindow(tooltip_hwnd);
    tooltip_hwnd = nullptr;
  }
  if (overlay_hwnd)
  {
    DestroyWindow(overlay_hwnd);
    overlay_hwnd = nullptr;
  }
}

void LyricEditorOverlay::syncBounds(RECT const& screen_rect, bool visible, bool topmost)
{
  if (!overlay_hwnd)
    return;
  int const w = std::max(0, static_cast<int>(screen_rect.right - screen_rect.left));
  int const h = std::max(0, static_cast<int>(screen_rect.bottom - screen_rect.top));
  if (!visible || w <= 4 || h <= 4)
  {
    if (IsWindowVisible(overlay_hwnd))
      ShowWindow(overlay_hwnd, SW_HIDE);
    return;
  }

  HWND const insert_after = topmost ? HWND_TOPMOST : HWND_NOTOPMOST;
  SetWindowPos(
      overlay_hwnd,
      insert_after,
      screen_rect.left,
      screen_rect.top,
      w,
      h,
      SWP_NOACTIVATE | SWP_SHOWWINDOW);
  layoutChildren();
  InvalidateRect(overlay_hwnd, nullptr, FALSE);
}

void LyricEditorOverlay::applyStyle(LyricEditorStyle const& style_in)
{
  style = style_in;
  if (!rich_hwnd)
    return;

  tt::win::applyControlDarkTheme(rich_hwnd, style.dark_theme);
  SendMessageW(rich_hwnd, EM_SETBKGNDCOLOR, 0, static_cast<LPARAM>(detail::argbToColorRef(style.color_bg)));
  applyRichFormattingAll();
  if (overlay_hwnd)
    InvalidateRect(overlay_hwnd, nullptr, TRUE);
}

void LyricEditorOverlay::refreshToolbarState()
{
  if (!rich_hwnd || !overlay_hwnd)
    return;

  CHARRANGE sel{};
  SendMessageW(rich_hwnd, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&sel));
  bool const has_sel = (sel.cpMin != sel.cpMax);
  bool const can_paste = (SendMessageW(rich_hwnd, EM_CANPASTE, CF_UNICODETEXT, 0) != FALSE) ||
                         (IsClipboardFormatAvailable(CF_UNICODETEXT) != FALSE);
  bool const can_undo = (SendMessageW(rich_hwnd, EM_CANUNDO, 0, 0) != FALSE);
  bool const can_redo = (SendMessageW(rich_hwnd, EM_CANREDO, 0, 0) != FALSE);
  bool const playing = callbacks.is_playing ? callbacks.is_playing() : false;
  bool const can_seek = callbacks.can_seek ? callbacks.can_seek() : false;

  bool changed = false;
  for (auto& b : buttons)
  {
    if (b.cmd == 0)
      continue;
    bool en = true;
    switch (b.cmd)
    {
      case detail::EdCmdPlay: en = !playing; break;
      case detail::EdCmdPause: en = playing; break;
      case detail::EdCmdSeekBack:
      case detail::EdCmdSeekForward: en = can_seek; break;
      case detail::EdCmdCut:
      case detail::EdCmdCopy: en = has_sel; break;
      case detail::EdCmdPaste: en = can_paste; break;
      case detail::EdCmdUndo: en = can_undo; break;
      case detail::EdCmdRedo: en = can_redo; break;
      default: en = true; break;
    }
    if (b.enabled != en)
    {
      b.enabled = en;
      changed = true;
    }
  }
  if (changed && overlay_hwnd)
  {
    RECT rc{};
    GetClientRect(overlay_hwnd, &rc);
    rc.bottom = toolbar_h_px;
    InvalidateRect(overlay_hwnd, &rc, FALSE);
  }
}

void LyricEditorOverlay::rebuildToolbarButtons()
{
  releaseToolbarIcons();
  int const dpi = overlay_hwnd ? tt::win::windowDpi(overlay_hwnd) : 96;
  toolbar_h_px = std::max(24, MulDiv(26, dpi, 96));
  int const btn_w = MulDiv(23, dpi, 96);
  int const btn_h = toolbar_h_px - 2;
  int const sep_w = MulDiv(7, dpi, 96);
  int const icon_px = std::max(14, MulDiv(16, dpi, 96));

  struct Spec {
    UINT cmd;
    UINT svg_id;
    wchar_t const* tip;
  };
  static constexpr Spec kSpecs[] = {
      {detail::EdCmdReturn, TT_IDR_SVG_LYRICS, L"返回显示"},
      {detail::EdCmdOpen, TT_IDR_SVG_OPEN_FILE, L"打开歌词文件"},
      {detail::EdCmdSave, TT_IDR_SVG_SAVE, L"保存歌词 (Ctrl+S)"},
      {0, 0, nullptr},
      {detail::EdCmdPlay, TT_IDR_SVG_PLAY, L"播放"},
      {detail::EdCmdPause, TT_IDR_SVG_PAUSE, L"暂停"},
      {detail::EdCmdSeekBack, TT_IDR_SVG_SEEK_BACK, L"快退5秒"},
      {detail::EdCmdSeekForward, TT_IDR_SVG_SEEK_FORWARD, L"快进5秒"},
      {0, 0, nullptr},
      {detail::EdCmdInsertTag, TT_IDR_SVG_TAG_INSERT, L"插入时间标签 (F9)"},
      {detail::EdCmdReplaceTag, TT_IDR_SVG_TAG_REPLACE, L"替换时间标签 (F10)"},
      {detail::EdCmdDeleteTag, TT_IDR_SVG_TAG_DELETE, L"删除时间标签 (Ctrl+Delete)"},
      {0, 0, nullptr},
      {detail::EdCmdCut, TT_IDR_SVG_CUT, L"剪切 (Ctrl+X)"},
      {detail::EdCmdCopy, TT_IDR_SVG_COPY, L"复制 (Ctrl+C)"},
      {detail::EdCmdPaste, TT_IDR_SVG_PASTE, L"粘贴 (Ctrl+V)"},
      {0, 0, nullptr},
      {detail::EdCmdUndo, TT_IDR_SVG_UNDO, L"撤销 (Ctrl+Z)"},
      {detail::EdCmdRedo, TT_IDR_SVG_REDO, L"重做 (Ctrl+Y)"},
      {0, 0, nullptr},
      {detail::EdCmdFind, TT_IDR_SVG_FIND, L"查找 (Ctrl+F)"},
      {detail::EdCmdReplace, TT_IDR_SVG_REPLACE, L"替换 (Ctrl+H)"},
  };

  buttons.clear();
  int x = MulDiv(2, dpi, 96);
  for (auto const& sp : kSpecs)
  {
    ToolbarBtn b{};
    b.cmd = sp.cmd;
    b.svg_id = sp.svg_id;
    b.tip = sp.tip;
    if (sp.cmd == 0)
    {
      b.rc = {x, 2, x + sep_w, toolbar_h_px - 2};
      x += sep_w;
    }
    else
    {
      b.rc = {x, 1, x + btn_w, 1 + btn_h};
      b.icon_px = icon_px;
      if (gfx && app_instance && sp.svg_id != 0)
        b.icon_bmp = menu_icons.getIconBitmap(app_instance, *gfx, sp.svg_id, icon_px);
      x += btn_w + 1;
    }
    buttons.push_back(b);
  }
}

void LyricEditorOverlay::releaseToolbarIcons()
{
  // Bitmaps are owned by menu_icons; just clear button refs.
  for (auto& b : buttons)
    b.icon_bmp = nullptr;
}

void LyricEditorOverlay::layoutChildren()
{
  if (!overlay_hwnd || !rich_hwnd)
    return;
  RECT rc{};
  GetClientRect(overlay_hwnd, &rc);
  int const w = std::max(1, static_cast<int>(rc.right - rc.left));
  int const h = std::max(1, static_cast<int>(rc.bottom - rc.top));
  int const tb_h = std::min(toolbar_h_px, h);
  MoveWindow(rich_hwnd, 0, tb_h, w, std::max(0, h - tb_h), TRUE);
}

void LyricEditorOverlay::paintToolbar(HDC hdc, RECT const& rc)
{
  RECT tb_rc{rc.left, rc.top, rc.right, std::min(rc.bottom, static_cast<LONG>(toolbar_h_px))};
  COLORREF const bg_c = detail::argbToColorRef(style.color_bg);
  int const bg_r = GetRValue(bg_c);
  int const bg_g = GetGValue(bg_c);
  int const bg_b = GetBValue(bg_c);
  bool const dark_bg = (bg_r * 299 + bg_g * 587 + bg_b * 114) < 128000;
  auto shiftRgb = [](int r0, int g0, int b0, int delta) -> COLORREF {
    return RGB(
        std::clamp(r0 + delta, 0, 255),
        std::clamp(g0 + delta, 0, 255),
        std::clamp(b0 + delta, 0, 255));
  };
  COLORREF const sep_c = shiftRgb(bg_r, bg_g, bg_b, dark_bg ? 32 : -36);
  COLORREF const hover_bg = shiftRgb(bg_r, bg_g, bg_b, dark_bg ? 24 : -22);
  COLORREF const press_bg = shiftRgb(bg_r, bg_g, bg_b, dark_bg ? 42 : -38);
  COLORREF const border_c = shiftRgb(bg_r, bg_g, bg_b, dark_bg ? 64 : -64);

  HBRUSH bg_br = CreateSolidBrush(bg_c);
  FillRect(hdc, &tb_rc, bg_br);
  DeleteObject(bg_br);

  // Subtle 1px divider between toolbar icons and editor text area
  HPEN div_pen = CreatePen(PS_SOLID, 1, sep_c);
  HGDIOBJ old_pen = SelectObject(hdc, div_pen);
  MoveToEx(hdc, tb_rc.left, tb_rc.bottom - 1, nullptr);
  LineTo(hdc, tb_rc.right, tb_rc.bottom - 1);

  HDC mem_dc = CreateCompatibleDC(hdc);
  for (size_t i = 0; i < buttons.size(); ++i)
  {
    auto const& b = buttons[i];
    if (b.rc.left >= tb_rc.right)
      break;
    if (b.cmd == 0)
    {
      int const sx = (b.rc.left + b.rc.right) / 2;
      MoveToEx(hdc, sx, b.rc.top + 3, nullptr);
      LineTo(hdc, sx, b.rc.bottom - 3);
      continue;
    }

    bool const is_hover = (static_cast<int>(i) == hover_btn && b.enabled);
    bool const is_press = (static_cast<int>(i) == pressed_btn && b.enabled);
    if (is_hover || is_press)
    {
      HBRUSH fbr = CreateSolidBrush(is_press ? press_bg : hover_bg);
      HPEN bpen = CreatePen(PS_SOLID, 1, border_c);
      HGDIOBJ ob = SelectObject(hdc, fbr);
      HGDIOBJ op = SelectObject(hdc, bpen);
      Rectangle(hdc, b.rc.left, b.rc.top, b.rc.right, b.rc.bottom);
      SelectObject(hdc, ob);
      SelectObject(hdc, op);
      DeleteObject(fbr);
      DeleteObject(bpen);
    }

    if (b.icon_bmp && mem_dc)
    {
      HGDIOBJ old_bmp = SelectObject(mem_dc, b.icon_bmp);
      int const ix = b.rc.left + (b.rc.right - b.rc.left - b.icon_px) / 2;
      int const iy = b.rc.top + (b.rc.bottom - b.rc.top - b.icon_px) / 2;
      BLENDFUNCTION bf{};
      bf.BlendOp = AC_SRC_OVER;
      bf.SourceConstantAlpha = b.enabled ? 255 : 96;
      bf.AlphaFormat = AC_SRC_ALPHA;
      AlphaBlend(hdc, ix, iy, b.icon_px, b.icon_px, mem_dc, 0, 0, b.icon_px, b.icon_px, bf);
      SelectObject(mem_dc, old_bmp);
    }
  }
  if (mem_dc)
    DeleteDC(mem_dc);
  SelectObject(hdc, old_pen);
  DeleteObject(div_pen);
}

int LyricEditorOverlay::hitTestToolbar(POINT pt) const
{
  if (pt.y < 0 || pt.y >= toolbar_h_px)
    return -1;
  for (size_t i = 0; i < buttons.size(); ++i)
  {
    if (buttons[i].cmd != 0 && PtInRect(&buttons[i].rc, pt))
      return static_cast<int>(i);
  }
  return -1;
}

void LyricEditorOverlay::updateTooltipForHover(int idx)
{
  if (!tooltip_hwnd || !overlay_hwnd)
    return;
  wchar_t const* txt = (idx >= 0 && static_cast<size_t>(idx) < buttons.size() && buttons[static_cast<size_t>(idx)].tip)
      ? buttons[static_cast<size_t>(idx)].tip
      : L"";
  TTTOOLINFOW ti{};
  ti.cbSize = sizeof(ti);
  ti.hwnd = overlay_hwnd;
  ti.uId = reinterpret_cast<UINT_PTR>(overlay_hwnd);
  ti.lpszText = const_cast<LPWSTR>(txt);
  SendMessageW(tooltip_hwnd, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&ti));
}

LRESULT CALLBACK LyricEditorOverlay::overlayWndProcSetup(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
  if (msg == WM_NCCREATE)
  {
    auto const* cs = reinterpret_cast<CREATESTRUCTW const*>(lparam);
    auto* self = static_cast<LyricEditorOverlay*>(cs->lpCreateParams);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(overlayWndProcThunk));
    self->overlay_hwnd = hwnd;
    return self->overlayWndProc(msg, wparam, lparam);
  }
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

LRESULT CALLBACK LyricEditorOverlay::overlayWndProcThunk(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
  auto* self = reinterpret_cast<LyricEditorOverlay*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  return self ? self->overlayWndProc(msg, wparam, lparam) : DefWindowProcW(hwnd, msg, wparam, lparam);
}

LRESULT LyricEditorOverlay::overlayWndProc(UINT msg, WPARAM wparam, LPARAM lparam)
{
  switch (msg)
  {
    case WM_SIZE:
      layoutChildren();
      return 0;

    case WM_ERASEBKGND:
      return 1;

    case WM_PAINT:
    {
      PAINTSTRUCT ps{};
      HDC hdc = BeginPaint(overlay_hwnd, &ps);
      RECT rc{};
      GetClientRect(overlay_hwnd, &rc);
      paintToolbar(hdc, rc);
      EndPaint(overlay_hwnd, &ps);
      return 0;
    }

    case WM_MOUSEMOVE:
    {
      if (!tracking_mouse)
      {
        TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, overlay_hwnd, 0};
        TrackMouseEvent(&tme);
        tracking_mouse = true;
      }
      POINT pt{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
      int const hit = hitTestToolbar(pt);
      if (hit != hover_btn)
      {
        hover_btn = hit;
        updateTooltipForHover(hit);
        RECT rc{0, 0, 4096, toolbar_h_px};
        InvalidateRect(overlay_hwnd, &rc, FALSE);
      }
      return 0;
    }

    case WM_MOUSELEAVE:
      tracking_mouse = false;
      if (hover_btn != -1 || pressed_btn != -1)
      {
        hover_btn = -1;
        pressed_btn = -1;
        updateTooltipForHover(-1);
        RECT rc{0, 0, 4096, toolbar_h_px};
        InvalidateRect(overlay_hwnd, &rc, FALSE);
      }
      return 0;

    case WM_LBUTTONDOWN:
    {
      POINT pt{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
      int const hit = hitTestToolbar(pt);
      if (hit >= 0 && buttons[static_cast<size_t>(hit)].enabled)
      {
        pressed_btn = hit;
        SetCapture(overlay_hwnd);
        RECT rc{0, 0, 4096, toolbar_h_px};
        InvalidateRect(overlay_hwnd, &rc, FALSE);
      }
      return 0;
    }

    case WM_LBUTTONUP:
    {
      if (pressed_btn >= 0)
      {
        int const idx = pressed_btn;
        pressed_btn = -1;
        if (GetCapture() == overlay_hwnd)
          ReleaseCapture();
        POINT pt{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        int const hit = hitTestToolbar(pt);
        RECT rc{0, 0, 4096, toolbar_h_px};
        InvalidateRect(overlay_hwnd, &rc, FALSE);
        if (hit == idx && static_cast<size_t>(idx) < buttons.size() && buttons[static_cast<size_t>(idx)].enabled)
          dispatchCommand(buttons[static_cast<size_t>(idx)].cmd);
      }
      return 0;
    }

    case WM_COMMAND:
      if (reinterpret_cast<HWND>(lparam) == rich_hwnd && HIWORD(wparam) == EN_CHANGE && !formatting_guard)
      {
        CHARRANGE sel{};
        SendMessageW(rich_hwnd, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&sel));
        applyRichFormattingLines(sel.cpMin, sel.cpMax);
        refreshToolbarState();
      }
      return 0;

    case WM_NOTIFY:
    {
      auto const* nm = reinterpret_cast<NMHDR const*>(lparam);
      if (nm && nm->hwndFrom == rich_hwnd && nm->code == EN_SELCHANGE)
        refreshToolbarState();
      return 0;
    }

    case WM_CLOSE:
      close(true);
      return 0;
  }
  return DefWindowProcW(overlay_hwnd, msg, wparam, lparam);
}

LRESULT CALLBACK LyricEditorOverlay::richSubclassProc(
    HWND hwnd,
    UINT msg,
    WPARAM wparam,
    LPARAM lparam,
    UINT_PTR subclass_id,
    DWORD_PTR ref_data)
{
  auto* self = reinterpret_cast<LyricEditorOverlay*>(ref_data);
  if (msg == WM_NCDESTROY)
  {
    RemoveWindowSubclass(hwnd, richSubclassProc, subclass_id);
    return DefSubclassProc(hwnd, msg, wparam, lparam);
  }
  if (self && msg == WM_CONTEXTMENU)
  {
    POINT pt{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
    if (pt.x == -1 && pt.y == -1)
    {
      RECT rc{};
      GetWindowRect(hwnd, &rc);
      pt = {(rc.left + rc.right) / 2, (rc.top + rc.bottom) / 2};
    }
    self->showEditorContextMenu(pt);
    return 0;
  }
  if (self && msg == WM_KEYDOWN)
  {
    bool const ctrl = (GetKeyState(VK_CONTROL) < 0);
    if (ctrl && (wparam == 'S' || wparam == 's'))
    {
      self->saveDocument(false);
      return 0;
    }
    if (ctrl && (wparam == 'F' || wparam == 'f'))
    {
      self->showFindReplaceDialog(false);
      return 0;
    }
    if (ctrl && (wparam == 'H' || wparam == 'h'))
    {
      self->showFindReplaceDialog(true);
      return 0;
    }
    if (ctrl && wparam == VK_F8)
    {
      self->insertWordTag();
      return 0;
    }
    if (ctrl && wparam == VK_F9)
    {
      self->replaceWordTag();
      return 0;
    }
    if (ctrl && wparam == VK_F10)
    {
      self->deleteWordTag();
      return 0;
    }
  }
  return DefSubclassProc(hwnd, msg, wparam, lparam);
}

void LyricEditorOverlay::dispatchCommand(UINT cmd)
{
  switch (cmd)
  {
    case detail::EdCmdReturn: close(true); break;
    case detail::EdCmdOpen: openFileIntoEditor(); break;
    case detail::EdCmdSave: saveDocument(false); break;
    case detail::EdCmdPlay:
      if (callbacks.on_play) callbacks.on_play();
      refreshToolbarState();
      break;
    case detail::EdCmdPause:
      if (callbacks.on_pause) callbacks.on_pause();
      refreshToolbarState();
      break;
    case detail::EdCmdSeekBack:
      if (callbacks.on_seek_back) callbacks.on_seek_back();
      break;
    case detail::EdCmdSeekForward:
      if (callbacks.on_seek_forward) callbacks.on_seek_forward();
      break;
    case detail::EdCmdInsertTag: insertLineTag(); break;
    case detail::EdCmdReplaceTag: replaceLineTag(); break;
    case detail::EdCmdDeleteTag: deleteLineTag(); break;
    case detail::EdCmdInsertWord: insertWordTag(); break;
    case detail::EdCmdReplaceWord: replaceWordTag(); break;
    case detail::EdCmdDeleteWord: deleteWordTag(); break;
    case detail::EdCmdNewLineToggle: newline_after_tag = !newline_after_tag; break;
    case detail::EdCmdCut: SendMessageW(rich_hwnd, WM_CUT, 0, 0); refreshToolbarState(); break;
    case detail::EdCmdCopy: SendMessageW(rich_hwnd, WM_COPY, 0, 0); break;
    case detail::EdCmdPaste: SendMessageW(rich_hwnd, WM_PASTE, 0, 0); refreshToolbarState(); break;
    case detail::EdCmdSelectAll:
    {
      CHARRANGE all{0, -1};
      SendMessageW(rich_hwnd, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&all));
      refreshToolbarState();
      break;
    }
    case detail::EdCmdUndo: SendMessageW(rich_hwnd, EM_UNDO, 0, 0); refreshToolbarState(); break;
    case detail::EdCmdRedo: SendMessageW(rich_hwnd, EM_REDO, 0, 0); refreshToolbarState(); break;
    case detail::EdCmdFind: showFindReplaceDialog(false); break;
    case detail::EdCmdReplace: showFindReplaceDialog(true); break;
    case detail::EdCmdShiftAllEarlier: shiftAllTags(-500000LL); break;
    case detail::EdCmdShiftAllLater: shiftAllTags(500000LL); break;
    case detail::EdCmdShiftAllCustom: promptShiftAllTags(); break;
    case detail::EdCmdExpand: expandAllLines(); break;
    case detail::EdCmdCompress: compressAllLines(); break;
    default: break;
  }
}

std::wstring LyricEditorOverlay::getText() const
{
  if (!rich_hwnd)
    return {};
  GETTEXTLENGTHEX gtl{};
  gtl.flags = GTL_USECRLF | GTL_NUMCHARS;
  gtl.codepage = 1200;
  LRESULT const len = SendMessageW(rich_hwnd, EM_GETTEXTLENGTHEX, reinterpret_cast<WPARAM>(&gtl), 0);
  if (len <= 0)
    return {};
  std::wstring out(static_cast<size_t>(len), L'\0');
  GETTEXTEX gt{};
  gt.cb = static_cast<DWORD>((out.size() + 1) * sizeof(wchar_t));
  gt.flags = GT_USECRLF;
  gt.codepage = 1200;
  LRESULT const copied = SendMessageW(rich_hwnd, EM_GETTEXTEX, reinterpret_cast<WPARAM>(&gt), reinterpret_cast<LPARAM>(out.data()));
  if (copied >= 0 && static_cast<size_t>(copied) <= out.size())
    out.resize(static_cast<size_t>(copied));
  return out;
}

void LyricEditorOverlay::setText(std::wstring const& text, bool modified)
{
  if (!rich_hwnd)
    return;
  formatting_guard = true;
  SetWindowTextW(rich_hwnd, text.c_str());
  applyRichFormattingAll();
  SendMessageW(rich_hwnd, EM_EMPTYUNDOBUFFER, 0, 0);
  SendMessageW(rich_hwnd, EM_SETMODIFY, modified ? TRUE : FALSE, 0);
  formatting_guard = false;
  refreshToolbarState();
}

bool LyricEditorOverlay::isModified() const
{
  return rich_hwnd && (SendMessageW(rich_hwnd, EM_GETMODIFY, 0, 0) != FALSE);
}

void LyricEditorOverlay::applyRichFormattingAll()
{
  if (!rich_hwnd)
    return;
  bool const was_mod = isModified();
  formatting_guard = true;

  int const dpi = std::max(96, tt::win::windowDpi(rich_hwnd));
  float const scale = (style.skin_scale > 0.1f) ? style.skin_scale : (static_cast<float>(dpi) / 96.0f);
  CHARFORMAT2W cf{};
  cf.cbSize = sizeof(cf);
  cf.dwMask = CFM_FACE | CFM_SIZE | CFM_COLOR | CFM_BOLD | CFM_ITALIC;
  cf.yHeight = static_cast<LONG>(std::lround(
      static_cast<float>(std::clamp(style.font_size, 8, 48)) * scale * 1440.0f / static_cast<float>(dpi)));
  cf.crTextColor = detail::argbToColorRef(style.color_text);
  if (style.font_weight >= 600) cf.dwEffects |= CFE_BOLD;
  if (style.font_italic) cf.dwEffects |= CFE_ITALIC;
  std::wstring const face = detail::firstFontName(style.font_family);
  wcsncpy_s(cf.szFaceName, face.c_str(), _TRUNCATE);

  SendMessageW(rich_hwnd, EM_SETCHARFORMAT, SCF_DEFAULT, reinterpret_cast<LPARAM>(&cf));
  SendMessageW(rich_hwnd, EM_SETCHARFORMAT, SCF_ALL, reinterpret_cast<LPARAM>(&cf));

  GETTEXTLENGTHEX gtl{GTL_DEFAULT, 1200};
  LONG const total = static_cast<LONG>(SendMessageW(rich_hwnd, EM_GETTEXTLENGTHEX, reinterpret_cast<WPARAM>(&gtl), 0));
  if (total > 0)
    applyTagHighlightToRange(0, total);

  SendMessageW(rich_hwnd, EM_SETMODIFY, was_mod ? TRUE : FALSE, 0);
  formatting_guard = false;
}

void LyricEditorOverlay::applyRichFormattingLines(LONG cp_min, LONG cp_max)
{
  if (!rich_hwnd)
    return;
  LONG start_line = static_cast<LONG>(SendMessageW(rich_hwnd, EM_EXLINEFROMCHAR, 0, cp_min));
  LONG end_line = static_cast<LONG>(SendMessageW(rich_hwnd, EM_EXLINEFROMCHAR, 0, cp_max));
  LONG const line_start = static_cast<LONG>(SendMessageW(rich_hwnd, EM_LINEINDEX, static_cast<WPARAM>(start_line), 0));
  LONG const end_idx = static_cast<LONG>(SendMessageW(rich_hwnd, EM_LINEINDEX, static_cast<WPARAM>(end_line), 0));
  LONG const end_len = static_cast<LONG>(SendMessageW(rich_hwnd, EM_LINELENGTH, static_cast<WPARAM>(end_idx), 0));
  if (line_start < 0 || end_idx < 0)
    return;
  bool const was_mod = isModified();
  formatting_guard = true;
  applyTagHighlightToRange(line_start, end_idx + end_len);
  SendMessageW(rich_hwnd, EM_SETMODIFY, was_mod ? TRUE : FALSE, 0);
  formatting_guard = false;
}

void LyricEditorOverlay::applyTagHighlightToRange(LONG cp_begin, LONG cp_end)
{
  if (!rich_hwnd || cp_end <= cp_begin)
    return;

  CHARRANGE saved_sel{};
  SendMessageW(rich_hwnd, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&saved_sel));
  POINT saved_scroll{};
  SendMessageW(rich_hwnd, EM_GETSCROLLPOS, 0, reinterpret_cast<LPARAM>(&saved_scroll));
  SendMessageW(rich_hwnd, WM_SETREDRAW, FALSE, 0);

  std::wstring buf(static_cast<size_t>(cp_end - cp_begin) + 1, L'\0');
  TEXTRANGEW tr{};
  tr.chrg = {cp_begin, cp_end};
  tr.lpstrText = buf.data();
  LRESULT const got = SendMessageW(rich_hwnd, EM_GETTEXTRANGE, 0, reinterpret_cast<LPARAM>(&tr));
  if (got > 0)
  {
    buf.resize(static_cast<size_t>(got));

    CHARFORMAT2W base_cf{};
    base_cf.cbSize = sizeof(base_cf);
    base_cf.dwMask = CFM_COLOR;
    base_cf.crTextColor = detail::argbToColorRef(style.color_text);
    CHARRANGE whole{cp_begin, cp_begin + static_cast<LONG>(buf.size())};
    SendMessageW(rich_hwnd, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&whole));
    SendMessageW(rich_hwnd, EM_SETCHARFORMAT, SCF_SELECTION, reinterpret_cast<LPARAM>(&base_cf));

    CHARFORMAT2W tag_cf{};
    tag_cf.cbSize = sizeof(tag_cf);
    tag_cf.dwMask = CFM_COLOR;
    tag_cf.crTextColor = detail::argbToColorRef(style.color_hilight);

    for (size_t i = 0; i < buf.size(); ++i)
    {
      if (buf[i] != L'[' && buf[i] != L'<')
        continue;
      wchar_t const close_ch = (buf[i] == L'[') ? L']' : L'>';
      size_t const close_pos = buf.find(close_ch, i + 1);
      if (close_pos == std::wstring::npos || close_pos - i > 20)
        continue;
      std::int64_t dummy_us = 0;
      bool dummy_3 = false;
      std::wstring_view inner(buf.data() + i + 1, close_pos - i - 1);
      if (detail::parseBracketTimeUs(inner, dummy_us, dummy_3))
      {
        CHARRANGE tag_rng{cp_begin + static_cast<LONG>(i), cp_begin + static_cast<LONG>(close_pos + 1)};
        SendMessageW(rich_hwnd, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&tag_rng));
        SendMessageW(rich_hwnd, EM_SETCHARFORMAT, SCF_SELECTION, reinterpret_cast<LPARAM>(&tag_cf));
        i = close_pos;
      }
    }
  }

  SendMessageW(rich_hwnd, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&saved_sel));
  SendMessageW(rich_hwnd, EM_SETSCROLLPOS, 0, reinterpret_cast<LPARAM>(&saved_scroll));
  SendMessageW(rich_hwnd, WM_SETREDRAW, TRUE, 0);
  InvalidateRect(rich_hwnd, nullptr, FALSE);
}

void LyricEditorOverlay::getLineRangeAt(LONG cp, LONG& line_start, LONG& line_end) const
{
  LONG const line_idx = static_cast<LONG>(SendMessageW(rich_hwnd, EM_EXLINEFROMCHAR, 0, cp));
  line_start = static_cast<LONG>(SendMessageW(rich_hwnd, EM_LINEINDEX, static_cast<WPARAM>(line_idx), 0));
  LONG const len = static_cast<LONG>(SendMessageW(rich_hwnd, EM_LINELENGTH, static_cast<WPARAM>(line_start), 0));
  line_end = line_start + std::max<LONG>(0, len);
}

void LyricEditorOverlay::advanceCaretToNextLine(LONG after_cp)
{
  if (!newline_after_tag || !rich_hwnd)
    return;
  LONG const cur_line = static_cast<LONG>(SendMessageW(rich_hwnd, EM_EXLINEFROMCHAR, 0, after_cp));
  LONG const total_lines = static_cast<LONG>(SendMessageW(rich_hwnd, EM_GETLINECOUNT, 0, 0));
  if (cur_line + 1 < total_lines)
  {
    LONG const next_start = static_cast<LONG>(SendMessageW(rich_hwnd, EM_LINEINDEX, static_cast<WPARAM>(cur_line + 1), 0));
    CHARRANGE cr{next_start, next_start};
    SendMessageW(rich_hwnd, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&cr));
    SendMessageW(rich_hwnd, EM_SCROLLCARET, 0, 0);
  }
}

std::wstring LyricEditorOverlay::formatCurrentTag(bool word_tag) const
{
  std::int64_t const pos_us = callbacks.get_playback_us ? callbacks.get_playback_us() : 0LL;
  return detail::formatBracketTime(pos_us, word_tag, false);
}

void LyricEditorOverlay::insertLineTag()
{
  if (!rich_hwnd)
    return;
  CHARRANGE sel{};
  SendMessageW(rich_hwnd, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&sel));
  LONG ls = 0, le = 0;
  getLineRangeAt(sel.cpMin, ls, le);
  std::wstring const tag = formatCurrentTag(false);
  CHARRANGE ins{ls, ls};
  SendMessageW(rich_hwnd, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&ins));
  SendMessageW(rich_hwnd, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(tag.c_str()));
  applyRichFormattingLines(ls, ls + static_cast<LONG>(tag.size()));
  advanceCaretToNextLine(ls);
}

void LyricEditorOverlay::replaceLineTag()
{
  if (!rich_hwnd)
    return;
  CHARRANGE sel{};
  SendMessageW(rich_hwnd, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&sel));
  LONG ls = 0, le = 0;
  getLineRangeAt(sel.cpMin, ls, le);

  std::wstring line(static_cast<size_t>(std::max<LONG>(0, le - ls)) + 1, L'\0');
  if (le > ls)
  {
    TEXTRANGEW tr{{ls, le}, line.data()};
    LRESULT const got = SendMessageW(rich_hwnd, EM_GETTEXTRANGE, 0, reinterpret_cast<LPARAM>(&tr));
    line.resize(static_cast<size_t>(std::max<LRESULT>(0, got)));
  }
  else
  {
    line.clear();
  }

  // Strip leading time tags at start of line, then insert the new tag
  size_t pos = 0;
  while (pos < line.size() && line[pos] == L'[')
  {
    size_t const close = line.find(L']', pos + 1);
    if (close == std::wstring::npos)
      break;
    std::int64_t dummy = 0;
    bool d3 = false;
    if (!detail::parseBracketTimeUs(std::wstring_view(line.data() + pos + 1, close - pos - 1), dummy, d3))
      break;
    pos = close + 1;
  }

  std::wstring const tag = formatCurrentTag(false);
  CHARRANGE rep{ls, ls + static_cast<LONG>(pos)};
  SendMessageW(rich_hwnd, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&rep));
  SendMessageW(rich_hwnd, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(tag.c_str()));
  applyRichFormattingLines(ls, ls + static_cast<LONG>(tag.size()));
  advanceCaretToNextLine(ls);
}

void LyricEditorOverlay::deleteLineTag()
{
  if (!rich_hwnd)
    return;
  CHARRANGE sel{};
  SendMessageW(rich_hwnd, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&sel));
  LONG ls = 0, le = 0;
  getLineRangeAt(sel.cpMin, ls, le);
  if (le <= ls)
    return;

  std::wstring line(static_cast<size_t>(le - ls) + 1, L'\0');
  TEXTRANGEW tr{{ls, le}, line.data()};
  LRESULT const got = SendMessageW(rich_hwnd, EM_GETTEXTRANGE, 0, reinterpret_cast<LPARAM>(&tr));
  line.resize(static_cast<size_t>(std::max<LRESULT>(0, got)));

  if (!line.empty() && line[0] == L'[')
  {
    size_t const close = line.find(L']', 1);
    if (close != std::wstring::npos)
    {
      std::int64_t dummy = 0;
      bool d3 = false;
      if (detail::parseBracketTimeUs(std::wstring_view(line.data() + 1, close - 1), dummy, d3))
      {
        CHARRANGE del{ls, ls + static_cast<LONG>(close + 1)};
        SendMessageW(rich_hwnd, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&del));
        SendMessageW(rich_hwnd, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(L""));
        applyRichFormattingLines(ls, ls);
        advanceCaretToNextLine(ls);
      }
    }
  }
}

void LyricEditorOverlay::insertWordTag()
{
  if (!rich_hwnd)
    return;
  CHARRANGE sel{};
  SendMessageW(rich_hwnd, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&sel));
  std::wstring const tag = formatCurrentTag(true);
  CHARRANGE ins{sel.cpMin, sel.cpMin};
  SendMessageW(rich_hwnd, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&ins));
  SendMessageW(rich_hwnd, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(tag.c_str()));
  applyRichFormattingLines(sel.cpMin, sel.cpMin + static_cast<LONG>(tag.size()));
}

void LyricEditorOverlay::replaceWordTag()
{
  if (!rich_hwnd)
    return;
  CHARRANGE sel{};
  SendMessageW(rich_hwnd, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&sel));
  LONG ls = 0, le = 0;
  getLineRangeAt(sel.cpMin, ls, le);
  LONG const caret_in_line = std::clamp<LONG>(sel.cpMin - ls, 0, std::max<LONG>(0, le - ls));

  std::wstring line(static_cast<size_t>(std::max<LONG>(0, le - ls)) + 1, L'\0');
  if (le > ls)
  {
    TEXTRANGEW tr{{ls, le}, line.data()};
    LRESULT const got = SendMessageW(rich_hwnd, EM_GETTEXTRANGE, 0, reinterpret_cast<LPARAM>(&tr));
    line.resize(static_cast<size_t>(std::max<LRESULT>(0, got)));
  }
  else
  {
    line.clear();
  }

  // Find word tag containing or immediately preceding/following caret
  LONG rep_b = sel.cpMin;
  LONG rep_e = sel.cpMin;
  for (size_t i = 0; i < line.size(); ++i)
  {
    if (line[i] != L'<')
      continue;
    size_t const close = line.find(L'>', i + 1);
    if (close == std::wstring::npos)
      break;
    std::int64_t dummy = 0;
    bool d3 = false;
    if (detail::parseBracketTimeUs(std::wstring_view(line.data() + i + 1, close - i - 1), dummy, d3))
    {
      LONG const tb = static_cast<LONG>(i);
      LONG const te = static_cast<LONG>(close + 1);
      if (caret_in_line >= tb && caret_in_line <= te)
      {
        rep_b = ls + tb;
        rep_e = ls + te;
        break;
      }
    }
    i = close;
  }

  std::wstring const tag = formatCurrentTag(true);
  CHARRANGE rep{rep_b, rep_e};
  SendMessageW(rich_hwnd, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&rep));
  SendMessageW(rich_hwnd, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(tag.c_str()));
  applyRichFormattingLines(rep_b, rep_b + static_cast<LONG>(tag.size()));
}

void LyricEditorOverlay::deleteWordTag()
{
  if (!rich_hwnd)
    return;
  CHARRANGE sel{};
  SendMessageW(rich_hwnd, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&sel));
  LONG ls = 0, le = 0;
  getLineRangeAt(sel.cpMin, ls, le);
  if (le <= ls)
    return;
  LONG const caret_in_line = std::clamp<LONG>(sel.cpMin - ls, 0, le - ls);

  std::wstring line(static_cast<size_t>(le - ls) + 1, L'\0');
  TEXTRANGEW tr{{ls, le}, line.data()};
  LRESULT const got = SendMessageW(rich_hwnd, EM_GETTEXTRANGE, 0, reinterpret_cast<LPARAM>(&tr));
  line.resize(static_cast<size_t>(std::max<LRESULT>(0, got)));

  for (size_t i = 0; i < line.size(); ++i)
  {
    if (line[i] != L'<')
      continue;
    size_t const close = line.find(L'>', i + 1);
    if (close == std::wstring::npos)
      break;
    std::int64_t dummy = 0;
    bool d3 = false;
    if (detail::parseBracketTimeUs(std::wstring_view(line.data() + i + 1, close - i - 1), dummy, d3))
    {
      LONG const tb = static_cast<LONG>(i);
      LONG const te = static_cast<LONG>(close + 1);
      if (caret_in_line >= tb && caret_in_line <= te)
      {
        CHARRANGE del{ls + tb, ls + te};
        SendMessageW(rich_hwnd, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&del));
        SendMessageW(rich_hwnd, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(L""));
        applyRichFormattingLines(ls + tb, ls + tb);
        return;
      }
    }
    i = close;
  }
}

void LyricEditorOverlay::shiftAllTags(std::int64_t delta_us)
{
  if (!rich_hwnd || delta_us == 0)
    return;
  std::wstring const src = getText();
  std::wstring out;
  out.reserve(src.size() + 32);

  for (size_t i = 0; i < src.size(); ++i)
  {
    if (src[i] == L'[' || src[i] == L'<')
    {
      bool const is_word = (src[i] == L'<');
      wchar_t const close_ch = is_word ? L'>' : L']';
      size_t const close = src.find(close_ch, i + 1);
      if (close != std::wstring::npos && close - i <= 20)
      {
        std::int64_t t_us = 0;
        bool three_digits = false;
        if (detail::parseBracketTimeUs(std::wstring_view(src.data() + i + 1, close - i - 1), t_us, three_digits))
        {
          t_us = std::max<std::int64_t>(0, t_us + delta_us);
          out += detail::formatBracketTime(t_us, is_word, three_digits);
          i = close;
          continue;
        }
      }
    }
    out.push_back(src[i]);
  }

  CHARRANGE all{0, -1};
  SendMessageW(rich_hwnd, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&all));
  SendMessageW(rich_hwnd, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(out.c_str()));
  applyRichFormattingAll();
}

void LyricEditorOverlay::promptShiftAllTags()
{
  if (!overlay_hwnd)
    return;
  if (auto delta_ms = showAdjustLyricsOffsetDialog(overlay_hwnd, app_instance, style.font_family, style.dark_theme))
  {
    if (*delta_ms != 0)
      shiftAllTags(*delta_ms * 1000LL);
  }
}

std::wstring LyricEditorOverlay::expandLrcText(std::wstring_view text)
{
  std::vector<std::wstring> headers;
  struct Entry {
    std::int64_t time_us = 0;
    bool three_digits = false;
    std::wstring body;
    size_t order = 0;
  };
  std::vector<Entry> entries;
  size_t ord = 0;

  size_t start = 0;
  while (start <= text.size())
  {
    size_t end = text.find(L'\n', start);
    if (end == std::wstring_view::npos)
      end = text.size();
    std::wstring_view line = text.substr(start, end - start);
    if (!line.empty() && line.back() == L'\r')
      line.remove_suffix(1);

    std::vector<std::pair<std::int64_t, bool>> tags;
    size_t pos = 0;
    while (pos < line.size() && line[pos] == L'[')
    {
      size_t const close = line.find(L']', pos + 1);
      if (close == std::wstring_view::npos)
        break;
      std::int64_t t_us = 0;
      bool d3 = false;
      if (!detail::parseBracketTimeUs(line.substr(pos + 1, close - pos - 1), t_us, d3))
        break;
      tags.push_back({t_us, d3});
      pos = close + 1;
    }

    if (tags.empty())
    {
      if (!line.empty())
        headers.emplace_back(line);
    }
    else
    {
      std::wstring body(line.substr(pos));
      for (auto const& tg : tags)
        entries.push_back({tg.first, tg.second, body, ord++});
    }

    if (end == text.size())
      break;
    start = end + 1;
  }

  std::stable_sort(entries.begin(), entries.end(), [](Entry const& a, Entry const& b) {
    return a.time_us < b.time_us;
  });

  std::wstring out;
  for (auto const& h : headers)
  {
    out += h;
    out += L"\r\n";
  }
  for (auto const& e : entries)
  {
    out += detail::formatBracketTime(e.time_us, false, e.three_digits);
    out += e.body;
    out += L"\r\n";
  }
  return out;
}

std::wstring LyricEditorOverlay::compressLrcText(std::wstring_view text)
{
  std::wstring const expanded = expandLrcText(text);
  std::vector<std::wstring> headers;
  struct Group {
    std::wstring body;
    std::vector<std::pair<std::int64_t, bool>> tags;
  };
  std::vector<Group> groups;
  std::map<std::wstring, size_t> body_to_idx;

  size_t start = 0;
  while (start <= expanded.size())
  {
    size_t end = expanded.find(L'\n', start);
    if (end == std::wstring::npos)
      end = expanded.size();
    std::wstring_view line(expanded.data() + start, end - start);
    if (!line.empty() && line.back() == L'\r')
      line.remove_suffix(1);

    if (!line.empty() && line[0] == L'[')
    {
      size_t const close = line.find(L']', 1);
      std::int64_t t_us = 0;
      bool d3 = false;
      if (close != std::wstring_view::npos &&
          detail::parseBracketTimeUs(line.substr(1, close - 1), t_us, d3))
      {
        std::wstring body(line.substr(close + 1));
        if (body.empty())
        {
          groups.push_back({body, {{t_us, d3}}});
        }
        else
        {
          auto it = body_to_idx.find(body);
          if (it == body_to_idx.end())
          {
            body_to_idx[body] = groups.size();
            groups.push_back({body, {{t_us, d3}}});
          }
          else
          {
            groups[it->second].tags.push_back({t_us, d3});
          }
        }
      }
      else
      {
        headers.emplace_back(line);
      }
    }
    else if (!line.empty())
    {
      headers.emplace_back(line);
    }

    if (end == expanded.size())
      break;
    start = end + 1;
  }

  std::wstring out;
  for (auto const& h : headers)
  {
    out += h;
    out += L"\r\n";
  }
  for (auto const& g : groups)
  {
    for (auto const& tg : g.tags)
      out += detail::formatBracketTime(tg.first, false, tg.second);
    out += g.body;
    out += L"\r\n";
  }
  return out;
}

void LyricEditorOverlay::expandAllLines()
{
  if (!rich_hwnd)
    return;
  std::wstring const expanded = expandLrcText(getText());
  CHARRANGE all{0, -1};
  SendMessageW(rich_hwnd, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&all));
  SendMessageW(rich_hwnd, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(expanded.c_str()));
  applyRichFormattingAll();
}

void LyricEditorOverlay::compressAllLines()
{
  if (!rich_hwnd)
    return;
  std::wstring const compressed = compressLrcText(getText());
  CHARRANGE all{0, -1};
  SendMessageW(rich_hwnd, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&all));
  SendMessageW(rich_hwnd, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(compressed.c_str()));
  applyRichFormattingAll();
}

bool LyricEditorOverlay::saveDocument(bool force_save_as)
{
  if (!rich_hwnd || !overlay_hwnd)
    return false;

  std::filesystem::path target = current_path;
  if (force_save_as || target.empty())
  {
    wchar_t file_buf[MAX_PATH * 2]{};
    std::filesystem::path init = !target.empty() ? target : suggested_path;
    if (!init.empty())
      wcsncpy_s(file_buf, init.c_str(), _TRUNCATE);

    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = overlay_hwnd;
    ofn.lpstrFilter = L"歌词文件 (*.lrc)\0*.lrc\0文本文件 (*.txt)\0*.txt\0所有文件 (*.*)\0*.*\0";
    ofn.lpstrFile = file_buf;
    ofn.nMaxFile = static_cast<DWORD>(std::size(file_buf));
    ofn.lpstrDefExt = L"lrc";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetSaveFileNameW(&ofn))
      return false;
    target = file_buf;
  }

  std::wstring text = getText();
  if (callbacks.get_save_compress && callbacks.get_save_compress())
    text = compressLrcText(text);

  bool ok = false;
  if (callbacks.on_save_file)
    ok = callbacks.on_save_file(text, target);
  else
    ok = detail::writeUtf8BomFile(target, text);

  if (!ok)
  {
    MessageBoxW(overlay_hwnd, L"保存歌词文件失败。", L"保存歌词", MB_OK | MB_ICONERROR);
    return false;
  }

  current_path = target;
  SendMessageW(rich_hwnd, EM_SETMODIFY, FALSE, 0);
  return true;
}

bool LyricEditorOverlay::openFileIntoEditor()
{
  if (!overlay_hwnd)
    return false;
  wchar_t file_buf[MAX_PATH * 2]{};
  if (!current_path.empty())
    wcsncpy_s(file_buf, current_path.c_str(), _TRUNCATE);

  OPENFILENAMEW ofn{};
  ofn.lStructSize = sizeof(ofn);
  ofn.hwndOwner = overlay_hwnd;
  ofn.lpstrFilter = L"歌词文件 (*.lrc;*.txt)\0*.lrc;*.txt\0所有文件 (*.*)\0*.*\0";
  ofn.lpstrFile = file_buf;
  ofn.nMaxFile = static_cast<DWORD>(std::size(file_buf));
  ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
  if (!GetOpenFileNameW(&ofn))
    return false;

  std::ifstream ifs(std::filesystem::path(file_buf), std::ios::binary);
  if (!ifs.is_open())
  {
    MessageBoxW(overlay_hwnd, L"无法打开选定的歌词文件。", L"打开歌词", MB_OK | MB_ICONERROR);
    return false;
  }
  std::string bytes((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
  auto decoded = tt::core::decodeBytes(bytes, tt::core::TextEncoding::Auto);
  current_path = file_buf;
  setText(decoded.text, false);
  return true;
}

bool LyricEditorOverlay::findInRichEdit(std::wstring const& needle, bool match_case, bool search_down)
{
  if (!rich_hwnd || needle.empty())
    return false;
  CHARRANGE sel{};
  SendMessageW(rich_hwnd, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&sel));

  FINDTEXTEXW ft{};
  ft.lpstrText = needle.c_str();
  WPARAM const flags = (search_down ? FR_DOWN : 0) | (match_case ? FR_MATCHCASE : 0);
  ft.chrg.cpMin = search_down ? sel.cpMax : sel.cpMin;
  ft.chrg.cpMax = search_down ? -1 : 0;

  LRESULT pos = SendMessageW(rich_hwnd, EM_FINDTEXTEXW, flags, reinterpret_cast<LPARAM>(&ft));
  if (pos < 0)
  {
    // Wrap around from start/end
    ft.chrg.cpMin = search_down ? 0 : -1;
    ft.chrg.cpMax = search_down ? -1 : 0;
    pos = SendMessageW(rich_hwnd, EM_FINDTEXTEXW, flags, reinterpret_cast<LPARAM>(&ft));
  }
  if (pos < 0)
    return false;

  SendMessageW(rich_hwnd, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&ft.chrgText));
  SendMessageW(rich_hwnd, EM_SCROLLCARET, 0, 0);
  return true;
}

void LyricEditorOverlay::showFindReplaceDialog(bool replace_mode)
{
  if (!overlay_hwnd || !rich_hwnd)
    return;

  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = detail::findReplaceDlgProc;
  wc.hInstance = app_instance;
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
  wc.lpszClassName = L"TTPlayerLyricFindReplaceDlg";
  RegisterClassExW(&wc);

  int const dpi = tt::win::windowDpi(overlay_hwnd);
  auto px = [dpi](int d) { return MulDiv(d, dpi, 96); };
  int const w = px(380);
  int const h = replace_mode ? px(164) : px(132);

  RECT pr{};
  GetWindowRect(overlay_hwnd, &pr);
  int const x = pr.left + ((pr.right - pr.left) - w) / 2;
  int const y = pr.top + ((pr.bottom - pr.top) - h) / 2;

  HWND dlg = CreateWindowExW(
      WS_EX_DLGMODALFRAME,
      L"TTPlayerLyricFindReplaceDlg",
      replace_mode ? L"替换" : L"查找",
      WS_POPUP | WS_CAPTION | WS_SYSMENU,
      x, y, w, h,
      overlay_hwnd,
      nullptr,
      app_instance,
      nullptr);
  if (!dlg)
    return;

  detail::FindReplaceState st;
  st.dlg = dlg;
  st.replace_mode = replace_mode;
  st.theme.init(style.dark_theme);
  tt::win::applyWindowDarkTitleBar(dlg, style.dark_theme);
  st.out_find = &last_find_text;
  st.out_replace = &last_replace_text;
  st.out_case = &last_match_case;
  st.on_find = [this](std::wstring const& needle, bool mcase) {
    return findInRichEdit(needle, mcase, true);
  };
  st.on_replace = [this](std::wstring const& needle, std::wstring const& rep, bool mcase) {
    CHARRANGE sel{};
    SendMessageW(rich_hwnd, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&sel));
    if (sel.cpMax > sel.cpMin)
    {
      std::wstring cur(static_cast<size_t>(sel.cpMax - sel.cpMin) + 1, L'\0');
      TEXTRANGEW tr{sel, cur.data()};
      LRESULT const got = SendMessageW(rich_hwnd, EM_GETTEXTRANGE, 0, reinterpret_cast<LPARAM>(&tr));
      cur.resize(static_cast<size_t>(std::max<LRESULT>(0, got)));
      bool const eq = mcase ? (cur == needle) : (_wcsicmp(cur.c_str(), needle.c_str()) == 0);
      if (eq)
      {
        SendMessageW(rich_hwnd, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(rep.c_str()));
        return findInRichEdit(needle, mcase, true) || true;
      }
    }
    if (!findInRichEdit(needle, mcase, true))
      return false;
    SendMessageW(rich_hwnd, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(rep.c_str()));
    return true;
  };
  st.on_replace_all = [this](std::wstring const& needle, std::wstring const& rep, bool mcase) {
    CHARRANGE start{0, 0};
    SendMessageW(rich_hwnd, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&start));
    int count = 0;
    FINDTEXTEXW ft{};
    ft.lpstrText = needle.c_str();
    ft.chrg = {0, -1};
    WPARAM const flags = FR_DOWN | (mcase ? FR_MATCHCASE : 0);
    while (SendMessageW(rich_hwnd, EM_FINDTEXTEXW, flags, reinterpret_cast<LPARAM>(&ft)) >= 0)
    {
      SendMessageW(rich_hwnd, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&ft.chrgText));
      SendMessageW(rich_hwnd, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(rep.c_str()));
      ft.chrg.cpMin = ft.chrgText.cpMin + static_cast<LONG>(rep.size());
      ft.chrg.cpMax = -1;
      ++count;
    }
    if (count > 0)
      applyRichFormattingAll();
    return count;
  };

  DWORD const btn_style = WS_CHILD | WS_VISIBLE | WS_TABSTOP | (style.dark_theme ? BS_OWNERDRAW : BS_PUSHBUTTON);
  CreateWindowExW(0, L"STATIC", L"查找内容:", WS_CHILD | WS_VISIBLE, px(12), px(16), px(60), px(18), dlg, nullptr, app_instance, nullptr);
  st.ed_find = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", last_find_text.c_str(), WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, px(76), px(13), px(190), px(22), dlg, nullptr, app_instance, nullptr);
  CreateWindowExW(0, L"BUTTON", L"查找下一个", btn_style | (style.dark_theme ? 0 : BS_DEFPUSHBUTTON), px(276), px(12), px(82), px(24), dlg, reinterpret_cast<HMENU>(detail::kFrBtnFind), app_instance, nullptr);

  int y_cur = 44;
  if (replace_mode)
  {
    CreateWindowExW(0, L"STATIC", L"替换为:", WS_CHILD | WS_VISIBLE, px(12), px(y_cur + 3), px(60), px(18), dlg, nullptr, app_instance, nullptr);
    st.ed_replace = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", last_replace_text.c_str(), WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, px(76), px(y_cur), px(190), px(22), dlg, nullptr, app_instance, nullptr);
    CreateWindowExW(0, L"BUTTON", L"替换", btn_style, px(276), px(y_cur - 1), px(82), px(24), dlg, reinterpret_cast<HMENU>(detail::kFrBtnReplace), app_instance, nullptr);
    CreateWindowExW(0, L"BUTTON", L"全部替换", btn_style, px(276), px(y_cur + 29), px(82), px(24), dlg, reinterpret_cast<HMENU>(detail::kFrBtnReplaceAll), app_instance, nullptr);
    y_cur += 32;
  }

  st.chk_case = CreateWindowExW(0, L"BUTTON", L"区分大小写", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, px(12), px(y_cur + 4), px(120), px(18), dlg, reinterpret_cast<HMENU>(detail::kFrChkCase), app_instance, nullptr);
  if (last_match_case)
    SendMessageW(st.chk_case, BM_SETCHECK, BST_CHECKED, 0);
  CreateWindowExW(0, L"BUTTON", L"关闭", btn_style, px(276), px(replace_mode ? 102 : 44), px(82), px(24), dlg, reinterpret_cast<HMENU>(IDCANCEL), app_instance, nullptr);

  HFONT font = CreateFontW(-MulDiv(9, dpi, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                           DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                           CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
                           detail::firstFontName(style.font_family).c_str());
  EnumChildWindows(
      dlg,
      [](HWND child, LPARAM lp) -> BOOL {
        SendMessageW(child, WM_SETFONT, static_cast<WPARAM>(lp), TRUE);
        return TRUE;
      },
      reinterpret_cast<LPARAM>(font));
  tt::win::applyDarkDialogControls(dlg, st.theme, dpi);
  SetWindowLongPtrW(dlg, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&st));

  EnableWindow(overlay_hwnd, FALSE);
  ShowWindow(dlg, SW_SHOW);
  SetFocus(st.ed_find);

  MSG msg{};
  while (IsWindow(dlg) && GetMessageW(&msg, nullptr, 0, 0) > 0)
  {
    if (!IsDialogMessageW(dlg, &msg))
    {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
  }

  EnableWindow(overlay_hwnd, TRUE);
  SetForegroundWindow(overlay_hwnd);
  if (font)
    DeleteObject(font);
}

void LyricEditorOverlay::showEditorContextMenu(POINT screen_pt)
{
  if (!overlay_hwnd || !rich_hwnd)
    return;

  tt::win::applyAppTheme(style.dark_theme ? 2 : 1);
  HMENU root = CreatePopupMenu();
  if (!root)
    return;

  int const dpi = tt::win::windowDpi(overlay_hwnd);
  int const icon_px = MulDiv(16, dpi, 96);
  auto addItem = [&](HMENU m, UINT id, wchar_t const* text, UINT svg_id = 0, bool checked = false, bool enabled = true) {
    UINT const flags = MF_STRING | (checked ? MF_CHECKED : 0) | (enabled ? MF_ENABLED : MF_GRAYED);
    AppendMenuW(m, flags, id, text);
    if (svg_id != 0 && gfx)
      menu_icons.setMenuItemIcon(m, id, app_instance, *gfx, svg_id, icon_px);
  };

  CHARRANGE sel{};
  SendMessageW(rich_hwnd, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&sel));
  bool const has_sel = (sel.cpMin != sel.cpMax);
  bool const can_paste = (SendMessageW(rich_hwnd, EM_CANPASTE, CF_UNICODETEXT, 0) != FALSE) ||
                         (IsClipboardFormatAvailable(CF_UNICODETEXT) != FALSE);

  addItem(root, detail::EdCmdInsertTag, L"插入标签(&I)\tF9", TT_IDR_SVG_TAG_INSERT);
  addItem(root, detail::EdCmdReplaceTag, L"替换标签(&R)\tF10", TT_IDR_SVG_TAG_REPLACE);
  addItem(root, detail::EdCmdDeleteTag, L"删除标签(&D)\tCtrl+Delete", TT_IDR_SVG_TAG_DELETE);
  AppendMenuW(root, MF_SEPARATOR, 0, nullptr);
  addItem(root, detail::EdCmdInsertWord, L"插入逐字标签\tCtrl+F8");
  addItem(root, detail::EdCmdReplaceWord, L"替换逐字标签\tCtrl+F9");
  addItem(root, detail::EdCmdDeleteWord, L"删除逐字标签\tCtrl+F10");
  addItem(root, detail::EdCmdNewLineToggle, L"修改标签后换行", 0, newline_after_tag);
  AppendMenuW(root, MF_SEPARATOR, 0, nullptr);

  addItem(root, detail::EdCmdCut, L"剪切(&T)\tCtrl+X", TT_IDR_SVG_CUT, false, has_sel);
  addItem(root, detail::EdCmdCopy, L"复制(&C)\tCtrl+C", TT_IDR_SVG_COPY, false, has_sel);
  addItem(root, detail::EdCmdPaste, L"粘贴(&P)\tCtrl+V", TT_IDR_SVG_PASTE, false, can_paste);
  addItem(root, detail::EdCmdSelectAll, L"全选(&A)\tCtrl+A");
  AppendMenuW(root, MF_SEPARATOR, 0, nullptr);

  HMENU time_sub = CreatePopupMenu();
  addItem(time_sub, detail::EdCmdShiftAllEarlier, L"全部提前 0.5 秒");
  addItem(time_sub, detail::EdCmdShiftAllLater, L"全部延后 0.5 秒");
  AppendMenuW(time_sub, MF_SEPARATOR, 0, nullptr);
  addItem(time_sub, detail::EdCmdShiftAllCustom, L"全部调整...");
  AppendMenuW(root, MF_POPUP, reinterpret_cast<UINT_PTR>(time_sub), L"调整时间");

  HMENU arrange_sub = CreatePopupMenu();
  addItem(arrange_sub, detail::EdCmdExpand, L"全部展开(&E)");
  addItem(arrange_sub, detail::EdCmdCompress, L"全部压缩(&C)");
  AppendMenuW(root, MF_POPUP, reinterpret_cast<UINT_PTR>(arrange_sub), L"排列方式");

  AppendMenuW(root, MF_SEPARATOR, 0, nullptr);
  addItem(root, detail::EdCmdReturn, L"返回显示(&B)", TT_IDR_SVG_LYRICS);

  SetForegroundWindow(overlay_hwnd);
  UINT const picked = static_cast<UINT>(TrackPopupMenuEx(
      root, TPM_RETURNCMD | TPM_RIGHTBUTTON, screen_pt.x, screen_pt.y, overlay_hwnd, nullptr));
  DestroyMenu(root);
  if (picked != 0)
    dispatchCommand(picked);
}

} // namespace tt::app
