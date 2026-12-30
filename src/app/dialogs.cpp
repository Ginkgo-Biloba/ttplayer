#include "app/dialogs.hpp"
#include "audio/tag_reader.hpp"
#include "core/fonts.hpp"
#include "core/logger.hpp"
#include "core/text.hpp"
#include "skin_viewer/resource_ids.hpp"
#include "win/dark_dialog.hpp"
#include "win/dpi.hpp"
#include "win/theme.hpp"
#include "win/wic_decoder.hpp"

#include <commctrl.h>
#include <commdlg.h>

#include <algorithm>
#include <atomic>
#include <cwctype>
#include <fstream>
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
// 1. Playlist Find Dialog (Quick Locate + Find Song, Sonic-aligned)
// -----------------------------------------------------------------------------
struct PlaylistFindDlgState {
  PlaylistFindQuery* query = nullptr;
  std::function<bool(PlaylistFindQuery const&, bool)> on_find;
  bool quick = true;
  bool initializing = true;
  bool done = false;
  tt::win::DarkDialogTheme theme;

  HWND ed_title = nullptr;
  HWND ed_artist = nullptr;
  HWND ed_album = nullptr;
  HWND rad_up = nullptr;
  HWND rad_down = nullptr;
  HWND chk_case = nullptr;
  HWND chk_whole = nullptr;
};

constexpr UINT_PTR kPlFindEditTitle = 201;
constexpr UINT_PTR kPlFindEditArtist = 202;
constexpr UINT_PTR kPlFindEditAlbum = 203;
constexpr UINT_PTR kPlFindRadUp = 204;
constexpr UINT_PTR kPlFindRadDown = 205;
constexpr UINT_PTR kPlFindChkCase = 206;
constexpr UINT_PTR kPlFindChkWhole = 207;
constexpr UINT_PTR kPlFindBtnNext = 208;
constexpr UINT_PTR kPlFindBtnAll = 209;

void syncPlaylistFindQuery(PlaylistFindDlgState& st)
{
  if (!st.query)
    return;
  auto readEd = [](HWND h) -> std::wstring {
    if (!h)
      return {};
    int const len = GetWindowTextLengthW(h);
    std::wstring s(static_cast<size_t>(len + 1), L'\0');
    GetWindowTextW(h, s.data(), len + 1);
    s.resize(static_cast<size_t>(len));
    return s;
  };
  st.query->quick = st.quick;
  st.query->title = readEd(st.ed_title);
  if (!st.quick)
  {
    st.query->artist = readEd(st.ed_artist);
    st.query->album = readEd(st.ed_album);
    st.query->search_down = !(st.rad_up && SendMessageW(st.rad_up, BM_GETCHECK, 0, 0) == BST_CHECKED);
    st.query->match_case = (st.chk_case && SendMessageW(st.chk_case, BM_GETCHECK, 0, 0) == BST_CHECKED);
    st.query->whole_word = (st.chk_whole && SendMessageW(st.chk_whole, BM_GETCHECK, 0, 0) == BST_CHECKED);
  }
}

