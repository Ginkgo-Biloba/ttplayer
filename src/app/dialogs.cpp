#include "app/dialogs.hpp"
#include "audio/tag_reader.hpp"
#include "core/fonts.hpp"
#include "core/logger.hpp"
#include "core/text.hpp"
#include "skin_viewer/resource_ids.hpp"
#include "win/dpi.hpp"
#include "win/theme.hpp"
#include "win/wic_decoder.hpp"

#include <commctrl.h>

#include <algorithm>
#include <atomic>
#include <cwctype>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace tt::app {

namespace detail {

std::wstring toLowerStr(std::wstring_view s)
{
  std::wstring out(s);
  for (wchar_t& ch : out)
    ch = static_cast<wchar_t>(std::towlower(ch));
  return out;
}

bool isWin32FontInstalled(HDC hdc, std::wstring const& face)
{
  if (face.empty())
    return false;
  LOGFONTW lf{};
  lf.lfCharSet = DEFAULT_CHARSET;
  wcsncpy_s(lf.lfFaceName, face.c_str(), _TRUNCATE);
  bool found = false;
  EnumFontFamiliesExW(
      hdc, &lf,
      [](LOGFONTW const*, TEXTMETRICW const*, DWORD, LPARAM lp) -> int {
        *reinterpret_cast<bool*>(lp) = true;
        return 0;
      },
      reinterpret_cast<LPARAM>(&found), 0);
  return found;
}

HFONT createDialogFont(int dpi, std::wstring_view font_family = {})
{
  std::vector<std::wstring> const families = tt::core::parseFontFamilyList(font_family);
  std::wstring chosen = tt::core::kDefaultWin32Font;
  if (!families.empty())
  {
    HDC hdc = GetDC(nullptr);
    for (auto const& f : families)
    {
      if (hdc && isWin32FontInstalled(hdc, f))
      {
        chosen = f;
        break;
      }
    }
    if (hdc)
      ReleaseDC(nullptr, hdc);
  }
  return CreateFontW(
      -MulDiv(9, dpi, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
      DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
      CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, chosen.c_str());
}

void setChildrenFont(HWND parent, HFONT font)
{
  EnumChildWindows(
      parent,
      [](HWND child, LPARAM lp) -> BOOL {
        SendMessageW(child, WM_SETFONT, static_cast<WPARAM>(lp), TRUE);
        return TRUE;
      },
      reinterpret_cast<LPARAM>(font));
}

void runModalLoop(HWND dlg, HWND owner, bool const& done_flag)
{
  if (owner)
    EnableWindow(owner, FALSE);
  ShowWindow(dlg, SW_SHOW);

  MSG msg{};
  while (!done_flag && GetMessageW(&msg, nullptr, 0, 0) > 0)
  {
    if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE)
    {
      SendMessageW(dlg, WM_CLOSE, 0, 0);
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
}

// -----------------------------------------------------------------------------
// 1. Find Track Dialog
// -----------------------------------------------------------------------------
struct FindDlgState {
  tt::playlist::Playlist const* pl = nullptr;
  HWND edit = nullptr;
  HWND list = nullptr;
  std::vector<int> matched_indices;
  std::optional<FindTrackResult> result;
  bool done = false;
};

constexpr UINT_PTR kFindCmdLocateOnly = 103;

void refreshFindList(FindDlgState& st)
{
  if (!st.pl || !st.list)
    return;
  int const len = GetWindowTextLengthW(st.edit);
  std::wstring kw(static_cast<size_t>(len + 1), L'\0');
  GetWindowTextW(st.edit, kw.data(), len + 1);
  kw.resize(static_cast<size_t>(len));
  std::wstring const kw_low = toLowerStr(kw);

  SendMessageW(st.list, LB_RESETCONTENT, 0, 0);
  st.matched_indices.clear();

  for (size_t i = 0; i < st.pl->tracks.size(); ++i)
  {
    std::wstring title = st.pl->tracks[i].displayTitle();
    if (kw_low.empty() || toLowerStr(title).find(kw_low) != std::wstring::npos ||
        toLowerStr(st.pl->tracks[i].file.filename().wstring()).find(kw_low) != std::wstring::npos)
    {
      wchar_t buf[32]{};
      swprintf_s(buf, L"%zu. ", i + 1);
      std::wstring line = std::wstring(buf) + title;
      SendMessageW(st.list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(line.c_str()));
      st.matched_indices.push_back(static_cast<int>(i));
    }
  }
  if (!st.matched_indices.empty())
    SendMessageW(st.list, LB_SETSEL, TRUE, 0);
}

std::vector<int> collectSelectedFindIndices(FindDlgState const& st)
{
  std::vector<int> out;
  int const sel_count = static_cast<int>(SendMessageW(st.list, LB_GETSELCOUNT, 0, 0));
  if (sel_count > 0)
  {
    std::vector<int> sel_items(static_cast<size_t>(sel_count));
    SendMessageW(st.list, LB_GETSELITEMS, static_cast<WPARAM>(sel_count), reinterpret_cast<LPARAM>(sel_items.data()));
    for (int idx : sel_items)
    {
      if (idx >= 0 && idx < static_cast<int>(st.matched_indices.size()))
        out.push_back(st.matched_indices[static_cast<size_t>(idx)]);
    }
  }
  else
  {
    out = st.matched_indices;
  }
  return out;
}

LRESULT CALLBACK findDlgProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
  auto* st = reinterpret_cast<FindDlgState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  switch (msg)
  {
    case WM_COMMAND:
      if (!st) break;
      if (LOWORD(wparam) == 101 && HIWORD(wparam) == EN_CHANGE)
      {
        refreshFindList(*st);
        return 0;
      }
      if ((LOWORD(wparam) == 102 && HIWORD(wparam) == LBN_DBLCLK) || LOWORD(wparam) == IDOK)
      {
        auto indices = collectSelectedFindIndices(*st);
        if (!indices.empty())
          st->result = FindTrackResult{std::move(indices), true};
        st->done = true;
        DestroyWindow(hwnd);
        return 0;
      }
      if (LOWORD(wparam) == kFindCmdLocateOnly)
      {
        auto indices = collectSelectedFindIndices(*st);
        if (!indices.empty())
          st->result = FindTrackResult{std::move(indices), false};
        st->done = true;
        DestroyWindow(hwnd);
        return 0;
      }
      if (LOWORD(wparam) == IDCANCEL)
      {
        st->done = true;
        DestroyWindow(hwnd);
        return 0;
      }
      break;
    case WM_CLOSE:
      if (st) st->done = true;
      DestroyWindow(hwnd);
      return 0;
  }
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

// -----------------------------------------------------------------------------
// 2. File Properties Dialog
// -----------------------------------------------------------------------------
struct PropsDlgState {
  tt::playlist::Playlist* playlist = nullptr;
  int current_index = 0;
  tt::audio::TrackMetadata meta;
  tt::audio::TrackMetadata original_meta;

  HWND dlg = nullptr;
  HWND tab = nullptr;
  int current_tab = 0;
  std::vector<HWND> tab_ctrls[2];

  // Tab 0: Properties
  HWND ed_filename = nullptr;
  HWND btn_guess = nullptr;
  HWND ed_source = nullptr;

  HWND ed_title = nullptr;
  HWND ed_artist = nullptr;
  HWND ed_album = nullptr;
  HWND ed_track = nullptr;
  HWND combo_genre = nullptr;
  HWND ed_year = nullptr;
  HWND ed_comment = nullptr;

  HWND ed_fmt_enc = nullptr;
  HWND ed_fmt_ch = nullptr;
  HWND ed_fmt_rate = nullptr;
  HWND ed_fmt_bits = nullptr;
  HWND ed_fmt_bitrate = nullptr;
  HWND ed_fmt_len = nullptr;
  HWND ed_fmt_gain = nullptr;

  HWND combo_mp3_read = nullptr;
  HWND combo_mp3_write = nullptr;
  HWND combo_id3v2_enc = nullptr;
  HWND chk_id3v2_pad = nullptr;

  // Tab 1: Artwork
  HWND cover_box = nullptr;
  HWND lbl_cover_info = nullptr;
  HBITMAP cover_bmp = nullptr;
  int cover_w = 0;
  int cover_h = 0;

  // Bottom bar
  HWND btn_prev = nullptr;
  HWND btn_next = nullptr;
  HWND btn_reread = nullptr;
  HWND btn_save = nullptr;

  bool saved = false;
  bool done = false;
};

constexpr UINT_PTR kPropCmdTab = 400;
constexpr UINT_PTR kPropCmdGuess = 401;
constexpr UINT_PTR kPropCmdAdv = 402;
constexpr UINT_PTR kPropCmdTradSimp = 403;
constexpr UINT_PTR kPropCmdCharset = 404;
constexpr UINT_PTR kPropCmdCase = 405;
constexpr UINT_PTR kPropCmdClear = 406;
constexpr UINT_PTR kPropCmdUndo = 407;
constexpr UINT_PTR kPropCmdCoverAdd = 408;
constexpr UINT_PTR kPropCmdCoverExport = 409;
constexpr UINT_PTR kPropCmdCoverRemove = 410;
constexpr UINT_PTR kPropCmdPrev = 411;
constexpr UINT_PTR kPropCmdNext = 412;
constexpr UINT_PTR kPropCmdReread = 413;
constexpr UINT_PTR kPropCmdSave = 414;
constexpr UINT_PTR kPropCoverBox = 420;

HBITMAP createHBitmapFromDecoded(tt::win::DecodedBitmap const& bmp)
{
  if (bmp.width <= 0 || bmp.height <= 0 || bmp.pixels.empty())
    return nullptr;
  BITMAPINFO bmi{};
  bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bmi.bmiHeader.biWidth = bmp.width;
  bmi.bmiHeader.biHeight = -bmp.height;
  bmi.bmiHeader.biPlanes = 1;
  bmi.bmiHeader.biBitCount = 32;
  bmi.bmiHeader.biCompression = BI_RGB;
  void* bits = nullptr;
  HBITMAP hbmp = CreateDIBSection(nullptr, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
  if (hbmp && bits)
    std::memcpy(bits, bmp.pixels.data(), bmp.pixels.size());
  return hbmp;
}

std::wstring getEditStr(HWND ed)
{
  int const len = GetWindowTextLengthW(ed);
  std::wstring s(static_cast<size_t>(len + 1), L'\0');
  GetWindowTextW(ed, s.data(), len + 1);
  s.resize(static_cast<size_t>(len));
  return s;
}

void showPropsTab(PropsDlgState& st, int tab_idx)
{
  st.current_tab = tab_idx;
  for (int t = 0; t < 2; ++t)
  {
    int const cmd = (t == tab_idx) ? SW_SHOW : SW_HIDE;
    for (HWND h : st.tab_ctrls[t])
      ShowWindow(h, cmd);
  }
  InvalidateRect(st.dlg, nullptr, TRUE);
}

void applyPropsMetaToInputs(PropsDlgState& st)
{
  SetWindowTextW(st.ed_title, st.meta.title.c_str());
  SetWindowTextW(st.ed_artist, st.meta.artist.c_str());
  SetWindowTextW(st.ed_album, st.meta.album.c_str());
  SetWindowTextW(st.ed_track, st.meta.track_number > 0 ? std::to_wstring(st.meta.track_number).c_str() : L"");
  SetWindowTextW(st.combo_genre, st.meta.genre.c_str());
  SetWindowTextW(st.ed_year, st.meta.year > 0 ? std::to_wstring(st.meta.year).c_str() : L"");
  SetWindowTextW(st.ed_comment, st.meta.comment.c_str());
}

void loadPropsCurrentTrack(PropsDlgState& st)
{
  if (!st.playlist || st.playlist->tracks.empty())
    return;
  int const total = static_cast<int>(st.playlist->tracks.size());
  st.current_index = std::clamp(st.current_index, 0, total - 1);
  auto const& track = st.playlist->tracks[static_cast<size_t>(st.current_index)];

  std::wstring title = tt::core::formatString(L"文件属性 (%d/%d)", st.current_index + 1, total);
  SetWindowTextW(st.dlg, title.c_str());

  st.meta = {};
  tt::audio::readTrackMetadata(track.file, st.meta, false);
  st.original_meta = st.meta;

  SetWindowTextW(st.ed_filename, track.file.c_str());
  SetWindowTextW(st.ed_source, L"本地歌曲");
  applyPropsMetaToInputs(st);

  std::wstring ext = track.file.extension().wstring();
  if (!ext.empty() && ext.front() == L'.')
    ext.erase(ext.begin());
  for (wchar_t& ch : ext)
    ch = static_cast<wchar_t>(std::towupper(ch));
  SetWindowTextW(st.ed_fmt_enc, ext.empty() ? L"未知" : ext.c_str());
  SetWindowTextW(st.ed_fmt_ch, st.meta.channels == 1 ? L"单声道" : (st.meta.channels >= 2 ? L"立体声" : L""));
  SetWindowTextW(st.ed_fmt_rate, st.meta.sample_rate > 0 ? tt::core::formatString(L"%d Hz", st.meta.sample_rate).c_str() : L"");
  SetWindowTextW(st.ed_fmt_bits, L"16 Bits");
  SetWindowTextW(st.ed_fmt_bitrate, st.meta.bitrate_kbps > 0 ? tt::core::formatString(L"%d Kbps", st.meta.bitrate_kbps).c_str() : L"");

  tt::audio::TimeUs const dur_us = st.meta.duration_us > 0 ? st.meta.duration_us : track.duration_us;
  if (dur_us > 0)
  {
    int const total_ms = static_cast<int>(dur_us / 1000LL);
    int const secs = total_ms / 1000;
    int const ms = total_ms % 1000;
    SetWindowTextW(st.ed_fmt_len, tt::core::formatString(L"%d:%02d.%03d", secs / 60, secs % 60, ms).c_str());
  }
  else
  {
    SetWindowTextW(st.ed_fmt_len, L"");
  }
  SetWindowTextW(st.ed_fmt_gain, L"");

  bool const is_mp3 = (ext == L"MP3");
  EnableWindow(st.combo_mp3_read, is_mp3);
  EnableWindow(st.combo_mp3_write, is_mp3);
  EnableWindow(st.combo_id3v2_enc, is_mp3);
  EnableWindow(st.chk_id3v2_pad, is_mp3);

  if (st.cover_bmp)
  {
    DeleteObject(st.cover_bmp);
    st.cover_bmp = nullptr;
  }
  st.cover_w = 0;
  st.cover_h = 0;
  if (auto cover = tt::audio::readEmbeddedCover(track.file))
  {
    tt::win::DecodedBitmap decoded;
    if (tt::win::decodeImageFromMemory(cover->data, 0, false, decoded))
    {
      st.cover_bmp = createHBitmapFromDecoded(decoded);
      st.cover_w = decoded.width;
      st.cover_h = decoded.height;
    }
  }
  if (st.cover_bmp)
  {
    std::wstring cinfo = tt::core::formatString(L"%d × %d", st.cover_w, st.cover_h);
    SetWindowTextW(st.lbl_cover_info, cinfo.c_str());
  }
  else
  {
    SetWindowTextW(st.lbl_cover_info, L"无封面");
  }

  EnableWindow(st.btn_prev, st.current_index > 0);
  EnableWindow(st.btn_next, st.current_index + 1 < total);
  if (st.cover_box)
    InvalidateRect(st.cover_box, nullptr, TRUE);
}

LRESULT CALLBACK propsDlgProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
  auto* st = reinterpret_cast<PropsDlgState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  switch (msg)
  {
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
    {
      HDC hdc = reinterpret_cast<HDC>(wparam);
      SetBkMode(hdc, TRANSPARENT);
      return reinterpret_cast<LRESULT>(GetStockObject(WHITE_BRUSH));
    }
    case WM_DRAWITEM:
    {
      auto* dis = reinterpret_cast<DRAWITEMSTRUCT*>(lparam);
      if (st && dis && dis->CtlID == kPropCoverBox)
      {
        FillRect(dis->hDC, &dis->rcItem, static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
        if (st->cover_bmp)
        {
          BITMAP bm{};
          GetObjectW(st->cover_bmp, sizeof(bm), &bm);
          int const box_w = dis->rcItem.right - dis->rcItem.left - 4;
          int const box_h = dis->rcItem.bottom - dis->rcItem.top - 4;
          float const scale = std::min(
              static_cast<float>(box_w) / static_cast<float>(std::max(1, static_cast<int>(bm.bmWidth))),
              static_cast<float>(box_h) / static_cast<float>(std::max(1, static_cast<int>(bm.bmHeight))));
          int const dw = std::max(1, static_cast<int>(bm.bmWidth * scale));
          int const dh = std::max(1, static_cast<int>(bm.bmHeight * scale));
          int const dx = dis->rcItem.left + 2 + (box_w - dw) / 2;
          int const dy = dis->rcItem.top + 2 + (box_h - dh) / 2;

          HDC mem = CreateCompatibleDC(dis->hDC);
          HGDIOBJ old = SelectObject(mem, st->cover_bmp);
          SetStretchBltMode(dis->hDC, HALFTONE);
          StretchBlt(dis->hDC, dx, dy, dw, dh, mem, 0, 0, bm.bmWidth, bm.bmHeight, SRCCOPY);
          SelectObject(mem, old);
          DeleteDC(mem);
        }
        else
        {
          SetBkMode(dis->hDC, TRANSPARENT);
          SetTextColor(dis->hDC, RGB(130, 136, 146));
          RECT trc = dis->rcItem;
          DrawTextW(dis->hDC, L"无封面", -1, &trc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
        return TRUE;
      }
      break;
    }
    case WM_NOTIFY:
      if (st)
      {
        auto* nm = reinterpret_cast<NMHDR*>(lparam);
        if (nm && nm->hwndFrom == st->tab && nm->code == TCN_SELCHANGE)
        {
          int const sel = TabCtrl_GetCurSel(st->tab);
          showPropsTab(*st, sel == 1 ? 1 : 0);
          return 0;
        }
      }
      break;
    case WM_COMMAND:
      if (!st) break;
      switch (LOWORD(wparam))
      {
        case kPropCmdGuess:
        {
          auto const& track = st->playlist->tracks[static_cast<size_t>(st->current_index)];
          std::wstring stem = track.file.stem().wstring();
          size_t dash = stem.find(L" - ");
          if (dash != std::wstring::npos)
          {
            SetWindowTextW(st->ed_artist, stem.substr(0, dash).c_str());
            SetWindowTextW(st->ed_title, stem.substr(dash + 3).c_str());
          }
          else
          {
            SetWindowTextW(st->ed_title, stem.c_str());
          }
          return 0;
        }
        case kPropCmdCase:
        {
          auto titleCase = [](std::wstring s) {
            bool cap_next = true;
            for (wchar_t& ch : s)
            {
              if (std::iswspace(ch))
                cap_next = true;
              else if (cap_next)
              {
                ch = static_cast<wchar_t>(std::towupper(ch));
                cap_next = false;
              }
              else
                ch = static_cast<wchar_t>(std::towlower(ch));
            }
            return s;
          };
          SetWindowTextW(st->ed_title, titleCase(getEditStr(st->ed_title)).c_str());
          SetWindowTextW(st->ed_artist, titleCase(getEditStr(st->ed_artist)).c_str());
          SetWindowTextW(st->ed_album, titleCase(getEditStr(st->ed_album)).c_str());
          return 0;
        }
        case kPropCmdClear:
          SetWindowTextW(st->ed_title, L"");
          SetWindowTextW(st->ed_artist, L"");
          SetWindowTextW(st->ed_album, L"");
          SetWindowTextW(st->ed_track, L"");
          SetWindowTextW(st->combo_genre, L"");
          SetWindowTextW(st->ed_year, L"");
          SetWindowTextW(st->ed_comment, L"");
          return 0;
        case kPropCmdUndo:
          st->meta = st->original_meta;
          applyPropsMetaToInputs(*st);
          return 0;
        case kPropCmdAdv:
        case kPropCmdTradSimp:
        case kPropCmdCharset:
        case kPropCmdCoverAdd:
        case kPropCmdCoverExport:
        case kPropCmdCoverRemove:
          MessageBoxW(hwnd, L"该高级标签/封面编辑功能将在后续版本补全。", L"提示", MB_ICONINFORMATION);
          return 0;
        case kPropCmdPrev:
          if (st->current_index > 0)
          {
            --st->current_index;
            loadPropsCurrentTrack(*st);
          }
          return 0;
        case kPropCmdNext:
          if (st->playlist && st->current_index + 1 < static_cast<int>(st->playlist->tracks.size()))
          {
            ++st->current_index;
            loadPropsCurrentTrack(*st);
          }
          return 0;
        case kPropCmdReread:
          loadPropsCurrentTrack(*st);
          return 0;
        case kPropCmdSave:
        case IDOK:
        {
          if (st->playlist && st->current_index >= 0 &&
              st->current_index < static_cast<int>(st->playlist->tracks.size()))
          {
            auto& track = st->playlist->tracks[static_cast<size_t>(st->current_index)];
            st->meta.title = getEditStr(st->ed_title);
            st->meta.artist = getEditStr(st->ed_artist);
            st->meta.album = getEditStr(st->ed_album);
            st->meta.genre = getEditStr(st->combo_genre);
            st->meta.comment = getEditStr(st->ed_comment);
            st->meta.year = static_cast<std::uint32_t>(_wtoi(getEditStr(st->ed_year).c_str()));
            st->meta.track_number = static_cast<std::uint32_t>(_wtoi(getEditStr(st->ed_track).c_str()));
            if (tt::audio::writeTrackMetadata(track.file, st->meta))
            {
              track.title = st->meta.title;
              track.artist = st->meta.artist;
              track.album = st->meta.album;
              st->original_meta = st->meta;
              st->saved = true;
            }
          }
          return 0;
        }
        case IDCANCEL:
          st->done = true;
          DestroyWindow(hwnd);
          return 0;
      }
      break;
    case WM_CLOSE:
      if (st) st->done = true;
      DestroyWindow(hwnd);
      return 0;
  }
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

// -----------------------------------------------------------------------------
} // namespace detail

std::optional<FindTrackResult> showFindTrackDialog(
    HINSTANCE instance,
    HWND owner,
    tt::playlist::Playlist const& playlist,
    std::wstring_view font_family)
{
  static bool registered = false;
  if (!registered)
  {
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = detail::findDlgProc;
    wc.hInstance = instance;
    wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(TT_IDR_APP_ICON));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"TTPlayerFindTrackDlg";
    RegisterClassExW(&wc);
    registered = true;
  }

  int const dpi = owner ? tt::win::windowDpi(owner) : 96;
  auto px = [dpi](int d) { return MulDiv(d, dpi, 96); };
  int const w = px(380);
  int const h = px(320);
  RECT orc{};
  if (owner) GetWindowRect(owner, &orc);
  int x = owner ? (orc.left + (orc.right - orc.left - w) / 2) : CW_USEDEFAULT;
  int y = owner ? (orc.top + (orc.bottom - orc.top - h) / 2) : CW_USEDEFAULT;
  if (owner)
  {
    HMONITOR mon = MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(mon, &mi))
    {
      x = std::clamp(x, static_cast<int>(mi.rcWork.left), static_cast<int>(std::max<LONG>(mi.rcWork.left, mi.rcWork.right - w)));
      y = std::clamp(y, static_cast<int>(mi.rcWork.top), static_cast<int>(std::max<LONG>(mi.rcWork.top, mi.rcWork.bottom - h)));
    }
  }

  HWND dlg = CreateWindowExW(
      WS_EX_DLGMODALFRAME, L"TTPlayerFindTrackDlg", L"查找曲目",
      WS_POPUP | WS_CAPTION | WS_SYSMENU, x, y, w, h, owner, nullptr, instance, nullptr);
  if (!dlg)
    return std::nullopt;

  detail::FindDlgState st;
  st.pl = &playlist;
  SetWindowLongPtrW(dlg, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&st));

  CreateWindowExW(0, L"STATIC", L"关键字:", WS_CHILD | WS_VISIBLE, px(12), px(14), px(52), px(20), dlg, nullptr, instance, nullptr);
  st.edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, px(68), px(12), px(284), px(20), dlg, reinterpret_cast<HMENU>(101), instance, nullptr);
  st.list = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | LBS_EXTENDEDSEL, px(12), px(42), px(340), px(196), dlg, reinterpret_cast<HMENU>(102), instance, nullptr);
  CreateWindowExW(0, L"BUTTON", L"定位选中", WS_CHILD | WS_VISIBLE | WS_TABSTOP, px(76), px(248), px(88), px(26), dlg, reinterpret_cast<HMENU>(detail::kFindCmdLocateOnly), instance, nullptr);
  CreateWindowExW(0, L"BUTTON", L"定位并播放", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, px(172), px(248), px(94), px(26), dlg, reinterpret_cast<HMENU>(IDOK), instance, nullptr);
  CreateWindowExW(0, L"BUTTON", L"关闭", WS_CHILD | WS_VISIBLE | WS_TABSTOP, px(276), px(248), px(76), px(26), dlg, reinterpret_cast<HMENU>(IDCANCEL), instance, nullptr);

  HFONT font = detail::createDialogFont(dpi, font_family);
  detail::setChildrenFont(dlg, font);
  detail::refreshFindList(st);
  SetFocus(st.edit);
  detail::runModalLoop(dlg, owner, st.done);
  if (font) DeleteObject(font);
  return st.result;
}

bool showFilePropertiesDialog(
    HINSTANCE instance,
    HWND owner,
    tt::playlist::Playlist& playlist,
    int initial_index,
    std::wstring_view font_family)
{
  if (playlist.tracks.empty())
    return false;

  static bool registered = false;
  if (!registered)
  {
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = detail::propsDlgProc;
    wc.hInstance = instance;
    wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(TT_IDR_APP_ICON));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"TTPlayerFilePropsDlg";
    RegisterClassExW(&wc);
    registered = true;
  }

