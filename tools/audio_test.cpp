#include "audio/bass_engine.hpp"
#include "audio/tag_reader.hpp"
#include "core/fonts.hpp"
#include "core/logger.hpp"
#include "core/text.hpp"
#include "skin_viewer/resource_ids.hpp"
#include "win/dpi.hpp"
#include "win/file_dialog.hpp"

#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

namespace tt::audio_test {

constexpr int kIdOpen = 1001;
constexpr int kIdPlayPause = 1002;
constexpr int kIdStop = 1003;
constexpr int kIdMute = 1004;
constexpr int kIdSeek = 1005;
constexpr int kIdVolume = 1006;
constexpr int kIdRate = 1007;
constexpr int kIdDevice = 1008;
constexpr int kIdEqToggle = 1009;
constexpr int kIdEqBass = 1010;
constexpr int kIdEqFlat = 1011;
constexpr int kIdEqBandBase = 1100; // 1100..1109
constexpr UINT_PTR kTimerId = 1;

struct AppState {
  HINSTANCE instance = nullptr;
  HWND hwnd = nullptr;
  HFONT ui_font = nullptr;

  HWND lbl_file = nullptr;
  HWND lbl_meta = nullptr;
  HWND lbl_time = nullptr;
  HWND track_seek = nullptr;
  HWND btn_open = nullptr;
  HWND btn_play_pause = nullptr;
  HWND btn_stop = nullptr;
  HWND btn_mute = nullptr;
  HWND lbl_vol = nullptr;
  HWND track_vol = nullptr;
  HWND lbl_rate = nullptr;
  HWND combo_rate = nullptr;
  HWND lbl_device = nullptr;
  HWND combo_device = nullptr;
  HWND chk_eq = nullptr;
  HWND btn_eq_bass = nullptr;
  HWND btn_eq_flat = nullptr;
  HWND eq_sliders[tt::audio::kEqBandCount]{};
  HWND eq_labels[tt::audio::kEqBandCount]{};
  HWND lbl_spec = nullptr;

  RECT spec_rect{};