LRESULT CALLBACK playlistFindDlgProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
  auto* st = reinterpret_cast<PlaylistFindDlgState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  if (st)
  {
    LRESULT dark_res = 0;
    if (tt::win::handleDarkDialogMessage(st->theme, hwnd, msg, wparam, lparam, dark_res, st->quick ? IDOK : kPlFindBtnNext))
      return dark_res;
  }
  switch (msg)
  {
    case WM_COMMAND:
      if (!st) break;
      if (st->quick && LOWORD(wparam) == kPlFindEditTitle && HIWORD(wparam) == EN_CHANGE && !st->initializing)
      {
        syncPlaylistFindQuery(*st);
        if (st->on_find && st->query)
          st->on_find(*st->query, true);
        return 0;
      }
      if (LOWORD(wparam) == IDOK || LOWORD(wparam) == kPlFindBtnNext || LOWORD(wparam) == kPlFindBtnAll)
      {
        syncPlaylistFindQuery(*st);
        bool const select_all = st->quick || (LOWORD(wparam) == kPlFindBtnAll);
        if (st->on_find && st->query)
          st->on_find(*st->query, select_all);
        if (st->quick)
        {
          st->done = true;
          DestroyWindow(hwnd);
        }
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
  HWND ed_genre = nullptr;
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
  int* mp3_read_priority = nullptr;

  // Tab 1: Artwork
  HWND cover_box = nullptr;
  HWND lbl_cover_info = nullptr;
  HWND btn_cover_export = nullptr;
  HBITMAP cover_bmp = nullptr;
  std::optional<tt::audio::EmbeddedCover> cover_raw;
  int cover_w = 0;
  int cover_h = 0;

  // Bottom bar
  HWND btn_prev = nullptr;
  HWND btn_next = nullptr;
  HWND btn_reread = nullptr;

  bool refreshed = false;
  bool done = false;
};

constexpr UINT_PTR kPropCmdTab = 400;
constexpr UINT_PTR kPropCmdMp3Read = 401;
constexpr UINT_PTR kPropCmdCoverExport = 409;
constexpr UINT_PTR kPropCmdPrev = 411;
constexpr UINT_PTR kPropCmdNext = 412;
constexpr UINT_PTR kPropCmdReread = 413;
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
  SetWindowTextW(st.ed_genre, st.meta.genre.c_str());
  SetWindowTextW(st.ed_year, st.meta.year > 0 ? std::to_wstring(st.meta.year).c_str() : L"");
  SetWindowTextW(st.ed_comment, st.meta.comment.c_str());
}