  int const dpi = owner ? tt::win::windowDpi(owner) : 96;
  auto px = [dpi](int d) { return MulDiv(d, dpi, 96); };
  int const w = px(636);
  int const h = px(470);
  RECT orc{};
  if (owner) GetWindowRect(owner, &orc);
  int x = owner ? (orc.left + (orc.right - orc.left - w) / 2) : CW_USEDEFAULT;
  int y = owner ? (orc.top + (orc.bottom - orc.top - h) / 2) : CW_USEDEFAULT;
  if (owner)
  {
    HMONITOR mon = MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(mon, &mi))
    {
      x = std::clamp(x, static_cast<int>(mi.rcWork.left), static_cast<int>(std::max<LONG>(mi.rcWork.left, mi.rcWork.right - w)));
      y = std::clamp(y, static_cast<int>(mi.rcWork.top), static_cast<int>(std::max<LONG>(mi.rcWork.top, mi.rcWork.bottom - h)));
    }
  }

  HWND dlg = CreateWindowExW(
      WS_EX_DLGMODALFRAME, L"TTPlayerFilePropsDlg", L"文件属性",
      WS_POPUP | WS_CAPTION | WS_SYSMENU, x, y, w, h, owner, nullptr, instance, nullptr);
  if (!dlg)
    return false;

  detail::PropsDlgState st;
  st.dlg = dlg;
  st.playlist = &playlist;
  st.current_index = initial_index;
  SetWindowLongPtrW(dlg, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&st));

  st.tab = CreateWindowExW(0, WC_TABCONTROLW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP, px(8), px(6), px(604), px(380), dlg, reinterpret_cast<HMENU>(detail::kPropCmdTab), instance, nullptr);
  TCITEMW tie{};
  tie.mask = TCIF_TEXT;
  tie.pszText = const_cast<LPWSTR>(L"属性");
  TabCtrl_InsertItem(st.tab, 0, &tie);
  tie.pszText = const_cast<LPWSTR>(L"专辑封面");
  TabCtrl_InsertItem(st.tab, 1, &tie);

  auto add0 = [&](HWND hw) { st.tab_ctrls[0].push_back(hw); return hw; };
  auto add1 = [&](HWND hw) { st.tab_ctrls[1].push_back(hw); return hw; };

  // Tab 0 Top row
  add0(CreateWindowExW(0, L"STATIC", L"文件名:", WS_CHILD, px(18), px(40), px(46), px(18), dlg, nullptr, instance, nullptr));
  st.ed_filename = add0(CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | ES_READONLY | ES_AUTOHSCROLL, px(66), px(37), px(208), px(20), dlg, nullptr, instance, nullptr));
  st.btn_guess = add0(CreateWindowExW(0, L"BUTTON", L"从文件名猜测标签...", WS_CHILD | WS_TABSTOP, px(280), px(35), px(136), px(24), dlg, reinterpret_cast<HMENU>(detail::kPropCmdGuess), instance, nullptr));
  add0(CreateWindowExW(0, L"STATIC", L"歌曲来源:", WS_CHILD, px(424), px(40), px(58), px(18), dlg, nullptr, instance, nullptr));
  st.ed_source = add0(CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"本地歌曲", WS_CHILD | ES_READONLY | ES_AUTOHSCROLL, px(484), px(37), px(116), px(20), dlg, nullptr, instance, nullptr));

  // Tab 0 Group: Tags
  add0(CreateWindowExW(0, L"BUTTON", L"标签", WS_CHILD | BS_GROUPBOX, px(18), px(68), px(352), px(228), dlg, nullptr, instance, nullptr));
  add0(CreateWindowExW(0, L"STATIC", L"标题:", WS_CHILD, px(28), px(92), px(46), px(18), dlg, nullptr, instance, nullptr));
  st.ed_title = add0(CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL, px(76), px(89), px(282), px(20), dlg, nullptr, instance, nullptr));

  add0(CreateWindowExW(0, L"STATIC", L"艺术家:", WS_CHILD, px(28), px(120), px(46), px(18), dlg, nullptr, instance, nullptr));
  st.ed_artist = add0(CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL, px(76), px(117), px(282), px(20), dlg, nullptr, instance, nullptr));

  add0(CreateWindowExW(0, L"STATIC", L"专辑:", WS_CHILD, px(28), px(148), px(46), px(18), dlg, nullptr, instance, nullptr));
  st.ed_album = add0(CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL, px(76), px(145), px(180), px(20), dlg, nullptr, instance, nullptr));
  add0(CreateWindowExW(0, L"STATIC", L"音轨:", WS_CHILD, px(264), px(148), px(34), px(18), dlg, nullptr, instance, nullptr));
  st.ed_track = add0(CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_TABSTOP | ES_NUMBER, px(300), px(145), px(58), px(20), dlg, nullptr, instance, nullptr));

  add0(CreateWindowExW(0, L"STATIC", L"流派:", WS_CHILD, px(28), px(176), px(46), px(18), dlg, nullptr, instance, nullptr));
  st.combo_genre = add0(CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWN | WS_TABSTOP | WS_VSCROLL, px(76), px(173), px(180), px(160), dlg, nullptr, instance, nullptr));
  for (wchar_t const* g : {L"Pop", L"Rock", L"Classical", L"Jazz", L"Soundtrack", L"Folk", L"Electronic", L"Acoustic"})
    SendMessageW(st.combo_genre, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(g));
  add0(CreateWindowExW(0, L"STATIC", L"年代:", WS_CHILD, px(264), px(176), px(34), px(18), dlg, nullptr, instance, nullptr));
  st.ed_year = add0(CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_TABSTOP | ES_NUMBER, px(300), px(173), px(58), px(20), dlg, nullptr, instance, nullptr));

  add0(CreateWindowExW(0, L"STATIC", L"备注:", WS_CHILD, px(28), px(204), px(46), px(18), dlg, nullptr, instance, nullptr));
  st.ed_comment = add0(CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_TABSTOP | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL, px(76), px(201), px(282), px(52), dlg, nullptr, instance, nullptr));

  add0(CreateWindowExW(0, L"BUTTON", L"高级", WS_CHILD | WS_TABSTOP, px(28), px(262), px(50), px(22), dlg, reinterpret_cast<HMENU>(detail::kPropCmdAdv), instance, nullptr));
  add0(CreateWindowExW(0, L"BUTTON", L"繁简", WS_CHILD | WS_TABSTOP, px(84), px(262), px(50), px(22), dlg, reinterpret_cast<HMENU>(detail::kPropCmdTradSimp), instance, nullptr));
  add0(CreateWindowExW(0, L"BUTTON", L"编码", WS_CHILD | WS_TABSTOP, px(140), px(262), px(50), px(22), dlg, reinterpret_cast<HMENU>(detail::kPropCmdCharset), instance, nullptr));
  add0(CreateWindowExW(0, L"BUTTON", L"大小写", WS_CHILD | WS_TABSTOP, px(196), px(262), px(54), px(22), dlg, reinterpret_cast<HMENU>(detail::kPropCmdCase), instance, nullptr));
  add0(CreateWindowExW(0, L"BUTTON", L"清除", WS_CHILD | WS_TABSTOP, px(256), px(262), px(48), px(22), dlg, reinterpret_cast<HMENU>(detail::kPropCmdClear), instance, nullptr));
  add0(CreateWindowExW(0, L"BUTTON", L"撤销", WS_CHILD | WS_TABSTOP, px(310), px(262), px(48), px(22), dlg, reinterpret_cast<HMENU>(detail::kPropCmdUndo), instance, nullptr));

  // Tab 0 Group: Format
  add0(CreateWindowExW(0, L"BUTTON", L"格式", WS_CHILD | BS_GROUPBOX, px(378), px(68), px(222), px(228), dlg, nullptr, instance, nullptr));
  auto mkFmtRow = [&](int ry, wchar_t const* label) {
    add0(CreateWindowExW(0, L"STATIC", label, WS_CHILD, px(388), px(ry + 2), px(44), px(18), dlg, nullptr, instance, nullptr));
    return add0(CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | ES_READONLY | ES_AUTOHSCROLL, px(434), px(ry), px(156), px(20), dlg, nullptr, instance, nullptr));
  };
  st.ed_fmt_enc = mkFmtRow(89, L"编码:");
  st.ed_fmt_ch = mkFmtRow(117, L"声道:");
  st.ed_fmt_rate = mkFmtRow(145, L"频率:");
  st.ed_fmt_bits = mkFmtRow(173, L"位元:");
  st.ed_fmt_bitrate = mkFmtRow(201, L"码率:");
  st.ed_fmt_len = mkFmtRow(229, L"长度:");
  st.ed_fmt_gain = mkFmtRow(257, L"增益:");

  // Tab 0 Group: MP3 Tags
  add0(CreateWindowExW(0, L"BUTTON", L"MP3 标签", WS_CHILD | BS_GROUPBOX, px(18), px(304), px(582), px(72), dlg, nullptr, instance, nullptr));
  add0(CreateWindowExW(0, L"STATIC", L"读取类型优先顺序:", WS_CHILD, px(28), px(326), px(112), px(18), dlg, nullptr, instance, nullptr));
  st.combo_mp3_read = add0(CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, px(142), px(322), px(164), px(120), dlg, nullptr, instance, nullptr));
  for (wchar_t const* opt : {L"APEv2 > ID3v2 > ID3v1", L"ID3v2 > APEv2 > ID3v1", L"ID3v1 > ID3v2 > APEv2"})
    SendMessageW(st.combo_mp3_read, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(opt));
  SendMessageW(st.combo_mp3_read, CB_SETCURSEL, 0, 0);

  add0(CreateWindowExW(0, L"STATIC", L"写入类型:", WS_CHILD, px(320), px(326), px(62), px(18), dlg, nullptr, instance, nullptr));
  st.combo_mp3_write = add0(CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, px(386), px(322), px(204), px(120), dlg, nullptr, instance, nullptr));
  for (wchar_t const* opt : {L"ID3v1 & ID3v2", L"ID3v2", L"APEv2", L"ID3v1 & APEv2"})
    SendMessageW(st.combo_mp3_write, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(opt));
  SendMessageW(st.combo_mp3_write, CB_SETCURSEL, 0, 0);

  add0(CreateWindowExW(0, L"STATIC", L"ID3v2 编码类型:", WS_CHILD, px(28), px(352), px(112), px(18), dlg, nullptr, instance, nullptr));
  st.combo_id3v2_enc = add0(CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, px(142), px(349), px(164), px(120), dlg, nullptr, instance, nullptr));
  for (wchar_t const* opt : {L"UTF-8", L"UTF-16", L"ISO-8859-1"})
    SendMessageW(st.combo_id3v2_enc, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(opt));
  SendMessageW(st.combo_id3v2_enc, CB_SETCURSEL, 0, 0);

  st.chk_id3v2_pad = add0(CreateWindowExW(0, L"BUTTON", L"ID3v2 写入时使用填充数据", WS_CHILD | WS_TABSTOP | BS_AUTOCHECKBOX, px(320), px(351), px(240), px(18), dlg, nullptr, instance, nullptr));
  SendMessageW(st.chk_id3v2_pad, BM_SETCHECK, BST_CHECKED, 0);

  // Tab 1: Artwork
  st.cover_box = add1(CreateWindowExW(0, L"STATIC", L"", WS_CHILD | SS_OWNERDRAW, px(20), px(40), px(466), px(334), dlg, reinterpret_cast<HMENU>(detail::kPropCoverBox), instance, nullptr));
  st.lbl_cover_info = add1(CreateWindowExW(0, L"STATIC", L"无封面", WS_CHILD | SS_RIGHT, px(500), px(42), px(96), px(20), dlg, nullptr, instance, nullptr));
  add1(CreateWindowExW(0, L"BUTTON", L"添加", WS_CHILD | WS_TABSTOP, px(500), px(72), px(96), px(26), dlg, reinterpret_cast<HMENU>(detail::kPropCmdCoverAdd), instance, nullptr));
  add1(CreateWindowExW(0, L"BUTTON", L"移除", WS_CHILD | WS_TABSTOP, px(500), px(106), px(96), px(26), dlg, reinterpret_cast<HMENU>(detail::kPropCmdCoverRemove), instance, nullptr));
  add1(CreateWindowExW(0, L"BUTTON", L"导出", WS_CHILD | WS_TABSTOP, px(500), px(140), px(96), px(26), dlg, reinterpret_cast<HMENU>(detail::kPropCmdCoverExport), instance, nullptr));

  // Bottom bar
  st.btn_prev = CreateWindowExW(0, L"BUTTON", L"上一首", WS_CHILD | WS_VISIBLE | WS_TABSTOP, px(8), px(396), px(78), px(26), dlg, reinterpret_cast<HMENU>(detail::kPropCmdPrev), instance, nullptr);
  st.btn_next = CreateWindowExW(0, L"BUTTON", L"下一首", WS_CHILD | WS_VISIBLE | WS_TABSTOP, px(92), px(396), px(78), px(26), dlg, reinterpret_cast<HMENU>(detail::kPropCmdNext), instance, nullptr);
  st.btn_reread = CreateWindowExW(0, L"BUTTON", L"重新读取", WS_CHILD | WS_VISIBLE | WS_TABSTOP, px(340), px(396), px(84), px(26), dlg, reinterpret_cast<HMENU>(detail::kPropCmdReread), instance, nullptr);
  st.btn_save = CreateWindowExW(0, L"BUTTON", L"保存到文件", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, px(430), px(396), px(96), px(26), dlg, reinterpret_cast<HMENU>(detail::kPropCmdSave), instance, nullptr);
  CreateWindowExW(0, L"BUTTON", L"关闭", WS_CHILD | WS_VISIBLE | WS_TABSTOP, px(532), px(396), px(80), px(26), dlg, reinterpret_cast<HMENU>(IDCANCEL), instance, nullptr);

  HFONT font = detail::createDialogFont(dpi, font_family);
  detail::setChildrenFont(dlg, font);
  detail::loadPropsCurrentTrack(st);
  detail::showPropsTab(st, 0);
  detail::runModalLoop(dlg, owner, st.done);
  if (st.cover_bmp) DeleteObject(st.cover_bmp);
  if (font) DeleteObject(font);
  return st.saved;
}

