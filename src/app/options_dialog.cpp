#include "app/options_dialog.hpp"
#include "core/fonts.hpp"
#include "core/logger.hpp"
#include "core/text.hpp"
#include "render/skin_renderer.hpp"
#include "skin/skin_archive.hpp"
#include "skin/skin_model.hpp"
#include "skin_viewer/resource_ids.hpp"
#include "win/dpi.hpp"

#include <commctrl.h>
#include <commdlg.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <string>
#include <vector>

namespace tt::app {

namespace detail {

constexpr int kOptPageCount = 11;

constexpr UINT_PTR kIdNavList = 201;
constexpr UINT_PTR kIdPageHeader = 202;
constexpr UINT_PTR kIdAboutLogo = 203;
constexpr UINT_PTR kIdSkinPreview = 204;
constexpr UINT_PTR kIdSkinList = 205;
constexpr UINT_PTR kIdSkinApply = 206;
constexpr UINT_PTR kIdSkinDelete = 207;
constexpr UINT_PTR kIdRadioShared = 301;
constexpr UINT_PTR kIdRadioWasapi = 302;
constexpr UINT_PTR kIdResetAll = 303;
constexpr UINT_PTR kIdLyricSubTab = 304;
constexpr UINT_PTR kIdVisSpeedSlider = 305;

// Color picker buttons (IDs 500..514)
constexpr UINT_PTR kIdColorBtnBase = 500;
constexpr UINT_PTR kIdColorBtnEnd = 520;

bool isWin32FontInstalledOpt(HDC hdc, std::wstring const& face)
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

HFONT createOptDialogFont(int dpi, std::wstring_view font_family, int pt = 9, int weight = FW_NORMAL)
{
  std::vector<std::wstring> const families = tt::core::parseFontFamilyList(font_family);
  std::wstring chosen = tt::core::kDefaultWin32Font;
  if (!families.empty())
  {
    HDC hdc = GetDC(nullptr);
    for (auto const& f : families)
    {
      if (hdc && isWin32FontInstalledOpt(hdc, f))
      {
        chosen = f;
        break;
      }
    }
    if (hdc)
      ReleaseDC(nullptr, hdc);
  }
  return CreateFontW(
      -MulDiv(pt, dpi, 72), 0, 0, 0, weight, FALSE, FALSE, FALSE,
      DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
      CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, chosen.c_str());
}

std::wstring getOptEditStr(HWND ed)
{
  if (!ed)
    return {};
  int const len = GetWindowTextLengthW(ed);
  std::wstring s(static_cast<size_t>(len + 1), L'\0');
  GetWindowTextW(ed, s.data(), len + 1);
  s.resize(static_cast<size_t>(len));
  return s;
}

struct ColorBtnBinding {
  UINT_PTR id = 0;
  std::uint32_t color = 0xFFFFFFFF;
  std::wstring label;
};

struct OptDialogState {
  OptionsDialogParams params;
  PlayerConfig draft;
  HWND dlg = nullptr;
  HWND cat_list = nullptr;
  HWND page_header = nullptr;
  HFONT title_font = nullptr;
  HFONT sub_font = nullptr;
  int current_page = 1;
  int dpi = 96;

  std::vector<HWND> page_ctrls[kOptPageCount];

  // Page 1: 常规
  HWND chk_start_min = nullptr;
  HWND chk_min_tray = nullptr;
  HWND chk_close_tray = nullptr;
  HWND chk_tips_on_open = nullptr;
  HWND chk_hotkey_tips = nullptr;
  HWND chk_menu_tips = nullptr;
  HWND combo_ui_scale = nullptr;
  HWND chk_snap = nullptr;
  HWND ed_snap_px = nullptr;
  HWND chk_scroll_taskbar = nullptr;
  HWND chk_title_slide = nullptr;
  HWND ed_scroll_sec = nullptr;
  HWND ed_font = nullptr;
  HWND chk_cmd_clear = nullptr;
  HWND chk_cmd_target = nullptr;
  HWND ed_cmd_target = nullptr;

  // Page 2: 播放
  HWND chk_auto_play = nullptr;
  HWND chk_fade = nullptr;
  HWND ed_fade_ms = nullptr;
  HWND ed_buffer_ms = nullptr;
  HWND ed_speed = nullptr;
  HWND chk_rg_enable = nullptr;
  HWND combo_rg_mode = nullptr;
  HWND ed_rg_preamp = nullptr;

  // Page 3: 快捷键
  HWND lv_hotkeys = nullptr;
  HWND chk_hotkeys = nullptr;

  // Page 4: 视觉效果
  HWND combo_vis_type = nullptr;
  HWND slider_vis_fps = nullptr;
  HWND lbl_vis_fps = nullptr;
  HWND combo_vis_bars = nullptr;
  HWND chk_vis_peak = nullptr;

  // Page 5: 播放列表
  HWND chk_follow = nullptr;
  HWND chk_autoswitch = nullptr;
  HWND chk_dblclick_play = nullptr;
  HWND chk_skip_invalid = nullptr;
  HWND chk_show_num = nullptr;

  // Page 6: 歌词秀
  HWND lrc_sub_tab = nullptr;
  std::vector<HWND> lrc_sub_ctrls[3];
  HWND chk_lrc_karaoke = nullptr;
  HWND combo_lrc_align = nullptr;
  HWND ed_lrc_font = nullptr;
  HWND ed_lrc_size = nullptr;
  HWND ed_lrc_space = nullptr;
  HWND ed_desk_font = nullptr;
  HWND ed_desk_size = nullptr;
  HWND chk_desk_outline = nullptr;
  HWND chk_desk_twoline = nullptr;

  // Page 7: 歌词搜索
  HWND lv_lrc_dirs = nullptr;
  HWND ed_lrc_dirs = nullptr;
  HWND chk_lrc_auto = nullptr;
  HWND chk_lrc_save_song = nullptr;

  // Page 8: 音频设备
  HWND rad_shared = nullptr;
  HWND rad_wasapi = nullptr;
  HWND combo_dev = nullptr;
  HWND ed_dev_buf = nullptr;
  HWND lv_dev_info = nullptr;

  // Page 9: 皮肤
  HWND list_skins = nullptr;
  HWND skin_preview_box = nullptr;
  HWND lbl_skin_name = nullptr;
  HWND lbl_skin_author = nullptr;
  HWND lbl_skin_url = nullptr;
  HWND lbl_skin_email = nullptr;
  HBITMAP skin_preview_bmp = nullptr;
  std::vector<std::wstring> skin_paths; // index 0 = "<DEFAULT_SKIN>"

  // Page 10: 全屏显示
  HWND combo_star_fps = nullptr;
  HWND chk_star_lyric = nullptr;