void loadPropsCurrentTrack(PropsDlgState& st, bool sync_to_playlist = false)
{
  if (!st.playlist || st.playlist->tracks.empty())
    return;
  int const total = static_cast<int>(st.playlist->tracks.size());
  st.current_index = std::clamp(st.current_index, 0, total - 1);
  auto& track = st.playlist->tracks[static_cast<size_t>(st.current_index)];

  std::wstring title = tt::core::formatString(L"文件属性 (%d/%d)", st.current_index + 1, total);
  SetWindowTextW(st.dlg, title.c_str());

  st.meta = {};
  bool const ok = tt::audio::readTrackMetadata(track.file, st.meta, false);
  if (ok && sync_to_playlist)
  {
    track.title = st.meta.title;
    track.artist = st.meta.artist;
    track.album = st.meta.album;
    track.genre = st.meta.genre;
    track.comment = st.meta.comment;
    track.year = static_cast<int>(st.meta.year);
    track.track_number = static_cast<int>(st.meta.track_number);
    if (st.meta.duration_us > 0) track.duration_us = st.meta.duration_us;
    if (st.meta.sample_rate > 0) track.sample_rate = st.meta.sample_rate;
    if (st.meta.channels > 0) track.channels = st.meta.channels;
    if (st.meta.bitrate_kbps > 0) track.bitrate_kbps = st.meta.bitrate_kbps;
    track.info_loaded = true;
    st.refreshed = true;
  }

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

  if (st.cover_bmp)
  {
    DeleteObject(st.cover_bmp);
    st.cover_bmp = nullptr;
  }
  st.cover_raw.reset();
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
    st.cover_raw = std::move(cover);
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
  if (st.btn_cover_export)
    EnableWindow(st.btn_cover_export, st.cover_raw.has_value() && !st.cover_raw->data.empty());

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
      if (LOWORD(wparam) == kPropCmdMp3Read && HIWORD(wparam) == CBN_SELCHANGE)
      {
        int const sel = std::clamp(static_cast<int>(SendMessageW(st->combo_mp3_read, CB_GETCURSEL, 0, 0)), 0, 1);
        if (st->mp3_read_priority)
          *st->mp3_read_priority = sel;
        tt::audio::setMp3TagReadPriority(sel);
        loadPropsCurrentTrack(*st, true);
        return 0;
      }
      switch (LOWORD(wparam))
      {
        case kPropCmdCoverExport:
        {
          if (!st->cover_raw.has_value() || st->cover_raw->data.empty() || !st->playlist)
            return 0;
          std::wstring mime = st->cover_raw->mime_type;
          for (wchar_t& ch : mime)
            ch = static_cast<wchar_t>(std::towlower(ch));
          wchar_t const* def_ext = L"jpg";
          wchar_t const* filter = L"JPEG 图像 (*.jpg)\0*.jpg\0PNG 图像 (*.png)\0*.png\0所有文件 (*.*)\0*.*\0";
          DWORD filter_idx = 1;
          if (mime.find(L"png") != std::wstring::npos)
          {
            def_ext = L"png";
            filter_idx = 2;
          }
          else if (mime.find(L"bmp") != std::wstring::npos)
          {
            def_ext = L"bmp";
            filter = L"BMP 图像 (*.bmp)\0*.bmp\0所有文件 (*.*)\0*.*\0";
            filter_idx = 1;
          }
          else if (mime.find(L"webp") != std::wstring::npos)
          {
            def_ext = L"webp";
            filter = L"WebP 图像 (*.webp)\0*.webp\0所有文件 (*.*)\0*.*\0";
            filter_idx = 1;
          }

          auto const& track = st->playlist->tracks[static_cast<size_t>(st->current_index)];
          std::wstring default_name = track.file.stem().wstring() + L"." + def_ext;
          wchar_t file_buf[MAX_PATH]{};
          wcsncpy_s(file_buf, default_name.c_str(), _TRUNCATE);

          OPENFILENAMEW ofn{sizeof(ofn)};
          ofn.hwndOwner = hwnd;
          ofn.lpstrFilter = filter;
          ofn.nFilterIndex = filter_idx;
          ofn.lpstrFile = file_buf;
          ofn.nMaxFile = MAX_PATH;
          ofn.lpstrDefExt = def_ext;
          ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
          if (GetSaveFileNameW(&ofn))
          {
            std::ofstream ofs(std::filesystem::path(file_buf), std::ios::binary | std::ios::trunc);
            if (ofs.is_open())
            {
              ofs.write(
                  reinterpret_cast<char const*>(st->cover_raw->data.data()),
                  static_cast<std::streamsize>(st->cover_raw->data.size()));
            }
            else
            {
              MessageBoxW(hwnd, L"导出封面失败，无法写入目标文件。", L"文件属性", MB_OK | MB_ICONERROR);
            }
          }
          return 0;
        }
        case kPropCmdPrev:
          if (st->current_index > 0)
          {
            --st->current_index;
            loadPropsCurrentTrack(*st, false);
          }
          return 0;
        case kPropCmdNext:
          if (st->playlist && st->current_index + 1 < static_cast<int>(st->playlist->tracks.size()))
          {
            ++st->current_index;
            loadPropsCurrentTrack(*st, false);
          }
          return 0;
        case kPropCmdReread:
          loadPropsCurrentTrack(*st, true);
          return 0;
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

void showPlaylistFindDialog(
    HINSTANCE instance,
    HWND owner,
    bool quick,
    PlaylistFindQuery& query,
    std::function<bool(PlaylistFindQuery const& q, bool select_all)> on_find,
    std::wstring_view font_family,
    bool dark_mode)
{
  static bool registered = false;
  if (!registered)
  {
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = detail::playlistFindDlgProc;
    wc.hInstance = instance;
    wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(TT_IDR_APP_ICON));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"TTPlayerPlaylistFindDlg";
    RegisterClassExW(&wc);
    registered = true;
  }

  int const dpi = owner ? tt::win::windowDpi(owner) : 96;
  auto px = [dpi](int d) { return MulDiv(d, dpi, 96); };
  int const w = quick ? px(384) : px(390);
  int const h = quick ? px(108) : px(208);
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
      L"TTPlayerPlaylistFindDlg",
      quick ? L"快速定位文件" : L"查找歌曲",
      WS_POPUP | WS_CAPTION | WS_SYSMENU,
      x, y, w, h,
      owner, nullptr, instance, nullptr);
  if (!dlg)
    return;

  detail::PlaylistFindDlgState st;
  st.query = &query;
  st.on_find = std::move(on_find);
  st.quick = quick;
  st.theme.init(dark_mode);
  tt::win::applyWindowDarkTitleBar(dlg, dark_mode);
  SetWindowLongPtrW(dlg, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&st));

  DWORD const btn_style = WS_CHILD | WS_VISIBLE | WS_TABSTOP | (dark_mode ? BS_OWNERDRAW : BS_PUSHBUTTON);
  if (quick)
  {
    st.ed_title = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", query.title.c_str(), WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, px(12), px(14), px(258), px(22), dlg, reinterpret_cast<HMENU>(detail::kPlFindEditTitle), instance, nullptr);
    CreateWindowExW(0, L"BUTTON", L"标记全部", btn_style | (dark_mode ? 0 : BS_DEFPUSHBUTTON), px(278), px(13), px(82), px(24), dlg, reinterpret_cast<HMENU>(IDOK), instance, nullptr);
    CreateWindowExW(0, L"STATIC", L"提示: 输入关键字即可实时定位匹配曲目", WS_CHILD | WS_VISIBLE, px(12), px(46), px(348), px(18), dlg, nullptr, instance, nullptr);
  }
  else
  {
    CreateWindowExW(0, L"STATIC", L"标题:", WS_CHILD | WS_VISIBLE, px(12), px(16), px(48), px(18), dlg, nullptr, instance, nullptr);
    st.ed_title = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", query.title.c_str(), WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, px(62), px(13), px(208), px(21), dlg, reinterpret_cast<HMENU>(detail::kPlFindEditTitle), instance, nullptr);

    CreateWindowExW(0, L"STATIC", L"艺术家:", WS_CHILD | WS_VISIBLE, px(12), px(44), px(48), px(18), dlg, nullptr, instance, nullptr);
    st.ed_artist = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", query.artist.c_str(), WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, px(62), px(41), px(208), px(21), dlg, reinterpret_cast<HMENU>(detail::kPlFindEditArtist), instance, nullptr);

    CreateWindowExW(0, L"STATIC", L"专辑:", WS_CHILD | WS_VISIBLE, px(12), px(72), px(48), px(18), dlg, nullptr, instance, nullptr);
    st.ed_album = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", query.album.c_str(), WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, px(62), px(69), px(208), px(21), dlg, reinterpret_cast<HMENU>(detail::kPlFindEditAlbum), instance, nullptr);

    st.chk_case = CreateWindowExW(0, L"BUTTON", L"区分大小写", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, px(14), px(104), px(96), px(18), dlg, reinterpret_cast<HMENU>(detail::kPlFindChkCase), instance, nullptr);
    st.chk_whole = CreateWindowExW(0, L"BUTTON", L"全字匹配", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, px(14), px(128), px(96), px(18), dlg, reinterpret_cast<HMENU>(detail::kPlFindChkWhole), instance, nullptr);
    SendMessageW(st.chk_case, BM_SETCHECK, query.match_case ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(st.chk_whole, BM_SETCHECK, query.whole_word ? BST_CHECKED : BST_UNCHECKED, 0);

    CreateWindowExW(0, L"BUTTON", L"方向", WS_CHILD | WS_VISIBLE | BS_GROUPBOX, px(126), px(98), px(144), px(52), dlg, nullptr, instance, nullptr);
    st.rad_up = CreateWindowExW(0, L"BUTTON", L"向上", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTORADIOBUTTON | WS_GROUP, px(140), px(118), px(56), px(18), dlg, reinterpret_cast<HMENU>(detail::kPlFindRadUp), instance, nullptr);
    st.rad_down = CreateWindowExW(0, L"BUTTON", L"向下", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTORADIOBUTTON, px(204), px(118), px(56), px(18), dlg, reinterpret_cast<HMENU>(detail::kPlFindRadDown), instance, nullptr);
    SendMessageW(query.search_down ? st.rad_down : st.rad_up, BM_SETCHECK, BST_CHECKED, 0);

    CreateWindowExW(0, L"BUTTON", L"查找下一个", btn_style | (dark_mode ? 0 : BS_DEFPUSHBUTTON), px(282), px(13), px(84), px(24), dlg, reinterpret_cast<HMENU>(detail::kPlFindBtnNext), instance, nullptr);
    CreateWindowExW(0, L"BUTTON", L"全部查找", btn_style, px(282), px(45), px(84), px(24), dlg, reinterpret_cast<HMENU>(detail::kPlFindBtnAll), instance, nullptr);
    CreateWindowExW(0, L"BUTTON", L"关闭", btn_style, px(282), px(77), px(84), px(24), dlg, reinterpret_cast<HMENU>(IDCANCEL), instance, nullptr);
  }

  HFONT font = detail::createDialogFont(dpi, font_family);
  detail::setChildrenFont(dlg, font);
  tt::win::applyDarkDialogControls(dlg, st.theme, dpi);
  st.initializing = false;
  SendMessageW(st.ed_title, EM_SETSEL, 0, -1);
  SetFocus(st.ed_title);
  if (quick && !query.title.empty() && st.on_find)
    st.on_find(query, true);
  detail::runModalLoop(dlg, owner, st.done);
  if (font) DeleteObject(font);
}