namespace detail {

struct ImportProgressState {
  HWND dlg = nullptr;
  HWND lbl_status = nullptr;
  HWND lbl_path = nullptr;
  HWND prog_bar = nullptr;
  HWND btn_cancel = nullptr;
  HBRUSH dark_bg_brush = nullptr;
  bool dark_mode = false;
  bool done = false;

  std::mutex mtx;
  size_t current = 0;
  size_t total = 0;
  std::wstring current_path;
  std::atomic<bool> canceled{false};
  std::atomic<bool> worker_done{false};
  std::vector<tt::playlist::TrackItem> items;
};

LRESULT CALLBACK importProgressWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
  auto* st = reinterpret_cast<ImportProgressState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  switch (msg)
  {
    case WM_NCCREATE:
    {
      auto const* cs = reinterpret_cast<CREATESTRUCTW const*>(lp);
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
      return TRUE;
    }
    case WM_ERASEBKGND:
      if (st && st->dark_mode && st->dark_bg_brush)
      {
        RECT rc{};
        GetClientRect(hwnd, &rc);
        FillRect(reinterpret_cast<HDC>(wp), &rc, st->dark_bg_brush);
        return TRUE;
      }
      break;
    case WM_CTLCOLORSTATIC:
      if (st && st->dark_mode && st->dark_bg_brush)
      {
        HDC hdc = reinterpret_cast<HDC>(wp);
        SetTextColor(hdc, RGB(230, 230, 230));
        SetBkColor(hdc, RGB(32, 32, 32));
        return reinterpret_cast<LRESULT>(st->dark_bg_brush);
      }
      break;
    case WM_TIMER:
      if (st && wp == 1)
      {
        size_t cur = 0;
        size_t tot = 0;
        std::wstring path_txt;
        {
          std::lock_guard<std::mutex> lk(st->mtx);
          cur = st->current;
          tot = st->total;
          path_txt = st->current_path;
        }
        std::wstring const status_txt = st->canceled.load(std::memory_order_acquire)
            ? L"正在取消，请稍候..."
            : tt::core::formatString(L"正在添加文件 (%zu / %zu)...", cur, tot);
        SetWindowTextW(st->lbl_status, status_txt.c_str());
        SetWindowTextW(st->lbl_path, path_txt.c_str());
        SendMessageW(st->prog_bar, PBM_SETPOS, static_cast<WPARAM>(cur), 0);
        if (st->worker_done.load(std::memory_order_acquire))
        {
          KillTimer(hwnd, 1);
          st->done = true;
          PostMessageW(hwnd, WM_NULL, 0, 0);
        }
        return 0;
      }
      break;
    case WM_COMMAND:
      if (st && LOWORD(wp) == IDCANCEL)
      {
        st->canceled.store(true, std::memory_order_release);
        EnableWindow(st->btn_cancel, FALSE);
        return 0;
      }
      break;
    case WM_CLOSE:
      if (st)
      {
        st->canceled.store(true, std::memory_order_release);
        if (st->btn_cancel)
          EnableWindow(st->btn_cancel, FALSE);
      }
      return 0;
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace detail

bool showImportProgressDialog(
    HWND owner,
    HINSTANCE instance,
    std::wstring const& font_family,
    tt::playlist::PlaylistManager& mgr,
    std::vector<std::filesystem::path> const& files,
    bool probe_metadata,
    std::vector<tt::playlist::TrackItem>& out_items)
{
  out_items.clear();
  if (files.empty())
    return true;

  int const dpi = owner ? tt::win::windowDpi(owner) : 96;
  auto px = [dpi](int v) { return MulDiv(v, dpi, 96); };
  {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = detail::importProgressWndProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"TTPlayerImportProgressDlg";
    RegisterClassExW(&wc);
  }

  detail::ImportProgressState st;
  st.total = files.size();
  st.dark_mode = tt::win::resolveDarkMode(0);
  if (st.dark_mode)
    st.dark_bg_brush = CreateSolidBrush(RGB(32, 32, 32));

  RECT wr{0, 0, px(420), px(124)};
  DWORD const style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
  AdjustWindowRectExForDpi(&wr, style, FALSE, WS_EX_DLGMODALFRAME, static_cast<UINT>(dpi));
  int const w = wr.right - wr.left;
  int const h = wr.bottom - wr.top;
  RECT orc{};
  if (owner) GetWindowRect(owner, &orc);
  int x = owner ? (orc.left + (orc.right - orc.left - w) / 2) : CW_USEDEFAULT;
  int y = owner ? (orc.top + (orc.bottom - orc.top - h) / 2) : CW_USEDEFAULT;
  if (owner)
  {
    HMONITOR mon = MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(mon, &mi))
    {
      x = std::clamp(x, static_cast<int>(mi.rcWork.left), static_cast<int>(std::max<LONG>(mi.rcWork.left, mi.rcWork.right - w)));
      y = std::clamp(y, static_cast<int>(mi.rcWork.top), static_cast<int>(std::max<LONG>(mi.rcWork.top, mi.rcWork.bottom - h)));
    }
  }

  HWND dlg = CreateWindowExW(
      WS_EX_DLGMODALFRAME,
      L"TTPlayerImportProgressDlg",
      L"正在添加文件",
      style,
      x, y,
      w, h,
      owner,
      nullptr,
      instance,
      &st);
  if (!dlg)
  {
    if (st.dark_bg_brush)
      DeleteObject(st.dark_bg_brush);
    return false;
  }
  st.dlg = dlg;
  tt::win::applyWindowDarkTitleBar(dlg, st.dark_mode);

  st.lbl_status = CreateWindowExW(0, L"STATIC", L"正在准备...", WS_CHILD | WS_VISIBLE | SS_LEFTNOWORDWRAP, px(14), px(12), px(392), px(18), dlg, nullptr, instance, nullptr);
  st.lbl_path = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_PATHELLIPSIS, px(14), px(34), px(392), px(18), dlg, nullptr, instance, nullptr);
  st.prog_bar = CreateWindowExW(0, PROGRESS_CLASSW, L"", WS_CHILD | WS_VISIBLE | PBS_SMOOTH, px(14), px(58), px(392), px(18), dlg, nullptr, instance, nullptr);
  SendMessageW(st.prog_bar, PBM_SETRANGE32, 0, static_cast<LPARAM>(files.size()));
  st.btn_cancel = CreateWindowExW(0, L"BUTTON", L"取消", WS_CHILD | WS_VISIBLE | WS_TABSTOP, px(326), px(86), px(80), px(26), dlg, reinterpret_cast<HMENU>(IDCANCEL), instance, nullptr);