  std::vector<ColorBtnBinding> color_btns;
  bool accepted = false;
  bool done = false;
};

void showOptPage(OptDialogState& st, int page)
{
  st.current_page = std::clamp(page, 0, kOptPageCount - 1);
  for (int p = 0; p < kOptPageCount; ++p)
  {
    int const cmd = (p == st.current_page) ? SW_SHOW : SW_HIDE;
    for (HWND h : st.page_ctrls[p])
      ShowWindow(h, cmd);
  }
  if (st.current_page == 6 && st.lrc_sub_tab)
  {
    int const sub = std::clamp(TabCtrl_GetCurSel(st.lrc_sub_tab), 0, 2);
    for (int s = 0; s < 3; ++s)
    {
      int const scmd = (s == sub) ? SW_SHOW : SW_HIDE;
      for (HWND h : st.lrc_sub_ctrls[s])
        ShowWindow(h, scmd);
    }
  }
  if (st.page_header)
    InvalidateRect(st.page_header, nullptr, FALSE);
}

void showLyricSubTab(OptDialogState& st, int sub)
{
  sub = std::clamp(sub, 0, 2);
  for (int s = 0; s < 3; ++s)
  {
    int const cmd = (st.current_page == 6 && s == sub) ? SW_SHOW : SW_HIDE;
    for (HWND h : st.lrc_sub_ctrls[s])
      ShowWindow(h, cmd);
  }
}

void populateOptDevices(OptDialogState& st, bool wasapi)
{
  if (!st.combo_dev)
    return;
  SendMessageW(st.combo_dev, CB_RESETCONTENT, 0, 0);
  auto const* list = wasapi ? st.params.wasapi_devices : st.params.shared_devices;
  if (!list)
    return;
  int sel = 0;
  for (size_t i = 0; i < list->size(); ++i)
  {
    SendMessageW(st.combo_dev, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>((*list)[i].name.c_str()));
    if ((*list)[i].id == st.draft.output_device_id)
      sel = static_cast<int>(i);
  }
  if (!list->empty())
    SendMessageW(st.combo_dev, CB_SETCURSEL, sel, 0);
}

HBITMAP renderSkinPreviewBitmap(
    HINSTANCE instance,
    tt::render::GraphicsContext* gfx,
    std::wstring const& skin_path,
    std::wstring& out_name,
    std::wstring& out_author,
    std::wstring& out_url,
    std::wstring& out_email)
{
  tt::skin::SkinModel model;
  if (skin_path.empty() || skin_path == L"<DEFAULT_SKIN>")
  {
    if (HRSRC hr = FindResourceW(instance, MAKEINTRESOURCEW(TT_IDR_DEFAULT_SKIN), RT_RCDATA))
    {
      DWORD const sz = SizeofResource(instance, hr);
      HGLOBAL hg = LoadResource(instance, hr);
      void const* ptr = hg ? LockResource(hg) : nullptr;
      if (ptr && sz > 0)
      {
        tt::skin::ArchiveReport rep;
        tt::skin::SkinArchive archive = tt::skin::SkinArchive::openFromZipBytes(
            static_cast<std::uint8_t const*>(ptr), sz, {}, rep);
        model = tt::skin::SkinLoader::loadFromArchive(archive);
      }
    }
  }
  else
  {
    model = tt::skin::SkinLoader::loadFromPath(std::filesystem::path(skin_path));
  }
  if (!model.valid)
    return nullptr;

  out_name = model.metadata.name.empty() ? L"默认皮肤" : model.metadata.name;
  out_author = model.metadata.author;
  out_url = model.metadata.url;
  out_email = model.metadata.email;

  if (!gfx || !gfx->d2dFactory() || !gfx->dwriteFactory())
    return nullptr;

  auto const* pwin = model.findWindow(tt::skin::SkinWindowKind::Player);
  if (!pwin)
    return nullptr;

  tt::render::SkinBitmapSet bitmaps;
  bitmaps.loadFromModel(model);
  bitmaps.loadAppIcon(instance, TT_IDR_APP_ICON);

  tt::core::SizeI const dsz = tt::render::SkinRenderer::resolveDesignSize(*pwin, bitmaps);
  int const w = dsz.width;
  int const h = dsz.height;
  if (w <= 0 || h <= 0)
    return nullptr;

  tt::render::LayeredDibTarget dib;
  if (!dib.ensureSize(*gfx, w, h))
    return nullptr;

  tt::render::WindowRenderState rstate;
  rstate.use_live_data = false;
  rstate.led_text = L"00:00";

  if (auto* rt = dib.beginDraw())
  {
    rt->SetTransform(D2D1::Matrix3x2F::Identity());
    rt->Clear(D2D1::ColorF(0.95f, 0.96f, 0.97f, 1.0f));
    tt::render::SkinRenderer::drawSkinWindow(
        rt, gfx->dwriteFactory(), model, *pwin, bitmaps, rstate, 1.0f);
    rt->EndDraw();
  }

  std::uint8_t const* src_bits = dib.bits();
  if (!src_bits)
    return nullptr;

  BITMAPINFO bmi{};
  bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bmi.bmiHeader.biWidth = w;
  bmi.bmiHeader.biHeight = -h;
  bmi.bmiHeader.biPlanes = 1;
  bmi.bmiHeader.biBitCount = 32;
  bmi.bmiHeader.biCompression = BI_RGB;
  void* bits = nullptr;
  HBITMAP hbmp = CreateDIBSection(nullptr, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
  if (hbmp && bits)
    std::memcpy(bits, src_bits, static_cast<size_t>(w * h * 4));
  return hbmp;
}

void updateSkinSelectionPreview(OptDialogState& st)
{
  if (!st.list_skins)
    return;
  int const sel = static_cast<int>(SendMessageW(st.list_skins, LB_GETCURSEL, 0, 0));
  if (sel < 0 || sel >= static_cast<int>(st.skin_paths.size()))
    return;

  if (st.skin_preview_bmp)
  {
    DeleteObject(st.skin_preview_bmp);
    st.skin_preview_bmp = nullptr;
  }
  std::wstring name;
  std::wstring author;
  std::wstring url;
  std::wstring email;
  st.skin_preview_bmp = renderSkinPreviewBitmap(
      st.params.instance, st.params.gfx, st.skin_paths[static_cast<size_t>(sel)],
      name, author, url, email);

  if (st.lbl_skin_name) SetWindowTextW(st.lbl_skin_name, name.c_str());
  if (st.lbl_skin_author) SetWindowTextW(st.lbl_skin_author, author.c_str());
  if (st.lbl_skin_url) SetWindowTextW(st.lbl_skin_url, url.c_str());
  if (st.lbl_skin_email) SetWindowTextW(st.lbl_skin_email, email.c_str());
  if (st.skin_preview_box)
    InvalidateRect(st.skin_preview_box, nullptr, TRUE);
}

void collectDraftFromControls(OptDialogState& st)
{
  auto isChk = [](HWND h) { return h && SendMessageW(h, BM_GETCHECK, 0, 0) == BST_CHECKED; };
  // Page 1: 常规
  st.draft.start_minimized = isChk(st.chk_start_min);
  st.draft.minimize_to_tray = isChk(st.chk_min_tray);
  st.draft.close_to_tray = isChk(st.chk_close_tray);
  st.draft.tips_on_open = isChk(st.chk_tips_on_open);
  st.draft.show_hotkey_in_tips = isChk(st.chk_hotkey_tips);
  st.draft.menu_tips = isChk(st.chk_menu_tips);
  {
    static int const kScaleOpts[7] = {0, 100, 125, 150, 200, 300, 400};
    int const ssel = static_cast<int>(SendMessageW(st.combo_ui_scale, CB_GETCURSEL, 0, 0));
    if (ssel >= 0 && ssel < 7)
      st.draft.ui_scale_percent = kScaleOpts[ssel];
  }
  st.draft.snap_windows = isChk(st.chk_snap);
  st.draft.snap_px = std::clamp(_wtoi(getOptEditStr(st.ed_snap_px).c_str()), 0, 50);
  st.draft.scroll_taskbar_title = isChk(st.chk_scroll_taskbar);
  st.draft.title_slide_enabled = isChk(st.chk_title_slide);
  st.draft.title_slide_sec = std::clamp(_wtoi(getOptEditStr(st.ed_scroll_sec).c_str()), 1, 60);
  st.draft.font_family = getOptEditStr(st.ed_font);
  st.draft.cmdline_clear_playlist = isChk(st.chk_cmd_clear);
  st.draft.cmdline_target_list = isChk(st.chk_cmd_target) ? getOptEditStr(st.ed_cmd_target) : L"";

  // Page 2: 播放
  st.draft.auto_play_on_start = isChk(st.chk_auto_play);
  st.draft.fade_on_switch = isChk(st.chk_fade);
  st.draft.fade_ms = std::clamp(_wtoi(getOptEditStr(st.ed_fade_ms).c_str()), 0, 5000);
  st.draft.buffer_ms = std::clamp(_wtoi(getOptEditStr(st.ed_buffer_ms).c_str()), 100, 5000);
  float const spd = static_cast<float>(_wtof(getOptEditStr(st.ed_speed).c_str()));
  st.draft.playback_speed = std::clamp(spd > 0.0f ? spd : 1.0f, 0.5f, 2.0f);
  if (!isChk(st.chk_rg_enable))
    st.draft.replay_gain_mode = 0;
  else
    st.draft.replay_gain_mode = std::clamp(static_cast<int>(SendMessageW(st.combo_rg_mode, CB_GETCURSEL, 0, 0)) + 1, 1, 2);
  st.draft.replay_gain_preamp_db = std::clamp(static_cast<float>(_wtof(getOptEditStr(st.ed_rg_preamp).c_str())), -12.0f, 12.0f);

  // Page 3: 快捷键
  st.draft.global_hotkeys_enabled = isChk(st.chk_hotkeys);

  // Page 4: 视觉效果
  static int const kBars[5] = {16, 24, 32, 48, 64};
  int const bsel = static_cast<int>(SendMessageW(st.combo_vis_bars, CB_GETCURSEL, 0, 0));
  if (bsel >= 0 && bsel < 5)
    st.draft.spectrum_bars = kBars[bsel];
  st.draft.spectrum_peak_hold = isChk(st.chk_vis_peak);

  // Page 5: 播放列表
  st.draft.follow_cursor = isChk(st.chk_follow);
  st.draft.auto_switch_list = isChk(st.chk_autoswitch);
  st.draft.dblclick_play = isChk(st.chk_dblclick_play);
  st.draft.skip_invalid = isChk(st.chk_skip_invalid);

  // Page 6: 歌词秀
  st.draft.lyric_karaoke = isChk(st.chk_lrc_karaoke);
  st.draft.lyric_align = std::clamp(static_cast<int>(SendMessageW(st.combo_lrc_align, CB_GETCURSEL, 0, 0)), 0, 2);
  st.draft.lyric_font_family = getOptEditStr(st.ed_lrc_font);
  st.draft.lyric_font_size = std::clamp(_wtoi(getOptEditStr(st.ed_lrc_size).c_str()), 8, 48);
  st.draft.lyric_line_space = std::clamp(_wtoi(getOptEditStr(st.ed_lrc_space).c_str()), 0, 32);
  st.draft.desklrc_font_family = getOptEditStr(st.ed_desk_font);
  st.draft.desklrc_font_size = std::clamp(_wtoi(getOptEditStr(st.ed_desk_size).c_str()), 12, 72);
  st.draft.desklrc_outline = isChk(st.chk_desk_outline);
  st.draft.desklrc_two_lines = isChk(st.chk_desk_twoline);

  // Page 7: 歌词搜索
  st.draft.lyric_search_dirs = getOptEditStr(st.ed_lrc_dirs);
  st.draft.lyric_search_auto = isChk(st.chk_lrc_auto);
  st.draft.lyric_search_save_to_song_dir = isChk(st.chk_lrc_save_song);

  // Page 8: 音频设备
  bool const wasapi = isChk(st.rad_wasapi);
  st.draft.output_mode = wasapi ? tt::audio::OutputMode::WasapiExclusive : tt::audio::OutputMode::Shared;
  int const dsel = static_cast<int>(SendMessageW(st.combo_dev, CB_GETCURSEL, 0, 0));
  auto const* devs = wasapi ? st.params.wasapi_devices : st.params.shared_devices;
  if (devs && dsel >= 0 && dsel < static_cast<int>(devs->size()))
    st.draft.output_device_id = (*devs)[static_cast<size_t>(dsel)].id;

  // Page 10: 全屏显示
  static int const kFps[3] = {30, 60, 120};
  int const fsel = static_cast<int>(SendMessageW(st.combo_star_fps, CB_GETCURSEL, 0, 0));
  if (fsel >= 0 && fsel < 3)
    st.draft.starfield_fps = kFps[fsel];
  st.draft.starfield_show_lyric = isChk(st.chk_star_lyric);

  // Color buttons sync
  for (auto const& cb : st.color_btns)
  {
    if (cb.id == kIdColorBtnBase + 0) st.draft.lyric_color_text = cb.color;
    else if (cb.id == kIdColorBtnBase + 1) st.draft.lyric_color_hilight = cb.color;
    else if (cb.id == kIdColorBtnBase + 2) st.draft.lyric_color_bg = cb.color;
    else if (cb.id == kIdColorBtnBase + 3) st.draft.desklrc_color_text = cb.color;
    else if (cb.id == kIdColorBtnBase + 4) st.draft.desklrc_color_hilight = cb.color;
  }
}

LRESULT CALLBACK optionsWndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
  auto* st = reinterpret_cast<OptDialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  switch (msg)
  {
    case WM_MEASUREITEM:
    {
      auto* mis = reinterpret_cast<MEASUREITEMSTRUCT*>(lparam);
      if (st && mis && mis->CtlID == kIdNavList)
      {
        mis->itemHeight = static_cast<UINT>(MulDiv(24, st->dpi, 96));
        return TRUE;
      }
      break;
    }
    case WM_DRAWITEM:
    {
      auto* dis = reinterpret_cast<DRAWITEMSTRUCT*>(lparam);
      if (!st || !dis)
        break;
      if (dis->CtlID == kIdNavList && dis->itemID != static_cast<UINT>(-1))
      {
        bool const selected = (dis->itemState & ODS_SELECTED) != 0;
        COLORREF const bg = selected ? RGB(43, 108, 196) : RGB(255, 255, 255);
        COLORREF const fg = selected ? RGB(255, 255, 255) : RGB(40, 44, 52);
        HBRUSH bg_br = CreateSolidBrush(bg);
        FillRect(dis->hDC, &dis->rcItem, bg_br);
        DeleteObject(bg_br);

        if (!selected)
        {
          HPEN pen = CreatePen(PS_SOLID, 1, RGB(232, 236, 242));
          HGDIOBJ old_p = SelectObject(dis->hDC, pen);
          MoveToEx(dis->hDC, dis->rcItem.left + 8, dis->rcItem.bottom - 1, nullptr);
          LineTo(dis->hDC, dis->rcItem.right - 8, dis->rcItem.bottom - 1);
          SelectObject(dis->hDC, old_p);
          DeleteObject(pen);
        }
        else
        {
          int const tri_h = MulDiv(9, st->dpi, 96);
          int const tri_w = MulDiv(5, st->dpi, 96);
          int const ax = dis->rcItem.left + MulDiv(8, st->dpi, 96);
          int const cy = (dis->rcItem.top + dis->rcItem.bottom) / 2;
          POINT pts[3] = {{ax, cy - tri_h / 2}, {ax + tri_w, cy}, {ax, cy + tri_h / 2}};
          HBRUSH tri_br = CreateSolidBrush(RGB(185, 212, 248));
          HPEN tri_pen = CreatePen(PS_SOLID, 1, RGB(185, 212, 248));
          HGDIOBJ ob = SelectObject(dis->hDC, tri_br);
          HGDIOBJ op = SelectObject(dis->hDC, tri_pen);
          Polygon(dis->hDC, pts, 3);
          SelectObject(dis->hDC, op);
          SelectObject(dis->hDC, ob);
          DeleteObject(tri_pen);
          DeleteObject(tri_br);
        }
        wchar_t buf[64]{};
        SendMessageW(dis->hwndItem, LB_GETTEXT, dis->itemID, reinterpret_cast<LPARAM>(buf));
        SetBkMode(dis->hDC, TRANSPARENT);
        SetTextColor(dis->hDC, fg);
        RECT trc = dis->rcItem;
        trc.left += MulDiv(22, st->dpi, 96);
        DrawTextW(dis->hDC, buf, -1, &trc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        return TRUE;
      }
      if (dis->CtlID == kIdPageHeader)
      {
        int const w = std::max<int>(1, static_cast<int>(dis->rcItem.right - dis->rcItem.left));
        for (int i = 0; i < w; ++i)
        {
          int const r = 36 + (225 - 36) * i / w;
          int const g = 98 + (232 - 98) * i / w;
          int const b = 188 + (242 - 188) * i / w;
          RECT stripe{dis->rcItem.left + i, dis->rcItem.top, dis->rcItem.left + i + 1, dis->rcItem.bottom};
          HBRUSH br = CreateSolidBrush(RGB(r, g, b));
          FillRect(dis->hDC, &stripe, br);
          DeleteObject(br);
        }
        static wchar_t const* const kHeaders[kOptPageCount] = {
            L"“千千静听”的简明介绍",
            L"常规操作的参数设置",
            L"播放相关的参数设置",
            L"自定义播放器的快捷键",
            L"视觉效果相关的参数设置",
            L"播放列表相关的参数设置",
            L"歌词秀相关的参数设置",
            L"歌词的本地以及在线搜索",
            L"选择并配置音频输出设备",
            L"选择播放器皮肤",
            L"全屏显示相关的参数设置"};
        int const p = std::clamp(st->current_page, 0, kOptPageCount - 1);
        SetBkMode(dis->hDC, TRANSPARENT);
        SetTextColor(dis->hDC, RGB(255, 255, 255));
        RECT trc = dis->rcItem;
        trc.left += MulDiv(10, st->dpi, 96);
        DrawTextW(dis->hDC, kHeaders[p], -1, &trc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        return TRUE;
      }
      if (dis->CtlID == kIdAboutLogo)
      {
        FillRect(dis->hDC, &dis->rcItem, reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1));
        HICON hico = static_cast<HICON>(LoadImageW(st->params.instance, MAKEINTRESOURCEW(TT_IDR_APP_ICON), IMAGE_ICON, 48, 48, LR_DEFAULTCOLOR));
        if (hico)
        {
          int const sz = MulDiv(48, st->dpi, 96);
          DrawIconEx(dis->hDC, dis->rcItem.left, dis->rcItem.top, hico, sz, sz, 0, nullptr, DI_NORMAL);
          DestroyIcon(hico);
        }
        SetBkMode(dis->hDC, TRANSPARENT);
        HGDIOBJ old_f = SelectObject(dis->hDC, st->title_font);
        SetTextColor(dis->hDC, RGB(235, 140, 15));
        RECT trc{dis->rcItem.left + MulDiv(62, st->dpi, 96), dis->rcItem.top + MulDiv(4, st->dpi, 96), dis->rcItem.left + MulDiv(200, st->dpi, 96), dis->rcItem.bottom};
        DrawTextW(dis->hDC, L"千千静听", -1, &trc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        SelectObject(dis->hDC, st->sub_font);
        SetTextColor(dis->hDC, RGB(35, 90, 180));
        RECT src{dis->rcItem.left + MulDiv(204, st->dpi, 96), dis->rcItem.top + MulDiv(12, st->dpi, 96), dis->rcItem.right, dis->rcItem.bottom};
        DrawTextW(dis->hDC, L"重建版", -1, &src, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        SelectObject(dis->hDC, old_f);
        return TRUE;
      }
      if (dis->CtlID == kIdSkinPreview)
      {
        HBRUSH bg = CreateSolidBrush(RGB(246, 247, 250));
        FillRect(dis->hDC, &dis->rcItem, bg);
        DeleteObject(bg);
        FrameRect(dis->hDC, &dis->rcItem, static_cast<HBRUSH>(GetStockObject(GRAY_BRUSH)));
        if (st->skin_preview_bmp)
        {
          BITMAP bm{};
          GetObjectW(st->skin_preview_bmp, sizeof(bm), &bm);
          int const bw = dis->rcItem.right - dis->rcItem.left - 6;
          int const bh = dis->rcItem.bottom - dis->rcItem.top - 6;
          float const sc = std::min(
              static_cast<float>(bw) / static_cast<float>(std::max<LONG>(1, bm.bmWidth)),
              static_cast<float>(bh) / static_cast<float>(std::max<LONG>(1, bm.bmHeight)));
          int const dw = std::max(1, static_cast<int>(bm.bmWidth * sc));
          int const dh = std::max(1, static_cast<int>(bm.bmHeight * sc));
          int const dx = dis->rcItem.left + 3 + (bw - dw) / 2;
          int const dy = dis->rcItem.top + 3 + (bh - dh) / 2;
          HDC mem = CreateCompatibleDC(dis->hDC);
          HGDIOBJ old = SelectObject(mem, st->skin_preview_bmp);
          SetStretchBltMode(dis->hDC, HALFTONE);
          StretchBlt(dis->hDC, dx, dy, dw, dh, mem, 0, 0, bm.bmWidth, bm.bmHeight, SRCCOPY);
          SelectObject(mem, old);
          DeleteDC(mem);
        }
        return TRUE;
      }
      if (dis->CtlID >= kIdColorBtnBase && dis->CtlID < kIdColorBtnEnd)
      {
        for (auto const& cb : st->color_btns)
        {
          if (cb.id == dis->CtlID)
          {
            COLORREF const c = RGB((cb.color >> 16) & 0xFF, (cb.color >> 8) & 0xFF, cb.color & 0xFF);
            HBRUSH bg = CreateSolidBrush(c);
            FillRect(dis->hDC, &dis->rcItem, bg);
            DeleteObject(bg);
            FrameRect(dis->hDC, &dis->rcItem, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
            int const lum = ((cb.color >> 16) & 0xFF) * 299 + ((cb.color >> 8) & 0xFF) * 587 + (cb.color & 0xFF) * 114;
            SetBkMode(dis->hDC, TRANSPARENT);
            SetTextColor(dis->hDC, lum > 130000 ? RGB(20, 20, 20) : RGB(255, 255, 255));
            RECT trc = dis->rcItem;
            DrawTextW(dis->hDC, cb.label.c_str(), -1, &trc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            return TRUE;
          }
        }
      }
      break;
    }
    case WM_HSCROLL:
      if (st && reinterpret_cast<HWND>(lparam) == st->slider_vis_fps && st->lbl_vis_fps)
      {
        int const fps = static_cast<int>(SendMessageW(st->slider_vis_fps, TBM_GETPOS, 0, 0));
        std::wstring s = std::to_wstring(fps) + L" 帧/秒";
        SetWindowTextW(st->lbl_vis_fps, s.c_str());
        return 0;
      }
      break;
    case WM_NOTIFY:
      if (st)
      {
        auto* nm = reinterpret_cast<NMHDR*>(lparam);
        if (nm && nm->hwndFrom == st->lrc_sub_tab && nm->code == TCN_SELCHANGE)
        {
          showLyricSubTab(*st, TabCtrl_GetCurSel(st->lrc_sub_tab));
          return 0;
        }
      }
      break;
    case WM_COMMAND:
      if (!st) break;
      if (LOWORD(wparam) == kIdNavList && HIWORD(wparam) == LBN_SELCHANGE)
      {
        int const sel = static_cast<int>(SendMessageW(st->cat_list, LB_GETCURSEL, 0, 0));
        if (sel >= 0 && sel < kOptPageCount)
          showOptPage(*st, sel);
        return 0;
      }
      if (LOWORD(wparam) == kIdSkinList && HIWORD(wparam) == LBN_SELCHANGE)
      {
        updateSkinSelectionPreview(*st);
        return 0;
      }
      if (LOWORD(wparam) == kIdSkinApply || (LOWORD(wparam) == kIdSkinList && HIWORD(wparam) == LBN_DBLCLK))
      {
        int const sel = static_cast<int>(SendMessageW(st->list_skins, LB_GETCURSEL, 0, 0));
        if (sel >= 0 && sel < static_cast<int>(st->skin_paths.size()))
        {
          st->draft.skin_path = st->skin_paths[static_cast<size_t>(sel)];
          if (st->params.on_apply_skin)
            st->params.on_apply_skin(st->draft.skin_path);
        }
        return 0;
      }
      if (LOWORD(wparam) == kIdRadioShared || LOWORD(wparam) == kIdRadioWasapi)
      {
        bool const wasapi = (SendMessageW(st->rad_wasapi, BM_GETCHECK, 0, 0) == BST_CHECKED);
        populateOptDevices(*st, wasapi);
        return 0;
      }
      if (LOWORD(wparam) >= kIdColorBtnBase && LOWORD(wparam) < kIdColorBtnEnd)
      {
        for (auto& cb : st->color_btns)
        {
          if (cb.id == LOWORD(wparam))
          {
            static COLORREF custom_colors[16]{};
            CHOOSECOLORW cc{sizeof(cc)};
            cc.hwndOwner = hwnd;
            cc.rgbResult = RGB((cb.color >> 16) & 0xFF, (cb.color >> 8) & 0xFF, cb.color & 0xFF);
            cc.lpCustColors = custom_colors;
            cc.Flags = CC_FULLOPEN | CC_RGBINIT;
            if (ChooseColorW(&cc))
            {
              cb.color = 0xFF000000u |
                  (static_cast<std::uint32_t>(GetRValue(cc.rgbResult)) << 16) |
                  (static_cast<std::uint32_t>(GetGValue(cc.rgbResult)) << 8) |
                  static_cast<std::uint32_t>(GetBValue(cc.rgbResult));
              InvalidateRect(GetDlgItem(hwnd, static_cast<int>(cb.id)), nullptr, FALSE);
            }
            break;
          }
        }
        return 0;
      }
      if (LOWORD(wparam) == kIdResetAll)
      {
        if (MessageBoxW(hwnd, L"确定要将所有选项恢复为默认值吗？", L"全部重置", MB_YESNO | MB_ICONQUESTION) == IDYES)
        {
          st->draft = PlayerConfig{};
          if (st->params.config)
            *st->params.config = st->draft;
          st->accepted = true;
          st->done = true;
          DestroyWindow(hwnd);
        }
        return 0;
      }
      if (LOWORD(wparam) == IDOK)
      {
        collectDraftFromControls(*st);
        if (st->params.config)
          *st->params.config = st->draft;
        st->accepted = true;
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

} // namespace detail

bool showOptionsDialog(OptionsDialogParams const& params)
{
  if (!params.config)
    return false;

  static bool registered = false;
  if (!registered)
  {
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = detail::optionsWndProc;
    wc.hInstance = params.instance;
    wc.hIcon = LoadIconW(params.instance, MAKEINTRESOURCEW(TT_IDR_APP_ICON));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"TTPlayerOptionsSheet";
    RegisterClassExW(&wc);
    registered = true;
  }

  int const dpi = params.owner ? tt::win::windowDpi(params.owner) : 96;
  auto px = [dpi](int d) { return MulDiv(d, dpi, 96); };
  // 280x215 DLU -> 1.65x (462x355 px content) + 120px left nav + padding = 604x462
  int const w = px(604);
  int const h = px(462);
  static bool has_last_pos = false;
  static POINT last_pos{};
  RECT orc{};
  if (params.owner) GetWindowRect(params.owner, &orc);
  int x = has_last_pos ? static_cast<int>(last_pos.x) : (params.owner ? (orc.left + (orc.right - orc.left - w) / 2) : CW_USEDEFAULT);
  int y = has_last_pos ? static_cast<int>(last_pos.y) : (params.owner ? (orc.top + (orc.bottom - orc.top - h) / 2) : CW_USEDEFAULT);
  if (params.owner || has_last_pos)
  {
    HMONITOR mon = has_last_pos
        ? MonitorFromPoint(last_pos, MONITOR_DEFAULTTONEAREST)
        : MonitorFromWindow(params.owner, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(mon, &mi))
    {
      x = std::clamp(x, static_cast<int>(mi.rcWork.left), static_cast<int>(std::max<LONG>(mi.rcWork.left, mi.rcWork.right - w)));
      y = std::clamp(y, static_cast<int>(mi.rcWork.top), static_cast<int>(std::max<LONG>(mi.rcWork.top, mi.rcWork.bottom - h)));
    }
  }

  HWND dlg = CreateWindowExW(
      WS_EX_DLGMODALFRAME, L"TTPlayerOptionsSheet", L"千千静听 - 选项",
      WS_POPUP | WS_CAPTION | WS_SYSMENU, x, y, w, h, params.owner, nullptr, params.instance, nullptr);
  if (!dlg)
    return false;

  detail::OptDialogState st;
  st.params = params;
  st.draft = *params.config;
  st.dlg = dlg;
  st.dpi = dpi;
  st.title_font = detail::createOptDialogFont(dpi, params.config->font_family, 16, FW_BOLD);
  st.sub_font = detail::createOptDialogFont(dpi, params.config->font_family, 10, FW_BOLD);
  SetWindowLongPtrW(dlg, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&st));

  st.cat_list = CreateWindowExW(0, L"LISTBOX", L"", WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS, px(10), px(10), px(98), px(378), dlg, reinterpret_cast<HMENU>(detail::kIdNavList), params.instance, nullptr);
  static wchar_t const* const kCats[detail::kOptPageCount] = {
      L"关于", L"常规", L"播放", L"快捷键", L"视觉效果", L"播放列表",
      L"歌词秀", L"歌词搜索", L"音频设备", L"皮肤", L"全屏显示"};
  for (wchar_t const* cat : kCats)
    SendMessageW(st.cat_list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(cat));
  int const init_pg = std::clamp(params.initial_page, 0, detail::kOptPageCount - 1);
  SendMessageW(st.cat_list, LB_SETCURSEL, init_pg, 0);

  st.page_header = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW, px(118), px(10), px(464), px(22), dlg, reinterpret_cast<HMENU>(detail::kIdPageHeader), params.instance, nullptr);

  // 280x215 DLU -> 1.65x px
  auto ox = [px](int dlu) { return px(118 + dlu * 165 / 100); };
  auto oy = [px](int dlu) { return px(36 + dlu * 165 / 100); };
  auto ow = [px](int dlu) { return px(dlu * 165 / 100); };
  auto oh = [px](int dlu) { return px(dlu * 165 / 100); };

  auto addP = [&](int p, HWND hw) { st.page_ctrls[p].push_back(hw); return hw; };
  auto mkGrp = [&](int p, int x0, int y0, int w0, int h0, wchar_t const* txt) {
    return addP(p, CreateWindowExW(0, L"BUTTON", txt, WS_CHILD | BS_GROUPBOX, ox(x0), oy(y0), ow(w0), oh(h0), dlg, nullptr, params.instance, nullptr));
  };
  auto mkLbl = [&](int p, int x0, int y0, int w0, int h0, wchar_t const* txt, DWORD extra = 0) {
    return addP(p, CreateWindowExW(0, L"STATIC", txt, WS_CHILD | extra, ox(x0), oy(y0), ow(w0), oh(h0), dlg, nullptr, params.instance, nullptr));
  };
  auto mkChk = [&](int p, int x0, int y0, int w0, int h0, wchar_t const* txt, bool val) {
    HWND hw = addP(p, CreateWindowExW(0, L"BUTTON", txt, WS_CHILD | WS_TABSTOP | BS_AUTOCHECKBOX, ox(x0), oy(y0), ow(w0), oh(h0), dlg, nullptr, params.instance, nullptr));
    SendMessageW(hw, BM_SETCHECK, val ? BST_CHECKED : BST_UNCHECKED, 0);
    return hw;
  };
  auto mkEd = [&](int p, int x0, int y0, int w0, int h0, std::wstring const& val, DWORD extra = 0) {
    return addP(p, CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", val.c_str(), WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL | extra, ox(x0), oy(y0), ow(w0), oh(h0), dlg, nullptr, params.instance, nullptr));
  };
  auto mkBtn = [&](int p, int x0, int y0, int w0, int h0, wchar_t const* txt, UINT_PTR id = 0) {
    return addP(p, CreateWindowExW(0, L"BUTTON", txt, WS_CHILD | WS_TABSTOP, ox(x0), oy(y0), ow(w0), oh(h0), dlg, reinterpret_cast<HMENU>(id), params.instance, nullptr));
  };
  UINT_PTR next_color_id = detail::kIdColorBtnBase;
  auto mkColorBtn = [&](int p, int x0, int y0, int w0, int h0, wchar_t const* txt, std::uint32_t col) {
    UINT_PTR const cid = next_color_id++;
    st.color_btns.push_back({cid, col, txt});
    return addP(p, CreateWindowExW(0, L"BUTTON", txt, WS_CHILD | WS_TABSTOP | BS_OWNERDRAW, ox(x0), oy(y0), ow(w0), oh(h0), dlg, reinterpret_cast<HMENU>(cid), params.instance, nullptr));
  };

  // ==================== Page 0: 关于 (DLG 200) ====================
  addP(0, CreateWindowExW(0, L"STATIC", L"", WS_CHILD | SS_OWNERDRAW, ox(10), oy(4), ow(250), oh(28), dlg, reinterpret_cast<HMENU>(detail::kIdAboutLogo), params.instance, nullptr));
  mkLbl(0, 53, 32, 24, 12, L"作者:");
  mkLbl(0, 78, 32, 64, 12, L"nanling / 重建");
  mkLbl(0, 146, 32, 38, 12, L"版权所有:");
  mkLbl(0, 186, 32, 54, 12, L"2003-2011");
  mkLbl(0, 53, 45, 24, 12, L"版本:");
  mkLbl(0, 78, 45, 64, 12, L"Rebuild (x64)");
  mkLbl(0, 146, 45, 38, 12, L"构建日期:");
  std::wstring const build_date = tt::core::utf8ToWide(__DATE__);
  mkLbl(0, 186, 45, 68, 12, build_date.c_str());
  mkGrp(0, 7, 58, 266, 150, L"简介");
  std::wstring const about_text =
      L"    纯离线高分屏音乐播放器（Windows 10+ x64），基于 Direct3D 11 / Direct2D 1.3 / DirectWrite 3 与 BASS / BASS_FX / BASSWASAPI / TagLib 构建。\r\n\r\n"
      L"    一个集播放、音效、转换、歌词等多种功能于一身的专业音频播放软件。\r\n\r\n"
      L"    拥有自主研发的全新音频引擎，支持DirectSound、内核音频流(Kernel Streaming)和ASIO音频流输出、AddIn插件扩展技术，具有资源占用低、运行效率高、扩展能力强等优点。\r\n\r\n"
      L"    支持MP3/mp3PRO、AAC/AAC+、M4A/MP4、WMA、APE、MPC、OGG、WAVE、CD、FLAC、RM、TTA、AIFF、AU等音频格式以及多种MOD和MIDI音乐，支持CUE音轨索引文件，支持所有格式到WAVE、MP3、APE、WMA等格式的转换，通过基于COM接口的AddIn插件可以支持更多格式的播放和转换。\r\n\r\n"
      L"    支持采样频率转换(SSRC)和多种比特输出方式，支持回放增益，支持10波段均衡器、多级杜比环绕、淡入淡出音效，兼容并可同时激活多个Winamp2的音效插件。\r\n\r\n"
      L"    支持ID3v1/v2、WMA、RM、APE和Vorbis标签，支持批量修改标签和以标签重命名文件。\r\n\r\n"
      L"    支持同步歌词滚动显示和拖动定位播放，并且支持在线歌词搜索和歌词编辑功能。\r\n\r\n"
      L"    支持多播放列表和音频文件搜索，支持多种视觉效果，采用XML格式的ZIP压缩的皮肤，同时具有磁性窗口、半透明/淡入淡出窗口、窗口阴影、任务栏图标、自定义快捷键、信息滚动、菜单功能提示等功能。\r\n\r\n"
      L"    真正免费且无需注册，也不存在任何功能或时间限制。";
  addP(0, CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", about_text.c_str(), WS_CHILD | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL, ox(13), oy(69), ow(254), oh(132), dlg, nullptr, params.instance, nullptr));

  // ==================== Page 1: 常规 (DLG 250) ====================
  mkGrp(1, 7, 7, 266, 134, L"选项");
  st.chk_start_min = mkChk(1, 13, 18, 114, 11, L"启动播放器后最小化", st.draft.start_minimized);
  st.chk_min_tray = mkChk(1, 132, 18, 118, 11, L"在系统栏显示程序图标", st.draft.minimize_to_tray);
  st.chk_hotkey_tips = mkChk(1, 13, 32, 114, 11, L"在工具提示中显示快捷键", st.draft.show_hotkey_in_tips);
  st.chk_tips_on_open = mkChk(1, 132, 32, 128, 11, L"在屏幕右下角弹出播放提示", st.draft.tips_on_open);
  st.chk_menu_tips = mkChk(1, 13, 46, 114, 11, L"在菜单上显示命令提示", st.draft.menu_tips);
  mkLbl(1, 132, 46, 42, 12, L"界面缩放:", SS_CENTERIMAGE);
  st.combo_ui_scale = addP(1, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(176), oy(45), ow(88), oh(110), dlg, nullptr, params.instance, nullptr));
  {
    static wchar_t const* const kScaleLabels[7] = {L"跟随系统", L"100%", L"125%", L"150%", L"200%", L"300%", L"400%"};
    static int const kScaleVals[7] = {0, 100, 125, 150, 200, 300, 400};
    int ssel = 0;
    for (int i = 0; i < 7; ++i)
    {
      SendMessageW(st.combo_ui_scale, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(kScaleLabels[i]));
      if (kScaleVals[i] == st.draft.ui_scale_percent)
        ssel = i;
    }
    SendMessageW(st.combo_ui_scale, CB_SETCURSEL, ssel, 0);
  }
  st.chk_scroll_taskbar = mkChk(1, 13, 60, 114, 11, L"在任务栏滚动歌曲标题", st.draft.scroll_taskbar_title);
  st.chk_close_tray = mkChk(1, 132, 60, 118, 11, L"关闭时最小化到托盘", st.draft.close_to_tray);
  st.chk_snap = mkChk(1, 13, 74, 96, 11, L"当窗口靠近时自动粘合", st.draft.snap_windows);
  st.ed_snap_px = mkEd(1, 112, 72, 28, 12, std::to_wstring(st.draft.snap_px), ES_NUMBER);
  mkLbl(1, 143, 74, 22, 11, L"像素");
  st.chk_title_slide = mkChk(1, 13, 88, 154, 11, L"标题栏自动切换歌曲信息，滚动延时间隔", st.draft.title_slide_enabled);
  st.ed_scroll_sec = mkEd(1, 169, 86, 28, 12, std::to_wstring(st.draft.title_slide_sec), ES_NUMBER);
  mkLbl(1, 200, 88, 16, 11, L"秒");
  mkLbl(1, 13, 106, 86, 12, L"界面字体 (font-family):", SS_CENTERIMAGE);
  st.ed_font = mkEd(1, 100, 106, 164, 12, st.draft.font_family);
  mkLbl(1, 13, 124, 250, 10, L"留空则按系统默认字体，支持逗号分隔多字体");

  mkGrp(1, 7, 146, 266, 56, L"命令行方式(从外部开启或增加文件)");
  st.chk_cmd_clear = mkChk(1, 13, 160, 190, 11, L"从命令行方式打开文件时先清除当前播放列表", st.draft.cmdline_clear_playlist);
  st.chk_cmd_target = mkChk(1, 13, 176, 152, 11, L"从命令行方式操作时总是针对这个列表:", !st.draft.cmdline_target_list.empty());
  st.ed_cmd_target = mkEd(1, 167, 174, 100, 12, st.draft.cmdline_target_list.empty() ? L"默认" : st.draft.cmdline_target_list);

  // ==================== Page 2: 播放 (DLG 251) ====================
  mkGrp(2, 7, 7, 266, 58, L"播放");
  st.chk_auto_play = mkChk(2, 13, 18, 96, 11, L"程序启动时自动播放", st.draft.auto_play_on_start);
  mkChk(2, 146, 18, 110, 11, L"继续上一次的播放进度", false);
  mkLbl(2, 13, 32, 74, 12, L"播放速度(0.5~2.0):");
  st.ed_speed = mkEd(2, 90, 30, 34, 13, tt::core::formatString(L"%.2f", st.draft.playback_speed));
  mkChk(2, 146, 32, 114, 11, L"出现错误时不再连续播放", false);
  mkLbl(2, 13, 47, 50, 12, L"播放优先级:");
  HWND c_prio = addP(2, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(64), oy(45), ow(62), oh(60), dlg, nullptr, params.instance, nullptr));
  for (wchar_t const* pr : {L"普通", L"高于普通", L"高"})
    SendMessageW(c_prio, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(pr));
  SendMessageW(c_prio, CB_SETCURSEL, 1, 0);
  mkLbl(2, 146, 47, 48, 12, L"播放缓冲:");
  st.ed_buffer_ms = mkEd(2, 196, 45, 38, 13, std::to_wstring(st.draft.buffer_ms), ES_NUMBER);
  mkLbl(2, 237, 47, 22, 12, L"毫秒");

  mkGrp(2, 7, 68, 266, 58, L"声音淡入淡出");
  st.chk_fade = mkChk(2, 13, 80, 42, 12, L"播放时", st.draft.fade_on_switch);
  st.ed_fade_ms = mkEd(2, 60, 79, 40, 13, std::to_wstring(st.draft.fade_ms), ES_NUMBER);
  mkLbl(2, 103, 80, 22, 12, L"毫秒");
  mkChk(2, 146, 80, 42, 12, L"暂停时", false);
  mkEd(2, 193, 79, 40, 13, L"200", ES_NUMBER);
  mkLbl(2, 236, 80, 22, 12, L"毫秒");
  mkChk(2, 13, 95, 46, 12, L"交叉定位", false);
  mkEd(2, 60, 94, 40, 13, L"300", ES_NUMBER);
  mkLbl(2, 103, 95, 22, 12, L"毫秒");
  mkChk(2, 146, 95, 42, 12, L"停止时", false);
  mkEd(2, 193, 94, 40, 13, L"200", ES_NUMBER);
  mkLbl(2, 236, 95, 22, 12, L"毫秒");
  mkChk(2, 13, 110, 70, 12, L"歌曲自动切换时", st.draft.fade_on_switch);
  mkEd(2, 86, 109, 40, 13, std::to_wstring(st.draft.fade_ms), ES_NUMBER);
  mkLbl(2, 129, 110, 22, 12, L"毫秒");

  mkGrp(2, 7, 129, 266, 79, L"回放增益(自动音量)");
  st.chk_rg_enable = mkChk(2, 13, 141, 240, 11, L"启用回放增益(使用增益信息将不同文件的音量调节到相同水平)", st.draft.replay_gain_mode > 0);
  mkLbl(2, 13, 155, 44, 12, L"增益模式:");
  st.combo_rg_mode = addP(2, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(58), oy(153), ow(80), oh(60), dlg, nullptr, params.instance, nullptr));
  SendMessageW(st.combo_rg_mode, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"按音轨增益"));
  SendMessageW(st.combo_rg_mode, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"按专辑增益"));
  SendMessageW(st.combo_rg_mode, CB_SETCURSEL, st.draft.replay_gain_mode == 2 ? 1 : 0, 0);
  mkLbl(2, 148, 155, 52, 12, L"前级衰减(dB):");
  st.ed_rg_preamp = mkEd(2, 204, 153, 38, 13, tt::core::formatString(L"%.1f", st.draft.replay_gain_preamp_db));
  mkLbl(2, 13, 174, 254, 28, L"提示: “回放增益”是通过对音频文件的扫描分析检测到的一个最佳增益值，播放时使用该值可减少不同音频文件之间的音量差异。");

  // ==================== Page 3: 快捷键 (DLG 252) ====================
  st.lv_hotkeys = addP(3, CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"", WS_CHILD | WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS, ox(7), oy(7), ow(266), oh(166), dlg, nullptr, params.instance, nullptr));
  ListView_SetExtendedListViewStyle(st.lv_hotkeys, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
  {
    LVCOLUMNW col{};
    col.mask = LVCF_TEXT | LVCF_WIDTH;
    col.cx = ow(106); col.pszText = const_cast<LPWSTR>(L"功能"); ListView_InsertColumn(st.lv_hotkeys, 0, &col);
    col.cx = ow(76); col.pszText = const_cast<LPWSTR>(L"快捷键"); ListView_InsertColumn(st.lv_hotkeys, 1, &col);
    col.cx = ow(76); col.pszText = const_cast<LPWSTR>(L"全局键"); ListView_InsertColumn(st.lv_hotkeys, 2, &col);
    struct HKRow { wchar_t const* fn; wchar_t const* local; wchar_t const* glob; };
    static HKRow const kRows[] = {
        {L"播放 / 暂停", L"F5", L"Ctrl + Alt + P"},
        {L"停止", L"F6", L"无"},
        {L"上一首", L"Alt + Left", L"Ctrl + Alt + Left"},
        {L"下一首", L"Alt + Right", L"Ctrl + Alt + Right"},
        {L"增大音量", L"Up", L"Ctrl + Alt + Up"},
        {L"减小音量", L"Down", L"Ctrl + Alt + Down"},
        {L"静音", L"M", L"无"},
        {L"桌面歌词锁定", L"无", L"Ctrl + Alt + L"},
    };
    for (int i = 0; i < 8; ++i)
    {
      LVITEMW it{};
      it.mask = LVIF_TEXT;
      it.iItem = i;
      it.pszText = const_cast<LPWSTR>(kRows[i].fn);
      ListView_InsertItem(st.lv_hotkeys, &it);
      ListView_SetItemText(st.lv_hotkeys, i, 1, const_cast<LPWSTR>(kRows[i].local));
      ListView_SetItemText(st.lv_hotkeys, i, 2, const_cast<LPWSTR>(kRows[i].glob));
    }
  }
  mkLbl(3, 7, 179, 29, 14, L"快捷键:");
  addP(3, CreateWindowExW(0, HOTKEY_CLASSW, L"", WS_CHILD | WS_TABSTOP, ox(36), oy(178), ow(82), oh(14), dlg, nullptr, params.instance, nullptr));
  mkLbl(3, 122, 179, 29, 14, L"全局键:");
  addP(3, CreateWindowExW(0, HOTKEY_CLASSW, L"", WS_CHILD | WS_TABSTOP, ox(152), oy(178), ow(82), oh(14), dlg, nullptr, params.instance, nullptr));
  mkBtn(3, 238, 178, 35, 14, L"设置");
  st.chk_hotkeys = mkChk(3, 7, 198, 170, 11, L"启用全局快捷键(播放器后台时也能响应)", st.draft.global_hotkeys_enabled);

  // ==================== Page 4: 视觉效果 (DLG 253) ====================
  mkGrp(4, 7, 7, 266, 58, L"选项");
  mkLbl(4, 13, 18, 53, 13, L"视觉效果类型:");
  st.combo_vis_type = addP(4, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(68), oy(16), ow(90), oh(80), dlg, nullptr, params.instance, nullptr));
  for (wchar_t const* vt : {L"频谱分析", L"示波器", L"关闭视觉效果"})
    SendMessageW(st.combo_vis_type, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(vt));
  SendMessageW(st.combo_vis_type, CB_SETCURSEL, 0, 0);
  mkLbl(4, 166, 18, 36, 13, L"频谱柱数:");
  st.combo_vis_bars = addP(4, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(204), oy(16), ow(60), oh(80), dlg, nullptr, params.instance, nullptr));
  static int const kVisBars[5] = {16, 24, 32, 48, 64};
  int vis_sel = 1;
  for (int i = 0; i < 5; ++i)
  {
    std::wstring bs = std::to_wstring(kVisBars[i]);
    SendMessageW(st.combo_vis_bars, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(bs.c_str()));
    if (kVisBars[i] == st.draft.spectrum_bars) vis_sel = i;
  }
  SendMessageW(st.combo_vis_bars, CB_SETCURSEL, vis_sel, 0);

  mkLbl(4, 13, 35, 53, 13, L"分析显示速度:");
  st.slider_vis_fps = addP(4, CreateWindowExW(0, TRACKBAR_CLASSW, L"", WS_CHILD | WS_TABSTOP | TBS_HORZ | TBS_NOTICKS, ox(67), oy(35), ow(92), oh(13), dlg, reinterpret_cast<HMENU>(detail::kIdVisSpeedSlider), params.instance, nullptr));
  SendMessageW(st.slider_vis_fps, TBM_SETRANGE, TRUE, MAKELPARAM(10, 40));
  SendMessageW(st.slider_vis_fps, TBM_SETPOS, TRUE, 30);
  st.lbl_vis_fps = mkLbl(4, 162, 35, 42, 13, L"30 帧/秒");
  mkLbl(4, 70, 50, 12, 9, L"10");
  mkLbl(4, 146, 50, 12, 9, L"40");

  mkGrp(4, 7, 68, 266, 47, L"频谱分析");
  mkLbl(4, 13, 80, 38, 13, L"配色方案:");
  mkColorBtn(4, 53, 79, 50, 14, L"高峰", 0xFFFF8080);
  mkColorBtn(4, 106, 79, 50, 14, L"顶端", 0xFFFF8080);
  mkColorBtn(4, 159, 79, 50, 14, L"中端", 0xFF008000);
  mkColorBtn(4, 212, 79, 50, 14, L"底端", 0xFF004040);
  st.chk_vis_peak = mkChk(4, 13, 98, 140, 11, L"显示粗的频带(柱状) / 峰值保持", st.draft.spectrum_peak_hold);

  mkGrp(4, 7, 118, 266, 51, L"示波显示");
  mkLbl(4, 13, 131, 38, 13, L"配色方案:");
  mkColorBtn(4, 53, 130, 50, 14, L"波形", 0xFF40D8F0);
  mkLbl(4, 13, 151, 38, 13, L"消逝速度:");
  HWND c_fade = addP(4, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(53), oy(149), ow(65), oh(56), dlg, nullptr, params.instance, nullptr));
  SendMessageW(c_fade, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"中速"));
  SendMessageW(c_fade, CB_SETCURSEL, 0, 0);
  mkChk(4, 141, 151, 88, 11, L"波形逐渐消逝", true);