bool showFilePropertiesDialog(
    HINSTANCE instance,
    HWND owner,
    tt::playlist::Playlist& playlist,
    int initial_index,
    std::wstring_view font_family,
    int* mp3_read_priority)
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
  int const h = px(444);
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
  st.mp3_read_priority = mp3_read_priority;
  SetWindowLongPtrW(dlg, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&st));

  st.tab = CreateWindowExW(0, WC_TABCONTROLW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP, px(8), px(6), px(604), px(354), dlg, reinterpret_cast<HMENU>(detail::kPropCmdTab), instance, nullptr);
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
  st.ed_filename = add0(CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | ES_READONLY | ES_AUTOHSCROLL, px(66), px(37), px(350), px(20), dlg, nullptr, instance, nullptr));
  add0(CreateWindowExW(0, L"STATIC", L"歌曲来源:", WS_CHILD, px(424), px(40), px(58), px(18), dlg, nullptr, instance, nullptr));
  st.ed_source = add0(CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"本地歌曲", WS_CHILD | ES_READONLY | ES_AUTOHSCROLL, px(484), px(37), px(116), px(20), dlg, nullptr, instance, nullptr));

  // Tab 0 Group: Tags (read-only)
  add0(CreateWindowExW(0, L"BUTTON", L"标签", WS_CHILD | BS_GROUPBOX, px(18), px(68), px(352), px(222), dlg, nullptr, instance, nullptr));
  add0(CreateWindowExW(0, L"STATIC", L"标题:", WS_CHILD, px(28), px(92), px(46), px(18), dlg, nullptr, instance, nullptr));
  st.ed_title = add0(CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | ES_READONLY | ES_AUTOHSCROLL, px(76), px(89), px(282), px(20), dlg, nullptr, instance, nullptr));

  add0(CreateWindowExW(0, L"STATIC", L"艺术家:", WS_CHILD, px(28), px(120), px(46), px(18), dlg, nullptr, instance, nullptr));
  st.ed_artist = add0(CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | ES_READONLY | ES_AUTOHSCROLL, px(76), px(117), px(282), px(20), dlg, nullptr, instance, nullptr));

  add0(CreateWindowExW(0, L"STATIC", L"专辑:", WS_CHILD, px(28), px(148), px(46), px(18), dlg, nullptr, instance, nullptr));
  st.ed_album = add0(CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | ES_READONLY | ES_AUTOHSCROLL, px(76), px(145), px(180), px(20), dlg, nullptr, instance, nullptr));
  add0(CreateWindowExW(0, L"STATIC", L"音轨:", WS_CHILD, px(264), px(148), px(34), px(18), dlg, nullptr, instance, nullptr));
  st.ed_track = add0(CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | ES_READONLY, px(300), px(145), px(58), px(20), dlg, nullptr, instance, nullptr));

  add0(CreateWindowExW(0, L"STATIC", L"流派:", WS_CHILD, px(28), px(176), px(46), px(18), dlg, nullptr, instance, nullptr));
  st.ed_genre = add0(CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | ES_READONLY | ES_AUTOHSCROLL, px(76), px(173), px(180), px(20), dlg, nullptr, instance, nullptr));
  add0(CreateWindowExW(0, L"STATIC", L"年代:", WS_CHILD, px(264), px(176), px(34), px(18), dlg, nullptr, instance, nullptr));
  st.ed_year = add0(CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | ES_READONLY, px(300), px(173), px(58), px(20), dlg, nullptr, instance, nullptr));

  add0(CreateWindowExW(0, L"STATIC", L"备注:", WS_CHILD, px(28), px(204), px(46), px(18), dlg, nullptr, instance, nullptr));
  st.ed_comment = add0(CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | ES_READONLY | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL, px(76), px(201), px(282), px(76), dlg, nullptr, instance, nullptr));

  // Tab 0 Group: Format
  add0(CreateWindowExW(0, L"BUTTON", L"格式", WS_CHILD | BS_GROUPBOX, px(378), px(68), px(222), px(222), dlg, nullptr, instance, nullptr));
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

  // Tab 0 Group: MP3 Tags (read priority only, live-applied)
  add0(CreateWindowExW(0, L"BUTTON", L"MP3 标签", WS_CHILD | BS_GROUPBOX, px(18), px(298), px(582), px(52), dlg, nullptr, instance, nullptr));
  add0(CreateWindowExW(0, L"STATIC", L"读取类型优先顺序:", WS_CHILD, px(28), px(320), px(112), px(18), dlg, nullptr, instance, nullptr));
  st.combo_mp3_read = add0(CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, px(142), px(316), px(164), px(120), dlg, reinterpret_cast<HMENU>(detail::kPropCmdMp3Read), instance, nullptr));
  for (wchar_t const* opt : {L"APEv2 > ID3v2", L"ID3v2 > APEv2"})
    SendMessageW(st.combo_mp3_read, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(opt));
  int const cur_prio = mp3_read_priority ? std::clamp(*mp3_read_priority, 0, 1) : tt::audio::mp3TagReadPriority();
  SendMessageW(st.combo_mp3_read, CB_SETCURSEL, cur_prio, 0);

  // Tab 1: Artwork (preview + export only)
  st.cover_box = add1(CreateWindowExW(0, L"STATIC", L"", WS_CHILD | SS_OWNERDRAW, px(20), px(40), px(466), px(308), dlg, reinterpret_cast<HMENU>(detail::kPropCoverBox), instance, nullptr));
  st.lbl_cover_info = add1(CreateWindowExW(0, L"STATIC", L"无封面", WS_CHILD | SS_RIGHT, px(500), px(42), px(96), px(20), dlg, nullptr, instance, nullptr));
  st.btn_cover_export = add1(CreateWindowExW(0, L"BUTTON", L"导出...", WS_CHILD | WS_TABSTOP, px(500), px(72), px(96), px(26), dlg, reinterpret_cast<HMENU>(detail::kPropCmdCoverExport), instance, nullptr));

  // Bottom bar
  st.btn_prev = CreateWindowExW(0, L"BUTTON", L"上一首", WS_CHILD | WS_VISIBLE | WS_TABSTOP, px(8), px(370), px(78), px(26), dlg, reinterpret_cast<HMENU>(detail::kPropCmdPrev), instance, nullptr);
  st.btn_next = CreateWindowExW(0, L"BUTTON", L"下一首", WS_CHILD | WS_VISIBLE | WS_TABSTOP, px(92), px(370), px(78), px(26), dlg, reinterpret_cast<HMENU>(detail::kPropCmdNext), instance, nullptr);
  st.btn_reread = CreateWindowExW(0, L"BUTTON", L"重新读取", WS_CHILD | WS_VISIBLE | WS_TABSTOP, px(438), px(370), px(84), px(26), dlg, reinterpret_cast<HMENU>(detail::kPropCmdReread), instance, nullptr);
  CreateWindowExW(0, L"BUTTON", L"关闭", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, px(532), px(370), px(80), px(26), dlg, reinterpret_cast<HMENU>(IDCANCEL), instance, nullptr);

  HFONT font = detail::createDialogFont(dpi, font_family);
  detail::setChildrenFont(dlg, font);
  detail::loadPropsCurrentTrack(st, false);
  detail::showPropsTab(st, 0);
  detail::runModalLoop(dlg, owner, st.done);
  if (st.cover_bmp) DeleteObject(st.cover_bmp);
  if (font) DeleteObject(font);
  return st.refreshed;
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