  HFONT font = detail::createDialogFont(dpi, font_family);
  detail::setChildrenFont(dlg, font);

  // Pre-allocate track IDs on the calling thread so PlaylistManager stays single-threaded.
  std::vector<std::uint64_t> pre_ids;
  pre_ids.reserve(files.size());
  for (size_t i = 0; i < files.size(); ++i)
    pre_ids.push_back(mgr.allocateTrackId());

  std::thread worker([&]() {
    std::vector<tt::playlist::TrackItem> built;
    built.reserve(files.size());
    std::error_code ec;
    for (size_t i = 0; i < files.size(); ++i)
    {
      if (st.canceled.load(std::memory_order_acquire))
        break;
      std::filesystem::path const& p = files[i];
      {
        std::lock_guard<std::mutex> lk(st.mtx);
        st.current = i + 1;
        st.current_path = p.wstring();
      }
      tt::playlist::TrackItem item;
      item.id = pre_ids[i];
      item.file = p;
      item.available = std::filesystem::exists(p, ec);
      if (probe_metadata && item.available)
      {
        tt::audio::TrackMetadata meta;
        if (tt::audio::readTrackMetadata(p, meta, false))
        {
          item.title = std::move(meta.title);
          item.artist = std::move(meta.artist);
          item.album = std::move(meta.album);
          item.genre = std::move(meta.genre);
          item.comment = std::move(meta.comment);
          item.year = static_cast<int>(meta.year);
          item.track_number = static_cast<int>(meta.track_number);
          item.duration_us = meta.duration_us;
          item.sample_rate = meta.sample_rate;
          item.channels = meta.channels;
          item.bitrate_kbps = meta.bitrate_kbps;
          item.extra_tags = std::move(meta.extra_tags);
        }
        item.info_loaded = true;
      }
      built.push_back(std::move(item));
    }
    st.items = std::move(built);
    st.worker_done.store(true, std::memory_order_release);
  });

  SetTimer(dlg, 1, 50, nullptr);
  detail::runModalLoop(dlg, owner, st.done);
  if (worker.joinable())
    worker.join();
  if (IsWindow(dlg))
    DestroyWindow(dlg);

  out_items = std::move(st.items);
  if (st.dark_bg_brush)
    DeleteObject(st.dark_bg_brush);
  if (font)
    DeleteObject(font);
  return true;
}

} // namespace tt::app