  mkGrp(4, 7, 173, 178, 34, L"文字显示");
  mkLbl(4, 14, 186, 22, 13, L"颜色:");
  mkColorBtn(4, 38, 185, 50, 14, L"文字", 0xFF345986);
  mkLbl(4, 104, 186, 22, 13, L"字体:");
  mkBtn(4, 127, 185, 50, 14, L"选择");
  mkBtn(4, 221, 192, 52, 14, L"配置文件");

  // ==================== Page 5: 播放列表 (DLG 254) ====================
  mkGrp(5, 7, 7, 266, 75, L"选项");
  st.chk_follow = mkChk(5, 13, 18, 124, 11, L"播放跟随光标", st.draft.follow_cursor);
  st.chk_autoswitch = mkChk(5, 146, 18, 114, 11, L"自动切换列表", st.draft.auto_switch_list);
  st.chk_dblclick_play = mkChk(5, 13, 32, 124, 11, L"双击播放选中曲目", st.draft.dblclick_play);
  st.chk_skip_invalid = mkChk(5, 146, 32, 120, 11, L"载入列表时忽略不存在的文件", st.draft.skip_invalid);
  mkChk(5, 13, 47, 118, 11, L"在每个曲目上提示文件信息", true);
  mkChk(5, 13, 61, 252, 14, L"暂存已读取的文件信息到播放列表中，避免以后载入时重新读取", true);