namespace detail {

struct AdjustOffsetDlgState {
  HWND edit = nullptr;
  bool accepted = false;
  bool done = false;
  tt::win::DarkDialogTheme dark;
  std::int64_t value_ms = 0;
};

LRESULT CALLBACK adjustOffsetDlgProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
  auto* st = reinterpret_cast<AdjustOffsetDlgState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  if (st)
  {
    LRESULT dark_res = 0;
    if (tt::win::handleDarkDialogMessage(st->dark, hwnd, msg, wparam, lparam, dark_res, IDOK))
      return dark_res;
  }
  switch (msg)
  {
    case WM_COMMAND:
      if (!st)
        break;
      if (LOWORD(wparam) == IDOK)
      {
        wchar_t buf[64]{};
        if (st->edit)
          GetWindowTextW(st->edit, buf, static_cast<int>(std::size(buf)));
        wchar_t* end = nullptr;
        long long const val = std::wcstoll(buf, &end, 10);
        if (end == buf)
          st->value_ms = 0;
        else
          st->value_ms = std::clamp<long long>(val, -3600000LL, 3600000LL);
        st->accepted = true;
        st->done = true;
        return 0;
      }
      if (LOWORD(wparam) == IDCANCEL)
      {
        st->accepted = false;
        st->done = true;
        return 0;
      }
      break;
    case WM_CLOSE:
      if (st)
      {
        st->accepted = false;
        st->done = true;
      }
      return 0;
  }
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

} // namespace detail