  tt::audio::BassEngine engine;
  std::vector<tt::audio::AudioDeviceInfo> devices;
  std::filesystem::path current_file;
  tt::audio::TrackMetadata current_meta;
  std::uint64_t next_track_id = 1;
  bool seeking_drag = false;
  std::wstring last_time_str;
  std::wstring last_play_btn_str;
  std::vector<float> spectrum;
};

AppState g_app;

int dipToPx(int dip, int dpi)
{
  return MulDiv(dip, dpi, 96);
}

std::wstring formatTime(tt::audio::TimeUs us)
{
  if (us < 0)
    us = 0;
  int const total_sec = static_cast<int>(us / 1000000LL);
  int const mins = total_sec / 60;
  int const secs = total_sec % 60;
  wchar_t buf[32]{};
  swprintf_s(buf, L"%02d:%02d", mins, secs);
  return buf;
}

void updateUiFont(int dpi)
{
  if (g_app.ui_font)
  {
    DeleteObject(g_app.ui_font);
    g_app.ui_font = nullptr;
  }
  int const h = -MulDiv(9, dpi, 72);
  g_app.ui_font = CreateFontW(
      h, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
      DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
      CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, tt::core::kDefaultWin32Font);
}

void applyFontToChildren(HWND parent, HFONT font)
{
  EnumChildWindows(
      parent,
      [](HWND child, LPARAM lp) -> BOOL {
        SendMessageW(child, WM_SETFONT, static_cast<WPARAM>(lp), TRUE);
        return TRUE;
      },
      reinterpret_cast<LPARAM>(font));
}

void layoutControls(HWND hwnd)
{
  if (!hwnd || !g_app.lbl_file)
    return;

  RECT rc{};
  GetClientRect(hwnd, &rc);
  int const cw = std::max(300, static_cast<int>(rc.right - rc.left));
  int const ch = std::max(240, static_cast<int>(rc.bottom - rc.top));
  int const dpi = tt::win::windowDpi(hwnd);
  auto px = [dpi](int dip) { return dipToPx(dip, dpi); };

  int const m = px(14);
  int const gap = px(8);
  int const full_w = std::max(px(200), cw - m * 2);

  int y = m;
  MoveWindow(g_app.lbl_file, m, y, full_w, px(20), TRUE);
  y += px(24);
  MoveWindow(g_app.lbl_meta, m, y, full_w, px(20), TRUE);
  y += px(26);

  int const time_w = px(108);
  MoveWindow(g_app.track_seek, m - px(4), y, std::max(px(100), full_w - time_w - gap + px(4)), px(28), TRUE);
  MoveWindow(g_app.lbl_time, m + full_w - time_w, y + px(4), time_w, px(20), TRUE);
  y += px(36);

  int x = m;
  int const btn_h = px(28);
  MoveWindow(g_app.btn_open, x, y, px(92), btn_h, TRUE); x += px(92) + gap;
  MoveWindow(g_app.btn_play_pause, x, y, px(68), btn_h, TRUE); x += px(68) + gap;
  MoveWindow(g_app.btn_stop, x, y, px(68), btn_h, TRUE); x += px(68) + gap;
  MoveWindow(g_app.btn_mute, x, y, px(62), btn_h, TRUE); x += px(62) + px(14);
  MoveWindow(g_app.lbl_vol, x, y + px(5), px(38), px(20), TRUE); x += px(40);
  int const vol_w = std::max(px(80), m + full_w - x);
  MoveWindow(g_app.track_vol, x, y, vol_w, btn_h, TRUE);
  y += btn_h + px(12);

  x = m;
  int const row_h = px(24);
  MoveWindow(g_app.lbl_rate, x, y + px(4), px(40), px(20), TRUE); x += px(44);
  MoveWindow(g_app.combo_rate, x, y, px(84), px(180), TRUE); x += px(84) + px(14);
  MoveWindow(g_app.lbl_device, x, y + px(4), px(66), px(20), TRUE); x += px(70);
  int const dev_w = std::max(px(120), m + full_w - x);
  MoveWindow(g_app.combo_device, x, y, dev_w, px(200), TRUE);
  y += row_h + px(14);

  x = m;
  MoveWindow(g_app.chk_eq, x, y + px(2), px(128), px(22), TRUE); x += px(136);
  MoveWindow(g_app.btn_eq_bass, x, y, px(148), px(26), TRUE); x += px(148) + gap;
  MoveWindow(g_app.btn_eq_flat, x, y, px(96), px(26), TRUE);
  y += px(32);

  int const band_w = std::max(px(36), full_w / tt::audio::kEqBandCount);
  int const eq_h = px(92);
  for (int i = 0; i < tt::audio::kEqBandCount; ++i)
  {
    int const bx = m + i * band_w;
    MoveWindow(g_app.eq_sliders[i], bx + (band_w - px(28)) / 2, y, px(28), eq_h, TRUE);
    MoveWindow(g_app.eq_labels[i], bx, y + eq_h + px(2), band_w, px(16), TRUE);
  }
  y += eq_h + px(22);

  MoveWindow(g_app.lbl_spec, m, y, full_w, px(18), TRUE);
  y += px(22);

  g_app.spec_rect = RECT{m, y, m + full_w, std::max(y + px(40), ch - m)};
  InvalidateRect(hwnd, nullptr, TRUE);
}

void openAudioFile(std::filesystem::path const& path)
{
  g_app.current_file = path;
  tt::audio::readTrackMetadata(path, g_app.current_meta, false);

  std::wstring title = tt::audio::formatDisplayTitle(path, g_app.current_meta);
  SetWindowTextW(g_app.lbl_file, (L"文件: " + title + L"  (" + path.filename().wstring() + L")").c_str());

  std::wstring info = tt::core::formatString(
      L"采样率: %d Hz | 声道: %d | 比特率: %d kbps | 专辑: %ls",
      g_app.current_meta.sample_rate,
      g_app.current_meta.channels,
      g_app.current_meta.bitrate_kbps,
      g_app.current_meta.album.empty() ? L"-" : g_app.current_meta.album.c_str());
  SetWindowTextW(g_app.lbl_meta, info.c_str());

  tt::audio::TrackRef ref;
  ref.id = g_app.next_track_id++;
  ref.file = path;
  g_app.engine.open(ref, true);
}

void refreshTimer()
{
  auto const snap = g_app.engine.snapshot();
  std::wstring const play_label = (snap.state == tt::audio::AudioState::Playing) ? L"暂停" : L"播放";
  if (play_label != g_app.last_play_btn_str)
  {
    g_app.last_play_btn_str = play_label;
    SetWindowTextW(g_app.btn_play_pause, play_label.c_str());
  }

  tt::audio::TimeUs const dur = snap.duration_us.value_or(g_app.current_meta.duration_us);
  tt::audio::TimeUs const pos = snap.audible_us;

  if (!g_app.seeking_drag)
  {
    std::wstring time_str = formatTime(pos) + L" / " + formatTime(dur);
    if (time_str != g_app.last_time_str)
    {
      g_app.last_time_str = time_str;
      SetWindowTextW(g_app.lbl_time, time_str.c_str());
    }
    int slider_pos = 0;
    if (dur > 0)
      slider_pos = static_cast<int>(std::clamp(pos * 1000LL / dur, 0LL, 1000LL));
    if (SendMessageW(g_app.track_seek, TBM_GETPOS, 0, 0) != slider_pos)
      SendMessageW(g_app.track_seek, TBM_SETPOS, TRUE, slider_pos);
  }

  g_app.engine.getSpectrum(g_app.spectrum, 32);
  InvalidateRect(g_app.hwnd, &g_app.spec_rect, FALSE);
}

int calcTrackbarPosFromX(HWND hwnd, int x)
{
  RECT ch{};
  RECT th{};
  SendMessageW(hwnd, TBM_GETCHANNELRECT, 0, reinterpret_cast<LPARAM>(&ch));
  SendMessageW(hwnd, TBM_GETTHUMBRECT, 0, reinterpret_cast<LPARAM>(&th));
  int const thumb_w = std::max(0, static_cast<int>(th.right - th.left));
  int const eff_left = ch.left + thumb_w / 2;
  int const eff_right = ch.right - thumb_w / 2;
  int const min_v = static_cast<int>(SendMessageW(hwnd, TBM_GETRANGEMIN, 0, 0));
  int const max_v = static_cast<int>(SendMessageW(hwnd, TBM_GETRANGEMAX, 0, 0));
  int const span = std::max(1, eff_right - eff_left);
  double const ratio = std::clamp(static_cast<double>(x - eff_left) / static_cast<double>(span), 0.0, 1.0);
  return min_v + static_cast<int>(std::lround(ratio * static_cast<double>(max_v - min_v)));
}

LRESULT CALLBACK trackbarJumpProc(
    HWND hwnd,
    UINT msg,
    WPARAM wparam,
    LPARAM lparam,
    UINT_PTR /*uid*/,
    DWORD_PTR /*ref*/)
{
  if (msg == WM_LBUTTONDOWN)
  {
    SetFocus(hwnd);
    SetCapture(hwnd);
    int const pos = calcTrackbarPosFromX(hwnd, static_cast<short>(LOWORD(lparam)));
    SendMessageW(hwnd, TBM_SETPOS, TRUE, pos);
    if (hwnd == g_app.track_seek)
      g_app.seeking_drag = true;
    SendMessageW(GetParent(hwnd), WM_HSCROLL, MAKEWPARAM(TB_THUMBTRACK, pos), reinterpret_cast<LPARAM>(hwnd));
    return 0;
  }
  if (msg == WM_MOUSEMOVE && GetCapture() == hwnd)
  {
    int const pos = calcTrackbarPosFromX(hwnd, static_cast<short>(LOWORD(lparam)));
    SendMessageW(hwnd, TBM_SETPOS, TRUE, pos);
    SendMessageW(GetParent(hwnd), WM_HSCROLL, MAKEWPARAM(TB_THUMBTRACK, pos), reinterpret_cast<LPARAM>(hwnd));
    return 0;
  }
  if (msg == WM_LBUTTONUP && GetCapture() == hwnd)
  {
    int const pos = calcTrackbarPosFromX(hwnd, static_cast<short>(LOWORD(lparam)));
    SendMessageW(hwnd, TBM_SETPOS, TRUE, pos);
    ReleaseCapture();
    SendMessageW(GetParent(hwnd), WM_HSCROLL, MAKEWPARAM(TB_ENDTRACK, pos), reinterpret_cast<LPARAM>(hwnd));
    return 0;
  }
  return DefSubclassProc(hwnd, msg, wparam, lparam);
}

void createControls(HWND hwnd)
{
  int const dpi = tt::win::windowDpi(hwnd);
  updateUiFont(dpi);

  g_app.lbl_file = CreateWindowExW(0, L"STATIC", L"文件: (点击「打开文件...」或直接拖入 mp3 / m4a / ogg / flac / ape / wav)", WS_CHILD | WS_VISIBLE | SS_PATHELLIPSIS, 0, 0, 10, 10, hwnd, nullptr, g_app.instance, nullptr);
  g_app.lbl_meta = CreateWindowExW(0, L"STATIC", L"采样率: - | 声道: - | 比特率: -", WS_CHILD | WS_VISIBLE | SS_ENDELLIPSIS, 0, 0, 10, 10, hwnd, nullptr, g_app.instance, nullptr);

  g_app.track_seek = CreateWindowExW(0, TRACKBAR_CLASSW, L"", WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_NOTICKS, 0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdSeek)), g_app.instance, nullptr);
  SendMessageW(g_app.track_seek, TBM_SETRANGE, TRUE, MAKELPARAM(0, 1000));
  SetWindowSubclass(g_app.track_seek, trackbarJumpProc, 1, 0);

  g_app.lbl_time = CreateWindowExW(0, L"STATIC", L"00:00 / 00:00", WS_CHILD | WS_VISIBLE | SS_RIGHT, 0, 0, 10, 10, hwnd, nullptr, g_app.instance, nullptr);

  g_app.btn_open = CreateWindowExW(0, L"BUTTON", L"打开文件...", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdOpen)), g_app.instance, nullptr);
  g_app.btn_play_pause = CreateWindowExW(0, L"BUTTON", L"播放", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdPlayPause)), g_app.instance, nullptr);
  g_app.btn_stop = CreateWindowExW(0, L"BUTTON", L"停止", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdStop)), g_app.instance, nullptr);
  g_app.btn_mute = CreateWindowExW(0, L"BUTTON", L"静音", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | BS_PUSHLIKE, 0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdMute)), g_app.instance, nullptr);

  g_app.lbl_vol = CreateWindowExW(0, L"STATIC", L"音量:", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, hwnd, nullptr, g_app.instance, nullptr);
  g_app.track_vol = CreateWindowExW(0, TRACKBAR_CLASSW, L"", WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_NOTICKS, 0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdVolume)), g_app.instance, nullptr);
  SendMessageW(g_app.track_vol, TBM_SETRANGE, TRUE, MAKELPARAM(0, 100));
  SendMessageW(g_app.track_vol, TBM_SETPOS, TRUE, 80);
  SetWindowSubclass(g_app.track_vol, trackbarJumpProc, 2, 0);

  g_app.lbl_rate = CreateWindowExW(0, L"STATIC", L"倍速:", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, hwnd, nullptr, g_app.instance, nullptr);
  g_app.combo_rate = CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST, 0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdRate)), g_app.instance, nullptr);
  for (wchar_t const* r : {L"0.5x", L"0.75x", L"1.0x", L"1.25x", L"1.5x", L"2.0x"})
    SendMessageW(g_app.combo_rate, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(r));
  SendMessageW(g_app.combo_rate, CB_SETCURSEL, 2, 0);

  g_app.lbl_device = CreateWindowExW(0, L"STATIC", L"输出设备:", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, hwnd, nullptr, g_app.instance, nullptr);
  g_app.combo_device = CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST, 0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdDevice)), g_app.instance, nullptr);

  g_app.devices = g_app.engine.enumerateDevices(tt::audio::OutputMode::Shared);
  for (auto const& d : g_app.devices)
    SendMessageW(g_app.combo_device, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(d.name.c_str()));
  if (!g_app.devices.empty())
    SendMessageW(g_app.combo_device, CB_SETCURSEL, 0, 0);

  g_app.chk_eq = CreateWindowExW(0, L"BUTTON", L"启用 10 段 EQ", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdEqToggle)), g_app.instance, nullptr);
  g_app.btn_eq_bass = CreateWindowExW(0, L"BUTTON", L"重低音+人声测试", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdEqBass)), g_app.instance, nullptr);
  g_app.btn_eq_flat = CreateWindowExW(0, L"BUTTON", L"平坦归零", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdEqFlat)), g_app.instance, nullptr);

  static wchar_t const* const kBandNames[tt::audio::kEqBandCount] = {
      L"31", L"62", L"125", L"250", L"500", L"1k", L"2k", L"4k", L"8k", L"16k"};
  for (int i = 0; i < tt::audio::kEqBandCount; ++i)
  {
    g_app.eq_sliders[i] = CreateWindowExW(
        0, TRACKBAR_CLASSW, L"",
        WS_CHILD | WS_VISIBLE | TBS_VERT | TBS_NOTICKS,
        0, 0, 10, 10, hwnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdEqBandBase + i)),
        g_app.instance, nullptr);
    SendMessageW(g_app.eq_sliders[i], TBM_SETRANGE, TRUE, MAKELPARAM(0, 30));
    SendMessageW(g_app.eq_sliders[i], TBM_SETPOS, TRUE, 15);
    g_app.eq_labels[i] = CreateWindowExW(
        0, L"STATIC", kBandNames[i],
        WS_CHILD | WS_VISIBLE | SS_CENTER,
        0, 0, 10, 10, hwnd, nullptr, g_app.instance, nullptr);
  }

  g_app.lbl_spec = CreateWindowExW(0, L"STATIC", L"实时频谱预览 (20Hz - 20kHz):", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, hwnd, nullptr, g_app.instance, nullptr);

  applyFontToChildren(hwnd, g_app.ui_font);
  layoutControls(hwnd);
}

LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
  switch (msg)
  {
    case WM_CREATE:
      DragAcceptFiles(hwnd, TRUE);
      createControls(hwnd);
      SetTimer(hwnd, kTimerId, 33, nullptr);
      return 0;

    case WM_SIZE:
      layoutControls(hwnd);
      return 0;

    case WM_DPICHANGED:
    {
      int const dpi = HIWORD(wparam);
      updateUiFont(dpi);
      applyFontToChildren(hwnd, g_app.ui_font);
      RECT const* suggested = reinterpret_cast<RECT const*>(lparam);
      if (suggested)
      {
        SetWindowPos(
            hwnd, nullptr,
            suggested->left, suggested->top,
            suggested->right - suggested->left,
            suggested->bottom - suggested->top,
            SWP_NOZORDER | SWP_NOACTIVATE);
      }
      layoutControls(hwnd);
      return 0;
    }

    case WM_GETMINMAXINFO:
    {
      auto* mmi = reinterpret_cast<MINMAXINFO*>(lparam);
      int const dpi = hwnd ? tt::win::windowDpi(hwnd) : 96;
      mmi->ptMinTrackSize.x = dipToPx(560, dpi);
      mmi->ptMinTrackSize.y = dipToPx(470, dpi);
      return 0;
    }

    case WM_DROPFILES:
    {
      HDROP hdrop = reinterpret_cast<HDROP>(wparam);
      wchar_t buf[MAX_PATH]{};
      if (DragQueryFileW(hdrop, 0, buf, MAX_PATH) > 0)
        openAudioFile(buf);
      DragFinish(hdrop);
      return 0;
    }

    case WM_TIMER:
      if (wparam == kTimerId)
        refreshTimer();
      return 0;

    case WM_VSCROLL:
    {
      HWND src = reinterpret_cast<HWND>(lparam);
      for (int i = 0; i < tt::audio::kEqBandCount; ++i)
      {
        if (src == g_app.eq_sliders[i])
        {
          int const pos = static_cast<int>(SendMessageW(src, TBM_GETPOS, 0, 0));
          auto eq = g_app.engine.eqSettings();
          eq.enabled = true;
          SendMessageW(g_app.chk_eq, BM_SETCHECK, BST_CHECKED, 0);
          eq.bands_db[i] = static_cast<float>(15 - pos);
          g_app.engine.setEq(eq);
          break;
        }
      }
      return 0;
    }

    case WM_HSCROLL:
    {
      HWND src = reinterpret_cast<HWND>(lparam);
      if (src == g_app.track_vol)
      {
        int const pos = static_cast<int>(SendMessageW(g_app.track_vol, TBM_GETPOS, 0, 0));
        g_app.engine.setVolume(static_cast<float>(pos) / 100.0f);
      }
      else if (src == g_app.track_seek)
      {
        WORD const code = LOWORD(wparam);
        if (code == TB_THUMBTRACK || code == TB_PAGEUP || code == TB_PAGEDOWN || code == TB_LINEUP || code == TB_LINEDOWN)
        {
          g_app.seeking_drag = true;
          int const pos = static_cast<int>(SendMessageW(g_app.track_seek, TBM_GETPOS, 0, 0));
          auto const snap = g_app.engine.snapshot();
          tt::audio::TimeUs const dur = snap.duration_us.value_or(g_app.current_meta.duration_us);
          tt::audio::TimeUs const target = dur * pos / 1000LL;
          SetWindowTextW(g_app.lbl_time, (formatTime(target) + L" / " + formatTime(dur)).c_str());
        }
        if (code == TB_THUMBPOSITION || code == TB_ENDTRACK)
        {
          int const pos = static_cast<int>(SendMessageW(g_app.track_seek, TBM_GETPOS, 0, 0));
          auto const snap = g_app.engine.snapshot();
          tt::audio::TimeUs const dur = snap.duration_us.value_or(g_app.current_meta.duration_us);
          g_app.engine.seek(dur * pos / 1000LL);
          g_app.seeking_drag = false;
        }
      }
      return 0;
    }

    case WM_COMMAND:
    {
      int const id = LOWORD(wparam);
      int const code = HIWORD(wparam);
      if (id == kIdOpen)
      {
        auto files = tt::win::openAudioFilesDialog(hwnd, false);
        if (!files.empty())
          openAudioFile(files.front());
      }
      else if (id == kIdPlayPause)
      {
        auto const snap = g_app.engine.snapshot();
        if (snap.state == tt::audio::AudioState::Playing)
          g_app.engine.pause();
        else if (snap.state == tt::audio::AudioState::Paused)
          g_app.engine.resume();
        else if (!g_app.current_file.empty())
          openAudioFile(g_app.current_file);
      }
      else if (id == kIdStop)
      {
        g_app.engine.stop();
      }
      else if (id == kIdMute)
      {
        bool const muted = (SendMessageW(g_app.btn_mute, BM_GETCHECK, 0, 0) == BST_CHECKED);
        g_app.engine.setMute(muted);
      }
      else if (id == kIdRate && code == CBN_SELCHANGE)
      {
        static double const kRates[] = {0.5, 0.75, 1.0, 1.25, 1.5, 2.0};
        int const sel = static_cast<int>(SendMessageW(g_app.combo_rate, CB_GETCURSEL, 0, 0));
        if (sel >= 0 && sel < 6)
          g_app.engine.setPlaybackRate(kRates[sel]);
      }
      else if (id == kIdDevice && code == CBN_SELCHANGE)
      {
        int const sel = static_cast<int>(SendMessageW(g_app.combo_device, CB_GETCURSEL, 0, 0));
        if (sel >= 0 && sel < static_cast<int>(g_app.devices.size()))
        {
          g_app.engine.selectDevice(tt::audio::OutputMode::Shared, g_app.devices[static_cast<size_t>(sel)].id);
          if (!g_app.current_file.empty())
            openAudioFile(g_app.current_file);
        }
      }
      else if (id == kIdEqToggle)
      {
        auto eq = g_app.engine.eqSettings();
        eq.enabled = (SendMessageW(g_app.chk_eq, BM_GETCHECK, 0, 0) == BST_CHECKED);
        g_app.engine.setEq(eq);
      }
      else if (id == kIdEqBass)
      {
        SendMessageW(g_app.chk_eq, BM_SETCHECK, BST_CHECKED, 0);
        tt::audio::EqSettings eq;
        eq.enabled = true;
        eq.bands_db[0] = 10.0f;
        eq.bands_db[1] = 8.0f;
        eq.bands_db[2] = 5.0f;
        eq.bands_db[5] = -6.0f;
        eq.bands_db[7] = 6.0f;
        eq.bands_db[8] = 8.0f;
        g_app.engine.setEq(eq);
        for (int i = 0; i < tt::audio::kEqBandCount; ++i)
          SendMessageW(g_app.eq_sliders[i], TBM_SETPOS, TRUE, static_cast<LPARAM>(15 - static_cast<int>(eq.bands_db[i])));
      }
      else if (id == kIdEqFlat)
      {
        tt::audio::EqSettings eq = g_app.engine.eqSettings();
        for (int i = 0; i < tt::audio::kEqBandCount; ++i)
        {
          eq.bands_db[i] = 0.0f;
          SendMessageW(g_app.eq_sliders[i], TBM_SETPOS, TRUE, 15);
        }
        g_app.engine.setEq(eq);
      }
      return 0;
    }

    case WM_PAINT:
    {
      PAINTSTRUCT ps{};
      HDC hdc = BeginPaint(hwnd, &ps);
      RECT const& spec_rc = g_app.spec_rect;
      if (spec_rc.right > spec_rc.left && spec_rc.bottom > spec_rc.top)
      {
        HBRUSH bg = CreateSolidBrush(RGB(22, 28, 36));
        FillRect(hdc, &spec_rc, bg);
        DeleteObject(bg);

        int const n = g_app.spectrum.empty() ? 32 : static_cast<int>(g_app.spectrum.size());
        int const w = spec_rc.right - spec_rc.left;
        int const h = spec_rc.bottom - spec_rc.top;
        HBRUSH bar_br = CreateSolidBrush(RGB(45, 200, 150));
        for (int i = 0; i < n; ++i)
        {
          float const v = g_app.spectrum.empty() ? 0.0f : g_app.spectrum[static_cast<size_t>(i)];
          int const bh = std::max(2, static_cast<int>(v * static_cast<float>(h - 6)));
          int const x0 = spec_rc.left + i * w / n + 1;
          int const x1 = spec_rc.left + (i + 1) * w / n - 1;
          RECT bar{x0, spec_rc.bottom - bh - 2, x1, spec_rc.bottom - 2};
          FillRect(hdc, &bar, bar_br);
        }
        DeleteObject(bar_br);
      }
      EndPaint(hwnd, &ps);
      return 0;
    }

    case WM_DESTROY:
      KillTimer(hwnd, kTimerId);
      if (g_app.ui_font)
      {
        DeleteObject(g_app.ui_font);
        g_app.ui_font = nullptr;
      }
      PostQuitMessage(0);
      return 0;
  }
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

} // namespace tt::audio_test

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR cmd_line, int show_cmd)
{
  tt::core::Logger::global().reloadEnv();
  tt::win::enablePerMonitorV2Dpi();
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

  INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_BAR_CLASSES | ICC_STANDARD_CLASSES};
  InitCommonControlsEx(&icc);

  tt::audio_test::g_app.instance = instance;
  tt::audio_test::g_app.engine.initialize(nullptr);

  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = tt::audio_test::wndProc;
  wc.hInstance = instance;
  wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(TT_IDR_APP_ICON));
  wc.hIconSm = static_cast<HICON>(LoadImageW(
      instance, MAKEINTRESOURCEW(TT_IDR_APP_ICON), IMAGE_ICON,
      GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
  wc.lpszClassName = L"TTPlayerAudioTestWindow";
  RegisterClassExW(&wc);

  int const sys_dpi = GetDpiForSystem();
  int const init_w = tt::audio_test::dipToPx(600, sys_dpi);
  int const init_h = tt::audio_test::dipToPx(500, sys_dpi);

  HWND hwnd = CreateWindowExW(
      0,
      wc.lpszClassName,
      L"TTPlayer M2 音频引擎测试台 (AudioTest)",
      WS_OVERLAPPEDWINDOW,
      CW_USEDEFAULT, CW_USEDEFAULT, init_w, init_h,
      nullptr, nullptr, instance, nullptr);

  tt::audio_test::g_app.hwnd = hwnd;

  ShowWindow(hwnd, show_cmd);
  UpdateWindow(hwnd);

  if (cmd_line && *cmd_line != L'\0')
  {
    std::wstring arg(cmd_line);
    if (arg.size() >= 2 && arg.front() == L'"' && arg.back() == L'"')
      arg = arg.substr(1, arg.size() - 2);
    if (!arg.empty())
      tt::audio_test::openAudioFile(arg);
  }

  MSG msg{};
  while (GetMessageW(&msg, nullptr, 0, 0) > 0)
  {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }

  tt::audio_test::g_app.engine.shutdown();
  CoUninitialize();
  return static_cast<int>(msg.wParam);
}