  mkGrp(5, 7, 85, 266, 47, L"显示");
  mkLbl(5, 13, 96, 22, 13, L"颜色:");
  mkColorBtn(5, 36, 95, 36, 14, L"标题", 0xFFC7D3E2);
  mkColorBtn(5, 72, 95, 36, 14, L"加亮", 0xFFFFFF00);
  mkColorBtn(5, 108, 95, 36, 14, L"序号", 0xFF8AA7CA);
  mkColorBtn(5, 144, 95, 36, 14, L"长度", 0xFF8AA7CA);
  mkColorBtn(5, 36, 111, 36, 14, L"选择", 0xFF222222);
  mkColorBtn(5, 72, 111, 36, 14, L"背景", 0xFF1F314B);
  mkColorBtn(5, 108, 111, 36, 14, L"背景2", 0xFF203656);
  mkLbl(5, 191, 96, 22, 13, L"字体:");
  mkBtn(5, 215, 95, 52, 14, L"选择");
  mkBtn(5, 215, 111, 52, 14, L"配置文件");

  mkGrp(5, 7, 135, 266, 73, L"标题格式");
  st.chk_show_num = mkChk(5, 13, 146, 110, 11, L"在歌曲标题前显示序号", true);
  mkChk(5, 13, 160, 74, 12, L"有标签时的格式:", true);
  mkEd(5, 87, 159, 70, 13, L"%A - %T");
  mkLbl(5, 163, 160, 38, 12, L"默认格式:");
  mkEd(5, 201, 159, 66, 13, L"%F");
  mkLbl(5, 14, 177, 252, 26, L"%F:文件名   %E:扩展名    %P:上层路径  %C:编码      %B:码率\r\n%A:演唱者   %T:标题      %L:专辑      %G:流派      %I:音轨号\r\n%Y:年代     %D:备注      %R:星级");