std::optional<std::int64_t> showAdjustLyricsOffsetDialog(
    HWND owner,
    HINSTANCE instance,
    std::wstring_view font_family,
    bool dark_mode)
{
  static bool registered = false;
  if (!registered)
  {
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = detail::adjustOffsetDlgProc;
    wc.hInstance = instance;
    wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(TT_IDR_APP_ICON));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"TTPlayerAdjustLyricsOffsetDlg";
    RegisterClassExW(&wc);
    registered = true;
  }

  int const dpi = owner ? tt::win::windowDpi(owner) : 96;
  auto px = [dpi](int d) { return MulDiv(d, dpi, 96); };
  int const w = px(300);
  int const h = px(138);
  RECT orc{};
  if (owner)
    GetWindowRect(owner, &orc);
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

  detail::AdjustOffsetDlgState st;
  st.dark.init(dark_mode);

  HWND dlg = CreateWindowExW(
      WS_EX_DLGMODALFRAME,
      L"TTPlayerAdjustLyricsOffsetDlg",
      L"调整歌词",
      WS_POPUP | WS_CAPTION | WS_SYSMENU,
      x, y, w, h,
      owner, nullptr, instance, nullptr);
  if (!dlg)
    return std::nullopt;

  SetWindowLongPtrW(dlg, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&st));
  tt::win::applyWindowDarkTitleBar(dlg, st.dark.enabled);

  CreateWindowExW(0, L"STATIC", L"输入毫秒数（正数延后，负数提前）：", WS_CHILD | WS_VISIBLE,
                  px(14), px(14), px(256), px(18), dlg, nullptr, instance, nullptr);
  st.edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"0",
                            WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                            px(14), px(38), px(256), px(24), dlg, nullptr, instance, nullptr);
  DWORD const btn_style_ok = WS_CHILD | WS_VISIBLE | WS_TABSTOP | (st.dark.enabled ? BS_OWNERDRAW : BS_DEFPUSHBUTTON);
  DWORD const btn_style_cancel = WS_CHILD | WS_VISIBLE | WS_TABSTOP | (st.dark.enabled ? BS_OWNERDRAW : BS_PUSHBUTTON);
  CreateWindowExW(0, L"BUTTON", L"确定", btn_style_ok,
                  px(110), px(70), px(76), px(26), dlg, reinterpret_cast<HMENU>(IDOK), instance, nullptr);
  CreateWindowExW(0, L"BUTTON", L"取消", btn_style_cancel,
                  px(194), px(70), px(76), px(26), dlg, reinterpret_cast<HMENU>(IDCANCEL), instance, nullptr);

  HFONT font = detail::createDialogFont(dpi, font_family);
  detail::setChildrenFont(dlg, font);
  SendMessageW(st.edit, EM_SETSEL, 0, -1);
  SetFocus(st.edit);

  detail::runModalLoop(dlg, owner, st.done);
  if (IsWindow(dlg))
    DestroyWindow(dlg);
  if (font) DeleteObject(font);

  if (!st.accepted || st.value_ms == 0)
    return std::nullopt;
  return st.value_ms;
}

} // namespace tt::app