  // ==================== Page 6: 歌词秀 (DLG 256 + SubTabs) ====================
  st.lrc_sub_tab = addP(6, CreateWindowExW(0, WC_TABCONTROLW, L"", WS_CHILD | WS_TABSTOP, ox(7), oy(4), ow(266), oh(108), dlg, reinterpret_cast<HMENU>(detail::kIdLyricSubTab), params.instance, nullptr));
  {
    TCITEMW tie{};
    tie.mask = TCIF_TEXT;
    tie.pszText = const_cast<LPWSTR>(L"常规"); TabCtrl_InsertItem(st.lrc_sub_tab, 0, &tie);
    tie.pszText = const_cast<LPWSTR>(L"窗口歌词"); TabCtrl_InsertItem(st.lrc_sub_tab, 1, &tie);
    tie.pszText = const_cast<LPWSTR>(L"桌面歌词"); TabCtrl_InsertItem(st.lrc_sub_tab, 2, &tie);
  }
  auto addLrcSub = [&](int s, HWND hw) { st.lrc_sub_ctrls[s].push_back(hw); return hw; };
  // SubTab 0: 常规
  addLrcSub(0, CreateWindowExW(0, L"STATIC", L"对齐方式:", WS_CHILD, ox(16), oy(30), ow(46), oh(13), dlg, nullptr, params.instance, nullptr));
  st.combo_lrc_align = addLrcSub(0, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(66), oy(28), ow(80), oh(60), dlg, nullptr, params.instance, nullptr));
  for (wchar_t const* al : {L"左对齐", L"居中对齐", L"右对齐"})
    SendMessageW(st.combo_lrc_align, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(al));
  SendMessageW(st.combo_lrc_align, CB_SETCURSEL, std::clamp(st.draft.lyric_align, 0, 2), 0);
  st.chk_lrc_karaoke = addLrcSub(0, CreateWindowExW(0, L"BUTTON", L"卡拉 OK 逐字高亮显示当前行歌词", WS_CHILD | WS_TABSTOP | BS_AUTOCHECKBOX, ox(16), oy(52), ow(200), oh(12), dlg, nullptr, params.instance, nullptr));
  SendMessageW(st.chk_lrc_karaoke, BM_SETCHECK, st.draft.lyric_karaoke ? BST_CHECKED : BST_UNCHECKED, 0);
  addLrcSub(0, CreateWindowExW(0, L"STATIC", L"竖直行距:", WS_CHILD, ox(16), oy(74), ow(46), oh(13), dlg, nullptr, params.instance, nullptr));
  st.ed_lrc_space = addLrcSub(0, CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", std::to_wstring(st.draft.lyric_line_space).c_str(), WS_CHILD | WS_TABSTOP | ES_NUMBER, ox(66), oy(72), ow(40), oh(13), dlg, nullptr, params.instance, nullptr));
  addLrcSub(0, CreateWindowExW(0, L"STATIC", L"像素", WS_CHILD, ox(110), oy(74), ow(24), oh(13), dlg, nullptr, params.instance, nullptr));

  // SubTab 1: 窗口歌词
  addLrcSub(1, CreateWindowExW(0, L"STATIC", L"字体:", WS_CHILD, ox(16), oy(30), ow(34), oh(13), dlg, nullptr, params.instance, nullptr));
  st.ed_lrc_font = addLrcSub(1, CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", st.draft.lyric_font_family.c_str(), WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL, ox(52), oy(28), ow(128), oh(13), dlg, nullptr, params.instance, nullptr));
  addLrcSub(1, CreateWindowExW(0, L"STATIC", L"字号:", WS_CHILD, ox(188), oy(30), ow(28), oh(13), dlg, nullptr, params.instance, nullptr));
  st.ed_lrc_size = addLrcSub(1, CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", std::to_wstring(st.draft.lyric_font_size).c_str(), WS_CHILD | WS_TABSTOP | ES_NUMBER, ox(218), oy(28), ow(38), oh(13), dlg, nullptr, params.instance, nullptr));
  addLrcSub(1, CreateWindowExW(0, L"STATIC", L"颜色:", WS_CHILD, ox(16), oy(58), ow(34), oh(13), dlg, nullptr, params.instance, nullptr));
  // Fixed color button IDs: +0 lyric_text, +1 lyric_hi, +2 lyric_bg
  {
    UINT_PTR c0 = detail::kIdColorBtnBase + 0;
    UINT_PTR c1 = detail::kIdColorBtnBase + 1;
    UINT_PTR c2 = detail::kIdColorBtnBase + 2;
    next_color_id = std::max(next_color_id, c2 + 1);
    st.color_btns.push_back({c0, st.draft.lyric_color_text, L"普通"});
    st.color_btns.push_back({c1, st.draft.lyric_color_hilight, L"加亮"});
    st.color_btns.push_back({c2, st.draft.lyric_color_bg, L"背景"});
    addLrcSub(1, CreateWindowExW(0, L"BUTTON", L"普通", WS_CHILD | WS_TABSTOP | BS_OWNERDRAW, ox(52), oy(56), ow(48), oh(15), dlg, reinterpret_cast<HMENU>(c0), params.instance, nullptr));
    addLrcSub(1, CreateWindowExW(0, L"BUTTON", L"加亮", WS_CHILD | WS_TABSTOP | BS_OWNERDRAW, ox(106), oy(56), ow(48), oh(15), dlg, reinterpret_cast<HMENU>(c1), params.instance, nullptr));
    addLrcSub(1, CreateWindowExW(0, L"BUTTON", L"背景", WS_CHILD | WS_TABSTOP | BS_OWNERDRAW, ox(160), oy(56), ow(48), oh(15), dlg, reinterpret_cast<HMENU>(c2), params.instance, nullptr));
  }

  // SubTab 2: 桌面歌词
  addLrcSub(2, CreateWindowExW(0, L"STATIC", L"字体:", WS_CHILD, ox(16), oy(30), ow(34), oh(13), dlg, nullptr, params.instance, nullptr));
  st.ed_desk_font = addLrcSub(2, CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", st.draft.desklrc_font_family.c_str(), WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL, ox(52), oy(28), ow(128), oh(13), dlg, nullptr, params.instance, nullptr));
  addLrcSub(2, CreateWindowExW(0, L"STATIC", L"字号:", WS_CHILD, ox(188), oy(30), ow(28), oh(13), dlg, nullptr, params.instance, nullptr));
  st.ed_desk_size = addLrcSub(2, CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", std::to_wstring(st.draft.desklrc_font_size).c_str(), WS_CHILD | WS_TABSTOP | ES_NUMBER, ox(218), oy(28), ow(38), oh(13), dlg, nullptr, params.instance, nullptr));
  addLrcSub(2, CreateWindowExW(0, L"STATIC", L"颜色:", WS_CHILD, ox(16), oy(56), ow(34), oh(13), dlg, nullptr, params.instance, nullptr));
  {
    UINT_PTR c3 = detail::kIdColorBtnBase + 3;
    UINT_PTR c4 = detail::kIdColorBtnBase + 4;
    next_color_id = std::max(next_color_id, c4 + 1);
    st.color_btns.push_back({c3, st.draft.desklrc_color_text, L"未唱"});
    st.color_btns.push_back({c4, st.draft.desklrc_color_hilight, L"已唱"});
    addLrcSub(2, CreateWindowExW(0, L"BUTTON", L"未唱", WS_CHILD | WS_TABSTOP | BS_OWNERDRAW, ox(52), oy(54), ow(52), oh(15), dlg, reinterpret_cast<HMENU>(c3), params.instance, nullptr));
    addLrcSub(2, CreateWindowExW(0, L"BUTTON", L"已唱", WS_CHILD | WS_TABSTOP | BS_OWNERDRAW, ox(110), oy(54), ow(52), oh(15), dlg, reinterpret_cast<HMENU>(c4), params.instance, nullptr));
  }
  st.chk_desk_outline = addLrcSub(2, CreateWindowExW(0, L"BUTTON", L"启用文字描边", WS_CHILD | WS_TABSTOP | BS_AUTOCHECKBOX, ox(16), oy(80), ow(96), oh(12), dlg, nullptr, params.instance, nullptr));
  SendMessageW(st.chk_desk_outline, BM_SETCHECK, st.draft.desklrc_outline ? BST_CHECKED : BST_UNCHECKED, 0);
  st.chk_desk_twoline = addLrcSub(2, CreateWindowExW(0, L"BUTTON", L"双行桌面歌词", WS_CHILD | WS_TABSTOP | BS_AUTOCHECKBOX, ox(124), oy(80), ow(96), oh(12), dlg, nullptr, params.instance, nullptr));
  SendMessageW(st.chk_desk_twoline, BM_SETCHECK, st.draft.desklrc_two_lines ? BST_CHECKED : BST_UNCHECKED, 0);

  mkGrp(6, 7, 116, 266, 78, L"选项");
  mkChk(6, 13, 127, 120, 10, L"播放音频文件时自动载入歌词", true);
  mkChk(6, 146, 127, 120, 10, L"载入时剪裁行首和行尾的空格", true);
  mkChk(6, 13, 140, 116, 10, L"自动嵌入歌词到音频文件", false);
  mkChk(6, 146, 140, 120, 10, L"不从音频文件中载入内嵌歌词", false);
  mkChk(6, 13, 153, 168, 10, L"有歌词时自动显示歌词秀，否则自动隐藏", false);
  mkChk(6, 13, 166, 248, 10, L"左键拖动歌词来定位播放(提示:用方向键可以实现单句歌词跳跃)", true);
  mkChk(6, 13, 179, 120, 10, L"用行压缩方式保存以减小大小", false);
  mkLbl(6, 7, 199, 266, 10, L"歌词搜索顺序: 歌曲内嵌歌词 -> 歌词关联 -> 本地搜索 -> 在线搜索");

  // ==================== Page 7: 歌词搜索 (DLG 257) ====================
  mkGrp(7, 7, 7, 266, 73, L"本地搜索(选中表示同时搜索子文件夹，上下移动来设置搜索顺序)");
  st.lv_lrc_dirs = addP(7, CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"", WS_CHILD | WS_TABSTOP | LVS_REPORT | LVS_NOCOLUMNHEADER, ox(13), oy(18), ow(234), oh(56), dlg, nullptr, params.instance, nullptr));
  mkBtn(7, 251, 18, 15, 14, L"+");
  mkBtn(7, 251, 32, 15, 14, L"-");
  mkBtn(7, 251, 46, 15, 14, L"↑");
  mkBtn(7, 251, 60, 15, 14, L"↓");

  mkGrp(7, 7, 83, 266, 125, L"在线搜索");
  mkLbl(7, 14, 95, 45, 13, L"歌词服务器:");
  HWND c_srv = addP(7, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(60), oy(93), ow(170), oh(57), dlg, nullptr, params.instance, nullptr));
  SendMessageW(c_srv, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"未启用网络模块 (预留 WinHTTP)"));
  SendMessageW(c_srv, CB_SETCURSEL, 0, 0);
  st.chk_lrc_auto = mkChk(7, 13, 111, 120, 10, L"播放音频文件时自动在线搜索", st.draft.lyric_search_auto);
  EnableWindow(st.chk_lrc_auto, FALSE);
  mkChk(7, 146, 111, 120, 10, L"当歌曲信息完整时才自动搜索", true);
  mkChk(7, 13, 124, 130, 10, L"有多个可选下载时自动选择最佳", true);
  mkChk(7, 13, 137, 120, 10, L"下载后与音频文件进行关联", true);
  mkChk(7, 13, 150, 120, 10, L"自动覆盖已存在的歌词文件", false);
  mkChk(7, 13, 163, 128, 10, L"保存成与歌曲文件相同的文件名", true);
  st.chk_lrc_save_song = mkChk(7, 13, 176, 120, 10, L"保存到歌曲所在的文件夹", st.draft.lyric_search_save_to_song_dir);
  mkLbl(7, 18, 190, 74, 10, L"保存到其它文件夹:");
  st.ed_lrc_dirs = mkEd(7, 94, 188, 152, 13, st.draft.lyric_search_dirs);
  mkBtn(7, 250, 188, 16, 13, L"...");

  // ==================== Page 8: 音频设备 (DLG 260) ====================
  mkLbl(8, 7, 8, 38, 13, L"输出方式:");
  st.rad_shared = addP(8, CreateWindowExW(0, L"BUTTON", L"共享输出模式 (DirectSound / WASAPI Shared)", WS_CHILD | WS_TABSTOP | BS_AUTORADIOBUTTON | WS_GROUP, ox(48), oy(7), ow(150), oh(13), dlg, reinterpret_cast<HMENU>(detail::kIdRadioShared), params.instance, nullptr));
  st.rad_wasapi = addP(8, CreateWindowExW(0, L"BUTTON", L"WASAPI 独占模式", WS_CHILD | WS_TABSTOP | BS_AUTORADIOBUTTON, ox(200), oy(7), ow(74), oh(13), dlg, reinterpret_cast<HMENU>(detail::kIdRadioWasapi), params.instance, nullptr));
  bool const is_wasapi = (st.draft.output_mode == tt::audio::OutputMode::WasapiExclusive);
  SendMessageW(is_wasapi ? st.rad_wasapi : st.rad_shared, BM_SETCHECK, BST_CHECKED, 0);

  mkLbl(8, 7, 26, 38, 13, L"输出设备:");
  st.combo_dev = addP(8, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(48), oy(24), ow(225), oh(120), dlg, nullptr, params.instance, nullptr));
  detail::populateOptDevices(st, is_wasapi);

  mkLbl(8, 7, 45, 38, 13, L"缓冲长度:");
  st.ed_dev_buf = mkEd(8, 48, 43, 46, 13, std::to_wstring(st.draft.buffer_ms), ES_NUMBER);
  mkLbl(8, 98, 45, 22, 13, L"毫秒");
  mkLbl(8, 7, 64, 38, 13, L"输出格式:");
  HWND c_fmt = addP(8, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(48), oy(62), ow(74), oh(72), dlg, nullptr, params.instance, nullptr));
  for (wchar_t const* fm : {L"16位 浮点/PCM", L"24位", L"32位浮点"})
    SendMessageW(c_fmt, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(fm));
  SendMessageW(c_fmt, CB_SETCURSEL, 2, 0);
  mkChk(8, 128, 64, 48, 12, L"高频抖动", false);

  st.lv_dev_info = addP(8, CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"", WS_CHILD | WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL, ox(7), oy(86), ow(266), oh(88), dlg, nullptr, params.instance, nullptr));
  ListView_SetExtendedListViewStyle(st.lv_dev_info, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
  {
    LVCOLUMNW col{};
    col.mask = LVCF_TEXT | LVCF_WIDTH;
    col.cx = ow(180); col.pszText = const_cast<LPWSTR>(L"音频设备 / 模式"); ListView_InsertColumn(st.lv_dev_info, 0, &col);
    col.cx = ow(80); col.pszText = const_cast<LPWSTR>(L"状态"); ListView_InsertColumn(st.lv_dev_info, 1, &col);
    if (params.shared_devices)
    {
      for (size_t i = 0; i < params.shared_devices->size(); ++i)
      {
        LVITEMW it{};
        it.mask = LVIF_TEXT;
        it.iItem = static_cast<int>(i);
        it.pszText = const_cast<LPWSTR>((*params.shared_devices)[i].name.c_str());
        ListView_InsertItem(st.lv_dev_info, &it);
        ListView_SetItemText(st.lv_dev_info, static_cast<int>(i), 1, const_cast<LPWSTR>(L"可用"));
      }
    }
  }
  mkLbl(8, 7, 181, 266, 24, L"提示: 上述所有输出设备切换都在重新播放时生效；WASAPI 独占模式绕过系统混音器。");

  // ==================== Page 9: 皮肤 (DLG 261) ====================
  mkLbl(9, 7, 7, 68, 10, L"请选择程序皮肤:");
  st.list_skins = addP(9, CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", L"", WS_CHILD | WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT, ox(7), oy(18), ow(80), oh(172), dlg, reinterpret_cast<HMENU>(detail::kIdSkinList), params.instance, nullptr));
  st.skin_paths.push_back(L"<DEFAULT_SKIN>");
  SendMessageW(st.list_skins, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"<默认皮肤>"));
  int active_skin_idx = 0;
  for (auto const& sp : params.skin_files)
  {
    int const idx = static_cast<int>(st.skin_paths.size());
    st.skin_paths.push_back(sp.wstring());
    std::wstring label = sp.stem().wstring();
    SendMessageW(st.list_skins, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
    if (sp.wstring() == st.draft.skin_path)
      active_skin_idx = idx;
  }
  SendMessageW(st.list_skins, LB_SETCURSEL, active_skin_idx, 0);
  mkBtn(9, 7, 194, 38, 14, L"套用", detail::kIdSkinApply);
  mkBtn(9, 49, 194, 38, 14, L"删除", detail::kIdSkinDelete);

  mkLbl(9, 93, 7, 40, 10, L"皮肤预览:");
  st.lbl_skin_name = mkLbl(9, 134, 7, 139, 10, L"", SS_RIGHT);
  st.skin_preview_box = addP(9, CreateWindowExW(0, L"STATIC", L"", WS_CHILD | SS_OWNERDRAW, ox(93), oy(18), ow(180), oh(136), dlg, reinterpret_cast<HMENU>(detail::kIdSkinPreview), params.instance, nullptr));
  mkLbl(9, 93, 159, 30, 10, L"作  者:");
  st.lbl_skin_author = mkLbl(9, 125, 159, 148, 10, L"");
  mkLbl(9, 93, 171, 30, 10, L"主  页:");
  st.lbl_skin_url = mkLbl(9, 125, 171, 148, 10, L"");
  mkLbl(9, 93, 183, 30, 10, L"邮  箱:");
  st.lbl_skin_email = mkLbl(9, 125, 183, 148, 10, L"");
  detail::updateSkinSelectionPreview(st);

  // ==================== Page 10: 全屏显示 (DLG 263) ====================
  mkGrp(10, 7, 7, 266, 54, L"视觉效果与歌词同屏显示");
  mkLbl(10, 13, 20, 44, 12, L"星空帧率:");
  st.combo_star_fps = addP(10, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(60), oy(18), ow(78), oh(64), dlg, nullptr, params.instance, nullptr));
  static int const kFpsOpts[3] = {30, 60, 120};
  int fps_sel = 1;
  for (int i = 0; i < 3; ++i)
  {
    std::wstring fs = std::to_wstring(kFpsOpts[i]) + L" FPS";
    SendMessageW(st.combo_star_fps, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(fs.c_str()));
    if (kFpsOpts[i] == st.draft.starfield_fps) fps_sel = i;
  }
  SendMessageW(st.combo_star_fps, CB_SETCURSEL, fps_sel, 0);
  mkChk(10, 149, 20, 118, 11, L"对所有视觉效果使用统一设置", true);
  mkLbl(10, 13, 38, 76, 12, L"视觉效果与歌词位置:");
  HWND c_pos = addP(10, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(91), oy(36), ow(47), oh(55), dlg, nullptr, params.instance, nullptr));
  SendMessageW(c_pos, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"叠加"));
  SendMessageW(c_pos, CB_SETCURSEL, 0, 0);
  mkLbl(10, 149, 38, 51, 12, L"歌词占据屏幕:");
  HWND c_pct = addP(10, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(202), oy(36), ow(65), oh(55), dlg, nullptr, params.instance, nullptr));
  SendMessageW(c_pct, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"100%"));
  SendMessageW(c_pct, CB_SETCURSEL, 0, 0);

  mkGrp(10, 7, 66, 266, 95, L"歌词全屏显示");
  st.chk_star_lyric = mkChk(10, 13, 80, 130, 11, L"全屏星空叠加显示同步歌词", st.draft.starfield_show_lyric);
  mkChk(10, 146, 80, 112, 11, L"卡拉OK方式显示当前行歌词", true);
  mkChk(10, 13, 96, 112, 11, L"淡入淡出当前行的歌词", true);
  mkChk(10, 146, 96, 120, 11, L"自动调整字体以适应歌词宽度", true);

  // ==================== Bottom bar (original buttons, no links) ====================
  CreateWindowExW(0, L"BUTTON", L"全部保存", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, px(326), px(396), px(82), px(25), dlg, reinterpret_cast<HMENU>(IDOK), params.instance, nullptr);
  CreateWindowExW(0, L"BUTTON", L"全部重置", WS_CHILD | WS_VISIBLE | WS_TABSTOP, px(414), px(396), px(82), px(25), dlg, reinterpret_cast<HMENU>(detail::kIdResetAll), params.instance, nullptr);
  CreateWindowExW(0, L"BUTTON", L"关闭", WS_CHILD | WS_VISIBLE | WS_TABSTOP, px(502), px(396), px(80), px(25), dlg, reinterpret_cast<HMENU>(IDCANCEL), params.instance, nullptr);

  HFONT font = detail::createOptDialogFont(dpi, params.config->font_family);
  EnumChildWindows(
      dlg,
      [](HWND child, LPARAM lp) -> BOOL {
        SendMessageW(child, WM_SETFONT, static_cast<WPARAM>(lp), TRUE);
        return TRUE;
      },
      reinterpret_cast<LPARAM>(font));

  detail::showOptPage(st, init_pg);

  if (params.owner)
    EnableWindow(params.owner, FALSE);
  ShowWindow(dlg, SW_SHOW);

  MSG msg{};
  while (!st.done && GetMessageW(&msg, nullptr, 0, 0) > 0)
  {
    if (IsWindow(dlg))
    {
      RECT cur_rc{};
      if (GetWindowRect(dlg, &cur_rc))
      {
        last_pos = {cur_rc.left, cur_rc.top};
        has_last_pos = true;
      }
    }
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
  if (params.owner)
  {
    EnableWindow(params.owner, TRUE);
    SetForegroundWindow(params.owner);
  }

  if (st.skin_preview_bmp) DeleteObject(st.skin_preview_bmp);
  if (st.title_font) DeleteObject(st.title_font);
  if (st.sub_font) DeleteObject(st.sub_font);
  if (font) DeleteObject(font);
  return st.accepted;
}

} // namespace tt::app
