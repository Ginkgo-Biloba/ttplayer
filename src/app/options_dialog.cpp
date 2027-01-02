#include "app/options_dialog.hpp"
#include "core/fonts.hpp"
#include "core/logger.hpp"
#include "core/text.hpp"
#include "render/skin_renderer.hpp"
#include "skin/skin_archive.hpp"
#include "skin/skin_model.hpp"
#include "skin_viewer/resource_ids.hpp"
#include "win/dpi.hpp"
#include "win/theme.hpp"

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
constexpr UINT_PTR kIdLyricSubTab = 304;
constexpr UINT_PTR kIdDeskBtnFont = 330;
constexpr UINT_PTR kIdDeskBtnPreset = 331;
constexpr UINT_PTR kIdWinBtnFont = 332;
constexpr UINT_PTR kIdDeskChkOutline = 333;
constexpr UINT_PTR kIdDeskChkShowBg = 334;
constexpr UINT_PTR kIdDeskComboLines = 335;
constexpr UINT_PTR kIdBtnUiFont = 336;
constexpr UINT_PTR kIdVisSpeedSlider = 305;
constexpr UINT_PTR kIdHkSet = 306;
constexpr UINT_PTR kIdHkReset = 307;
constexpr UINT_PTR kIdComboOutChannels = 310;
constexpr UINT_PTR kIdComboResample = 311;
constexpr UINT_PTR kIdComboDevice = 312;
constexpr UINT_PTR kIdChkNormMatrix = 313;
constexpr UINT_PTR kIdComboResampleQ = 314;
constexpr UINT_PTR kIdChkTagFormat = 317;
constexpr UINT_PTR kIdVisSubTab = 318;
constexpr UINT_PTR kIdFsVisualCombo = 320;
constexpr UINT_PTR kIdFsUnifiedChk = 321;
constexpr UINT_PTR kIdFsPosCombo = 322;
constexpr UINT_PTR kIdFsPctCombo = 323;

struct IntOption {
  int value;
  wchar_t const* label;
};

constexpr std::array<IntOption, 3> kReadInfoOptions = {{
    {0, L"显示"},
    {1, L"添加"},
    {2, L"播放"},
}};

constexpr std::array<IntOption, 3> kThemeOptions = {{
    {0, L"自动"},
    {1, L"浅色"},
    {2, L"深色"},
}};

constexpr std::array<IntOption, 9> kUiScaleOptions = {{
    {0, L"跟随系统"},
    {100, L"100%"},
    {125, L"125%"},
    {150, L"150%"},
    {200, L"200%"},
    {225, L"225%"},
    {250, L"250%"},
    {300, L"300%"},
    {400, L"400%"},
}};

constexpr std::array kVisBarOptions = {128, 256, 512};
constexpr std::array kVisScopeSampleOptions = {384, 512, 768, 1024};

constexpr std::array<IntOption, 12> kResampleRateOptions = {{
    {0, L"源输入"},
    {8000, L"8000 Hz"},
    {11025, L"11025 Hz"},
    {16000, L"16000 Hz"},
    {22050, L"22050 Hz"},
    {24000, L"24000 Hz"},
    {32000, L"32000 Hz"},
    {44100, L"44100 Hz"},
    {48000, L"48000 Hz"},
    {64000, L"64000 Hz"},
    {88200, L"88200 Hz"},
    {96000, L"96000 Hz"},
}};

constexpr std::array<wchar_t const*, 4> kFsVisualTypeLabels = {
    L"梦幻星空", L"频谱分析", L"示波显示", L"专辑封面",
};
constexpr std::array<wchar_t const*, 5> kFsPosLabels = {
    L"重叠", L"并列(歌词在上)", L"并列(歌词在下)", L"并列(歌词在左)", L"并列(歌词在右)",
};
constexpr std::array<int, 10> kFsLyricPctOptions = {10, 20, 25, 30, 40, 50, 60, 70, 80, 100};
constexpr std::array<wchar_t const*, 4> kFsScrollLabels = {
    L"垂直滚动", L"水平滚动", L"双行显示", L"单行居中",
};
constexpr std::array<wchar_t const*, 3> kFsAlignLabels = {
    L"左对齐", L"居中", L"右对齐",
};
constexpr std::array<wchar_t const*, 4> kFsFadeLabels = {
    L"无", L"1/16 高度", L"1/8 高度", L"1/4 高度",
};

// Color picker buttons (IDs 500..514)
constexpr UINT_PTR kIdColorBtnBase = 500;
constexpr UINT_PTR kIdDeskColorOutline = 505;
constexpr UINT_PTR kIdDeskColorBg = 506;
constexpr UINT_PTR kIdColorBtnEnd = 550;
constexpr UINT_PTR kIdPlColorText = 510;
constexpr UINT_PTR kIdPlColorHilight = 511;
constexpr UINT_PTR kIdPlColorDuration = 512;
constexpr UINT_PTR kIdPlColorSelect = 513;
constexpr UINT_PTR kIdPlColorBg = 514;
constexpr UINT_PTR kIdPlColorBg2 = 515;
constexpr UINT_PTR kIdVisColorPeak = 520;
constexpr UINT_PTR kIdVisColorTop = 521;
constexpr UINT_PTR kIdVisColorMid = 522;
constexpr UINT_PTR kIdVisColorBtm = 523;
constexpr UINT_PTR kIdVisColorWave = 524;
constexpr UINT_PTR kIdVisColorText = 525;
constexpr UINT_PTR kIdFsColorText = 530;
constexpr UINT_PTR kIdFsColorHilight = 531;
constexpr UINT_PTR kIdFsColorBg = 532;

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

struct NumSpinBinding {
  HWND edit = nullptr;
  HWND spin = nullptr;
  double min_val = 0.0;
  double max_val = 100.0;
  double step = 1.0;
  bool is_float = false;
  int float_decimals = 1;
};

struct OptDialogState {
  OptionsDialogParams params;
  PlayerConfig draft;
  tt::skin::PlaylistColors draft_pl_colors;
  tt::skin::VisualColors draft_vis_colors;
  tt::skin::LyricColors draft_lrc_colors;
  PlayerConfig base_config;
  tt::skin::PlaylistColors base_pl_colors;
  tt::skin::VisualColors base_vis_colors;
  tt::skin::LyricColors base_lrc_colors;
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
  HWND combo_ui_theme = nullptr;
  HWND combo_ui_scale = nullptr;
  HWND chk_snap = nullptr;
  HWND ed_snap_px = nullptr;
  HWND chk_scroll_taskbar = nullptr;
  HWND chk_title_slide = nullptr;
  HWND ed_scroll_sec = nullptr;
  // Page 1: 常规
  HWND chk_cmd_clear = nullptr;
  HWND chk_cmd_target = nullptr;
  HWND ed_cmd_target = nullptr;

  // Page 2: 播放
  HWND chk_auto_play = nullptr;
  HWND chk_resume_play = nullptr;
  HWND chk_stop_on_error = nullptr;
  HWND ed_track_interval = nullptr;
  HWND combo_priority = nullptr;
  HWND ed_speed = nullptr;
  HWND chk_rg_enable = nullptr;
  HWND combo_rg_mode = nullptr;
  HWND ed_rg_preamp = nullptr;
  bool syncing_skin_ui = false;

  // Page 3: 快捷键
  HWND lv_hotkeys = nullptr;
  HWND hk_local = nullptr;
  HWND hk_global = nullptr;
  HWND btn_hk_set = nullptr;
  HWND btn_hk_reset = nullptr;
  HWND chk_hotkeys = nullptr;
  int hk_selected_row = -1;

  // Page 4: 视觉效果
  HWND combo_vis_type = nullptr;
  HWND slider_vis_fps = nullptr;
  HWND lbl_vis_fps = nullptr;
  HWND vis_sub_tab = nullptr;
  std::vector<HWND> vis_sub_ctrls[3];
  HWND combo_vis_dream_pixels = nullptr;
  HWND combo_vis_bars = nullptr;
  HWND chk_vis_peak = nullptr;
  HWND combo_vis_fade = nullptr;
  HWND combo_vis_scope_samples = nullptr;
  HWND ed_vis_scope_width = nullptr;

  // Page 5: 播放列表
  HWND chk_drag_drop = nullptr;
  HWND chk_disable_del = nullptr;
  HWND chk_skip_invalid = nullptr;
  HWND chk_item_tips = nullptr;
  HWND combo_read_info = nullptr;
  HWND chk_show_num = nullptr;
  HWND chk_tag_format = nullptr;
  HWND ed_tag_format = nullptr;
  HWND ed_default_format = nullptr;
  HWND ed_pl_font = nullptr;
  HWND ed_pl_font_size = nullptr;

  // Page 6: 歌词秀
  HWND lrc_sub_tab = nullptr;
  std::vector<HWND> lrc_sub_ctrls[2];
  // SubTab 0: 窗口模式
  HWND combo_lrc_align = nullptr;
  HWND combo_lrc_fade = nullptr;
  HWND ed_lrc_space = nullptr;
  HWND ed_win_lrc_font = nullptr;
  HWND ed_win_lrc_size = nullptr;
  HWND chk_lrc_fade_cur = nullptr;
  HWND chk_lrc_karaoke = nullptr;
  HWND chk_lrc_trans = nullptr;
  HWND chk_lrc_trans_skin = nullptr;
  HWND chk_lrc_auto_width = nullptr;
  // SubTab 1: 桌面模式
  HWND combo_desk_lines = nullptr;
  HWND combo_desk_align = nullptr;
  HWND chk_desk_karaoke = nullptr;
  HWND chk_desk_auto_width = nullptr;
  HWND chk_desk_unlock_close = nullptr;
  HWND ed_desk_lrc_font = nullptr;
  HWND ed_desk_lrc_size = nullptr;
  HWND chk_desk_outline = nullptr;
  HWND btn_desk_color_outline = nullptr;
  // SubTab 1: 桌面模式
  HWND chk_desk_shadow = nullptr;
  HWND chk_desk_show_bg = nullptr;
  HWND btn_desk_color_bg = nullptr;
  HWND slider_desk_text_alpha = nullptr;
  HWND slider_desk_bg_alpha = nullptr;
  // Shared bottom options
  HWND chk_lrc_auto_load = nullptr;
  HWND chk_lrc_trim_spaces = nullptr;
  HWND chk_lrc_dont_load_tag = nullptr;
  HWND chk_lrc_auto_show = nullptr;
  HWND chk_lrc_drag_seek = nullptr;
  HWND chk_lrc_save_compress = nullptr;
  HWND combo_lrc_save_mod = nullptr;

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
  HWND combo_downmix = nullptr;
  HWND chk_norm_matrix = nullptr;
  HWND combo_resample = nullptr;
  HWND combo_resample_q = nullptr;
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
  HWND combo_fs_visual = nullptr;
  HWND chk_fs_unified = nullptr;
  HWND combo_fs_pos = nullptr;
  HWND combo_fs_pct = nullptr;
  int fs_active_slot = 0;
  HWND ed_fs_font_size = nullptr;
  HWND combo_fs_align = nullptr;
  HWND combo_fs_fade = nullptr;
  HWND ed_fs_space = nullptr;
  HWND chk_fs_fade_cur = nullptr;
  HWND chk_fs_karaoke = nullptr;
  HWND chk_fs_trans = nullptr;
  HWND chk_fs_autofont = nullptr;
  HWND ed_fs_font = nullptr;
  HWND ed_fs_render_scale = nullptr;
  HWND combo_fs_display_mode = nullptr;

  std::vector<ColorBtnBinding> color_btns;
  std::vector<NumSpinBinding> num_spins;
  bool accepted = false;
  bool done = false;
  bool is_dark = false;
  HBRUSH dark_bg_brush = nullptr;
  HBRUSH dark_edit_brush = nullptr;
};

void showOptPage(OptDialogState& st, int page)
{
  st.current_page = std::clamp(page, 0, kOptPageCount - 1);
  // Hide non-active pages first to minimize overlap artifacts during rapid switching.
  for (int p = 0; p < kOptPageCount; ++p)
  {
    if (p == st.current_page)
      continue;
    for (HWND h : st.page_ctrls[p])
      ShowWindow(h, SW_HIDE);
  }
  for (HWND h : st.page_ctrls[st.current_page])
    ShowWindow(h, SW_SHOW);
  if (st.current_page == 4 && st.vis_sub_tab)
  {
    int const sub = std::clamp(TabCtrl_GetCurSel(st.vis_sub_tab), 0, 2);
    for (int s = 0; s < 3; ++s)
    {
      int const scmd = (s == sub) ? SW_SHOW : SW_HIDE;
      for (HWND h : st.vis_sub_ctrls[s])
        ShowWindow(h, scmd);
    }
  }
  else
  {
    for (int s = 0; s < 3; ++s)
    {
      for (HWND h : st.vis_sub_ctrls[s])
        ShowWindow(h, SW_HIDE);
    }
  }
  if (st.current_page == 6 && st.lrc_sub_tab)
  {
    int const sub = std::clamp(TabCtrl_GetCurSel(st.lrc_sub_tab), 0, 1);
    for (int s = 0; s < 2; ++s)
    {
      int const scmd = (s == sub) ? SW_SHOW : SW_HIDE;
      for (HWND h : st.lrc_sub_ctrls[s])
        ShowWindow(h, scmd);
    }
    bool const win_mode = (sub == 0);
    if (st.chk_lrc_auto_show)
    {
      EnableWindow(st.chk_lrc_auto_show, TRUE);
      InvalidateRect(st.chk_lrc_auto_show, nullptr, TRUE);
      UpdateWindow(st.chk_lrc_auto_show);
    }
    if (st.chk_lrc_drag_seek)
    {
      EnableWindow(st.chk_lrc_drag_seek, win_mode ? TRUE : FALSE);
      InvalidateRect(st.chk_lrc_drag_seek, nullptr, TRUE);
      UpdateWindow(st.chk_lrc_drag_seek);
    }
  }
  else
  {
    for (int s = 0; s < 2; ++s)
    {
      for (HWND h : st.lrc_sub_ctrls[s])
        ShowWindow(h, SW_HIDE);
    }
  }
  if (st.page_header)
  {
    if (HWND dlg = GetParent(st.page_header))
      RedrawWindow(dlg, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    else
      InvalidateRect(st.page_header, nullptr, FALSE);
  }
}

void showVisSubTab(OptDialogState& st, int sub)
{
  sub = std::clamp(sub, 0, 2);
  for (int s = 0; s < 3; ++s)
  {
    int const cmd = (st.current_page == 4 && s == sub) ? SW_SHOW : SW_HIDE;
    for (HWND h : st.vis_sub_ctrls[s])
      ShowWindow(h, cmd);
  }
}

void showLyricSubTab(OptDialogState& st, int sub)
{
  sub = std::clamp(sub, 0, 1);
  for (int s = 0; s < 2; ++s)
  {
    int const cmd = (st.current_page == 6 && s == sub) ? SW_SHOW : SW_HIDE;
    for (HWND h : st.lrc_sub_ctrls[s])
      ShowWindow(h, cmd);
  }
  bool const win_mode = (sub == 0);
  if (st.chk_lrc_auto_show)
  {
    EnableWindow(st.chk_lrc_auto_show, TRUE);
    InvalidateRect(st.chk_lrc_auto_show, nullptr, TRUE);
    UpdateWindow(st.chk_lrc_auto_show);
  }
  if (st.chk_lrc_drag_seek)
  {
    EnableWindow(st.chk_lrc_drag_seek, win_mode ? TRUE : FALSE);
    InvalidateRect(st.chk_lrc_drag_seek, nullptr, TRUE);
    UpdateWindow(st.chk_lrc_drag_seek);
  }
}

void populateOptDeviceProps(OptDialogState& st)
{
  if (!st.lv_dev_info)
    return;
  ListView_DeleteAllItems(st.lv_dev_info);
  bool const wasapi = (SendMessageW(st.rad_wasapi, BM_GETCHECK, 0, 0) == BST_CHECKED);
  auto const* list = wasapi ? st.params.wasapi_devices : st.params.shared_devices;
  int const dsel = st.combo_dev ? static_cast<int>(SendMessageW(st.combo_dev, CB_GETCURSEL, 0, 0)) : -1;

  auto addRow = [&](wchar_t const* key, std::wstring const& val) {
    LVITEMW it{};
    it.mask = LVIF_TEXT;
    it.iItem = ListView_GetItemCount(st.lv_dev_info);
    it.pszText = const_cast<LPWSTR>(key);
    int const idx = ListView_InsertItem(st.lv_dev_info, &it);
    ListView_SetItemText(st.lv_dev_info, idx, 1, const_cast<LPWSTR>(val.c_str()));
  };

  addRow(L"设备类型", wasapi ? L"WASAPI (独占)" : L"DirectSound (共享)");
  if (list && dsel >= 0 && dsel < static_cast<int>(list->size()))
  {
    auto const& dev = (*list)[static_cast<size_t>(dsel)];
    addRow(L"设备名称", dev.name);
    addRow(L"设备 ID", dev.id < 0 ? L"默认 (-1)" : std::to_wstring(dev.id));
    addRow(L"默认设备", dev.is_default ? L"是" : L"否");
    if (dev.is_wasapi)
    {
      if (dev.mix_freq > 0)
        addRow(L"混音采样", std::to_wstring(dev.mix_freq) + L" Hz");
      if (dev.mix_chans > 0)
        addRow(L"声道数量", std::to_wstring(dev.mix_chans) + L" 声道");
    }
    else
    {
      if (dev.mix_freq > 0)
        addRow(L"当前采样", std::to_wstring(dev.mix_freq) + L" Hz");
      if (dev.speakers > 0)
        addRow(L"扬声器数", std::to_wstring(dev.speakers));
      if (dev.latency_ms > 0)
        addRow(L"平均延迟", std::to_wstring(dev.latency_ms) + L" ms");
      if (dev.min_buf_ms > 0)
        addRow(L"最小缓冲", std::to_wstring(dev.min_buf_ms) + L" ms");
      if (dev.mix_freq > 0)
        addRow(L"驱动认证", dev.certified ? L"是" : L"否");
    }
  }
  else
  {
    addRow(L"设备名称", L"默认音频设备");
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
    if (!st.draft.output_device_uid.empty())
    {
      std::wstring const& uid = !(*list)[i].driver.empty() ? (*list)[i].driver : (*list)[i].name;
      if ((*list)[i].id != -1 && uid == st.draft.output_device_uid)
        sel = static_cast<int>(i);
    }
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
  if (st.combo_ui_theme)
  {
    size_t const tsel = static_cast<size_t>(SendMessageW(st.combo_ui_theme, CB_GETCURSEL, 0, 0));
    if (tsel < kThemeOptions.size())
      st.draft.ui_theme = kThemeOptions[tsel].value;
  }
  {
    size_t const ssel = static_cast<size_t>(SendMessageW(st.combo_ui_scale, CB_GETCURSEL, 0, 0));
    if (ssel < kUiScaleOptions.size())
      st.draft.ui_scale_percent = kUiScaleOptions[ssel].value;
  }
  st.draft.snap_windows = isChk(st.chk_snap);
  st.draft.snap_px = std::clamp(_wtoi(getOptEditStr(st.ed_snap_px).c_str()), 0, 50);
  st.draft.scroll_taskbar_title = isChk(st.chk_scroll_taskbar);
  st.draft.title_slide_enabled = isChk(st.chk_title_slide);
  st.draft.title_slide_sec = std::clamp(_wtoi(getOptEditStr(st.ed_scroll_sec).c_str()), 1, 60);

  st.draft.cmdline_clear_playlist = isChk(st.chk_cmd_clear);
  st.draft.cmdline_target_list = isChk(st.chk_cmd_target) ? getOptEditStr(st.ed_cmd_target) : L"";

  // Page 2: 播放
  st.draft.auto_play_on_start = isChk(st.chk_auto_play);
  st.draft.resume_playback = isChk(st.chk_resume_play);
  st.draft.stop_on_error = isChk(st.chk_stop_on_error);
  st.draft.track_interval_sec = std::clamp(_wtoi(getOptEditStr(st.ed_track_interval).c_str()), 0, 60);
  if (st.combo_priority)
    st.draft.thread_priority = std::clamp(static_cast<int>(SendMessageW(st.combo_priority, CB_GETCURSEL, 0, 0)), 0, 5);
  if (st.ed_dev_buf)
    st.draft.buffer_ms = std::clamp(_wtoi(getOptEditStr(st.ed_dev_buf).c_str()), 100, 5000);
  if (st.ed_speed)
  {
    float const spd = static_cast<float>(_wtof(getOptEditStr(st.ed_speed).c_str()));
    st.draft.playback_speed = std::clamp(spd > 0.0f ? spd : 1.0f, 0.25f, 4.0f);
    SetWindowTextW(st.ed_speed, tt::core::formatString(L"%.2f", st.draft.playback_speed).c_str());
  }
  if (!isChk(st.chk_rg_enable))
    st.draft.replay_gain_mode = 0;
  else
    st.draft.replay_gain_mode = std::clamp(static_cast<int>(SendMessageW(st.combo_rg_mode, CB_GETCURSEL, 0, 0)) + 1, 1, 2);
  st.draft.replay_gain_preamp_db = std::clamp(static_cast<float>(_wtof(getOptEditStr(st.ed_rg_preamp).c_str())), -96.0f, 96.0f);

  // Page 3: 快捷键
  st.draft.global_hotkeys_enabled = isChk(st.chk_hotkeys);

  // Page 4: 视觉效果
  if (st.combo_vis_type)
  {
    size_t const vsel = static_cast<size_t>(SendMessageW(st.combo_vis_type, CB_GETCURSEL, 0, 0));
    if (vsel < tt::visual::kVisualModeLabels.size())
      st.draft.visual_mode = static_cast<tt::visual::VisualMode>(vsel);
  }
  if (st.slider_vis_fps)
    st.draft.visual_fps = std::clamp(static_cast<int>(SendMessageW(st.slider_vis_fps, TBM_GETPOS, 0, 0)), 10, 60);
  if (st.combo_vis_dream_pixels)
  {
    size_t const dsel = static_cast<size_t>(SendMessageW(st.combo_vis_dream_pixels, CB_GETCURSEL, 0, 0));
    if (dsel < tt::visual::DreamLogicalPresetLen)
      st.draft.dream_logical_preset = tt::visual::kDreamLogicalPixelOptions[dsel].preset;
  }
  size_t const bsel = static_cast<size_t>(SendMessageW(st.combo_vis_bars, CB_GETCURSEL, 0, 0));
  if (bsel < kVisBarOptions.size())
    st.draft.spectrum_bars = kVisBarOptions[bsel];
  st.draft.spectrum_peak_hold = isChk(st.chk_vis_peak);
  if (st.combo_vis_fade)
  {
    size_t const fsel = static_cast<size_t>(SendMessageW(st.combo_vis_fade, CB_GETCURSEL, 0, 0));
    if (fsel < tt::skin::ScopeFadeModeLen)
      st.draft_vis_colors.scope_fade = static_cast<tt::skin::ScopeFadeMode>(fsel);
  }
  if (st.combo_vis_scope_samples)
  {
    size_t const ssel = static_cast<size_t>(SendMessageW(st.combo_vis_scope_samples, CB_GETCURSEL, 0, 0));
    if (ssel < kVisScopeSampleOptions.size())
      st.draft.scope_samples = kVisScopeSampleOptions[ssel];
  }
  if (st.ed_vis_scope_width)
    st.draft.scope_line_width = std::clamp(static_cast<float>(_wtof(getOptEditStr(st.ed_vis_scope_width).c_str())), 0.5f, 16.0f);

  // Page 5: 播放列表
  st.draft.enable_drag_drop = isChk(st.chk_drag_drop);
  st.draft.disable_delete_file = isChk(st.chk_disable_del);
  st.draft.skip_invalid = isChk(st.chk_skip_invalid);
  st.draft.item_tips = isChk(st.chk_item_tips);
  if (st.combo_read_info)
  {
    size_t const rsel = static_cast<size_t>(SendMessageW(st.combo_read_info, CB_GETCURSEL, 0, 0));
    if (rsel < kReadInfoOptions.size())
      st.draft.read_info_mode = kReadInfoOptions[rsel].value;
  }
  st.draft.save_tags = true;
  st.draft.title_number = isChk(st.chk_show_num);
  st.draft.tag_format = isChk(st.chk_tag_format);
  st.draft.tag_title_format = getOptEditStr(st.ed_tag_format);
  st.draft.default_title_format = getOptEditStr(st.ed_default_format);
  if (st.draft.default_title_format.empty())
    st.draft.default_title_format = L"%F";
  st.draft.playlist_font_family = tt::core::normalizeFontFamilyList(getOptEditStr(st.ed_pl_font));
  if (st.ed_pl_font) SetWindowTextW(st.ed_pl_font, st.draft.playlist_font_family.c_str());
  if (st.ed_pl_font_size) st.draft.playlist_font_size = std::clamp(_wtoi(getOptEditStr(st.ed_pl_font_size).c_str()), 8, 36);

  // Page 6: 歌词秀
  if (st.chk_lrc_karaoke) st.draft.lyric_karaoke = isChk(st.chk_lrc_karaoke);
  if (st.combo_lrc_align) st.draft.lyric_align = std::clamp(static_cast<int>(SendMessageW(st.combo_lrc_align, CB_GETCURSEL, 0, 0)), 0, 2);
  if (st.combo_lrc_fade) st.draft.lyric_fade_mode = std::clamp(static_cast<int>(SendMessageW(st.combo_lrc_fade, CB_GETCURSEL, 0, 0)), 0, 3);
  if (st.ed_lrc_space) st.draft.lyric_line_space = std::clamp(_wtoi(getOptEditStr(st.ed_lrc_space).c_str()), 0, 32);
  if (st.chk_lrc_fade_cur) st.draft.lyric_fade_current = isChk(st.chk_lrc_fade_cur);
  if (st.chk_lrc_karaoke) st.draft.lyric_karaoke = isChk(st.chk_lrc_karaoke);
  if (st.chk_lrc_trans) st.draft.lyric_transparent = isChk(st.chk_lrc_trans);
  if (st.chk_lrc_trans_skin) st.draft.lyric_trans_skin = isChk(st.chk_lrc_trans_skin);
  if (st.chk_lrc_auto_width) st.draft.lyric_auto_width = isChk(st.chk_lrc_auto_width);
  if (st.chk_lrc_drag_seek) st.draft.lyric_drag_seek = isChk(st.chk_lrc_drag_seek);
  if (st.chk_lrc_save_compress) st.draft.lyric_save_compress = isChk(st.chk_lrc_save_compress);
  if (st.combo_lrc_save_mod)
    st.draft.lyric_save_modified = std::clamp(static_cast<int>(SendMessageW(st.combo_lrc_save_mod, CB_GETCURSEL, 0, 0)), 0, 2);
  if (st.ed_win_lrc_font)
  {
    st.draft.lyric_font_family = tt::core::normalizeFontFamilyList(getOptEditStr(st.ed_win_lrc_font));
    SetWindowTextW(st.ed_win_lrc_font, st.draft.lyric_font_family.c_str());
  }
  if (st.ed_win_lrc_size) st.draft.lyric_font_size = std::clamp(_wtoi(getOptEditStr(st.ed_win_lrc_size).c_str()), 8, 48);

  if (st.combo_desk_lines) st.draft.desklrc_two_lines = (SendMessageW(st.combo_desk_lines, CB_GETCURSEL, 0, 0) == 1);
  if (st.combo_desk_align) st.draft.desklrc_align = std::clamp(static_cast<int>(SendMessageW(st.combo_desk_align, CB_GETCURSEL, 0, 0)), 0, 3);
  if (st.ed_desk_lrc_font)
  {
    st.draft.desklrc_font_family = tt::core::normalizeFontFamilyList(getOptEditStr(st.ed_desk_lrc_font));
    SetWindowTextW(st.ed_desk_lrc_font, st.draft.desklrc_font_family.c_str());
  }
  if (st.ed_desk_lrc_size) st.draft.desklrc_font_size = std::clamp(_wtoi(getOptEditStr(st.ed_desk_lrc_size).c_str()), 12, 72);
  if (st.chk_desk_karaoke) st.draft.desklrc_karaoke = isChk(st.chk_desk_karaoke);
  if (st.chk_desk_auto_width) st.draft.desklrc_auto_width = isChk(st.chk_desk_auto_width);
  if (st.chk_desk_unlock_close) st.draft.desklrc_unlock_on_close = isChk(st.chk_desk_unlock_close);
  if (st.chk_desk_outline) st.draft.desklrc_outline = isChk(st.chk_desk_outline);
  if (st.chk_desk_shadow) st.draft.desklrc_shadow = isChk(st.chk_desk_shadow);
  if (st.chk_desk_show_bg) st.draft.desklrc_show_bg = isChk(st.chk_desk_show_bg);
  if (st.chk_lrc_auto_load) st.draft.lyric_auto_load = isChk(st.chk_lrc_auto_load);
  if (st.chk_lrc_trim_spaces) st.draft.lyric_trim_spaces = isChk(st.chk_lrc_trim_spaces);
  if (st.chk_lrc_auto_show) st.draft.lyric_auto_visible = isChk(st.chk_lrc_auto_show);
  if (st.slider_desk_text_alpha)
    st.draft.desklrc_text_alpha = std::clamp(255 - static_cast<int>(SendMessageW(st.slider_desk_text_alpha, TBM_GETPOS, 0, 0)), 0, 255);
  if (st.slider_desk_bg_alpha)
    st.draft.desklrc_bg_alpha = std::clamp(255 - static_cast<int>(SendMessageW(st.slider_desk_bg_alpha, TBM_GETPOS, 0, 0)), 0, 255);

  // Page 7: 歌词搜索
  st.draft.lyric_search_dirs = getOptEditStr(st.ed_lrc_dirs);
  st.draft.lyric_search_auto = isChk(st.chk_lrc_auto);
  st.draft.lyric_search_save_to_song_dir = isChk(st.chk_lrc_save_song);

  // Page 8: 音频设备
  bool const wasapi = isChk(st.rad_wasapi);
  st.draft.output_mode = wasapi ? tt::audio::OutputMode::WasapiExclusive : tt::audio::OutputMode::Shared;
  {
    int const dmsel = static_cast<int>(SendMessageW(st.combo_downmix, CB_GETCURSEL, 0, 0));
    if (dmsel >= 0 && dmsel <= 2)
      st.draft.mix_opts.channels = static_cast<tt::audio::OutputChannels>(dmsel);
    st.draft.mix_opts.normalize_matrix = isChk(st.chk_norm_matrix);
    size_t const rsel = static_cast<size_t>(SendMessageW(st.combo_resample, CB_GETCURSEL, 0, 0));
    if (rsel < kResampleRateOptions.size())
      st.draft.mix_opts.resample_rate = kResampleRateOptions[rsel].value;
    int const qsel = static_cast<int>(SendMessageW(st.combo_resample_q, CB_GETCURSEL, 0, 0));
    if (qsel >= 0 && qsel <= 4)
      st.draft.mix_opts.resample_quality = qsel;
  }
  int const dsel = static_cast<int>(SendMessageW(st.combo_dev, CB_GETCURSEL, 0, 0));
  auto const* devs = wasapi ? st.params.wasapi_devices : st.params.shared_devices;
  if (devs && dsel >= 0 && dsel < static_cast<int>(devs->size()))
  {
    auto const& chosen = (*devs)[static_cast<size_t>(dsel)];
    st.draft.output_device_uid = (chosen.id == -1) ? L"" : (!chosen.driver.empty() ? chosen.driver : chosen.name);
  }

  // Page 10: 全屏显示
  st.draft.fs_unified = isChk(st.chk_fs_unified);
  if (st.combo_fs_visual)
  {
    int const vsel = static_cast<int>(SendMessageW(st.combo_fs_visual, CB_GETCURSEL, 0, 0));
    if (vsel >= 0 && vsel < 4)
      st.draft.fs_edit_visual_type = vsel + 1;
  }
  {
    int const slot = std::clamp(st.fs_active_slot, 0, 4);
    if (st.combo_fs_pos)
    {
      size_t const psel = static_cast<size_t>(SendMessageW(st.combo_fs_pos, CB_GETCURSEL, 0, 0));
      if (psel < kFsPosLabels.size())
        st.draft.fs_pos_relation[static_cast<size_t>(slot)] = static_cast<int>(psel);
    }
    if (st.combo_fs_pct)
    {
      size_t const csel = static_cast<size_t>(SendMessageW(st.combo_fs_pct, CB_GETCURSEL, 0, 0));
      if (csel < kFsLyricPctOptions.size())
        st.draft.fs_lyric_percent[static_cast<size_t>(slot)] = kFsLyricPctOptions[csel];
    }
  }
  if (st.ed_fs_font_size)
    st.draft.fs_lyric_font_size = std::clamp(_wtoi(getOptEditStr(st.ed_fs_font_size).c_str()), 12, 96);
  st.draft.fs_lyric_scroll_mode = 0;
  if (st.combo_fs_align)
  {
    size_t const asel = static_cast<size_t>(SendMessageW(st.combo_fs_align, CB_GETCURSEL, 0, 0));
    if (asel < kFsAlignLabels.size())
      st.draft.fs_lyric_align = static_cast<int>(asel);
  }
  if (st.combo_fs_fade)
  {
    size_t const fsel = static_cast<size_t>(SendMessageW(st.combo_fs_fade, CB_GETCURSEL, 0, 0));
    if (fsel < kFsFadeLabels.size())
      st.draft.fs_lyric_fade_mode = static_cast<int>(fsel);
  }
  st.draft.fs_lyric_line_space = std::clamp(_wtoi(getOptEditStr(st.ed_fs_space).c_str()), 0, 64);
  st.draft.fs_lyric_fade_current = isChk(st.chk_fs_fade_cur);
  st.draft.fs_lyric_karaoke = isChk(st.chk_fs_karaoke);
  st.draft.fs_lyric_transparent = isChk(st.chk_fs_trans);
  st.draft.fs_lyric_auto_font = isChk(st.chk_fs_autofont);
  st.draft.fs_lyric_font_family = tt::core::normalizeFontFamilyList(getOptEditStr(st.ed_fs_font));
  if (st.ed_fs_font) SetWindowTextW(st.ed_fs_font, st.draft.fs_lyric_font_family.c_str());
  st.draft.fs_render_scale_percent = std::clamp(_wtoi(getOptEditStr(st.ed_fs_render_scale).c_str()), 20, 100);
  st.draft.fs_display_mode = std::clamp(static_cast<int>(SendMessageW(st.combo_fs_display_mode, CB_GETCURSEL, 0, 0)), 0, 1);

  // Color buttons sync
  for (auto const& cb : st.color_btns)
  {
    if (cb.id == kIdColorBtnBase + 0) st.draft_lrc_colors.text = cb.color;
    else if (cb.id == kIdColorBtnBase + 1) st.draft_lrc_colors.hilight = cb.color;
    else if (cb.id == kIdColorBtnBase + 2) st.draft_lrc_colors.bkgnd = cb.color;
    else if (cb.id == kIdColorBtnBase + 3) st.draft.desklrc_color_text = cb.color;
    else if (cb.id == kIdColorBtnBase + 4) st.draft.desklrc_color_hilight = cb.color;
    else if (cb.id == kIdDeskColorOutline) st.draft.desklrc_color_outline = cb.color;
    else if (cb.id == kIdDeskColorBg) st.draft.desklrc_color_bg = cb.color;
    else if (cb.id == kIdFsColorText) st.draft.fs_lyric_color_text = cb.color;
    else if (cb.id == kIdFsColorHilight) st.draft.fs_lyric_color_hilight = cb.color;
    else if (cb.id == kIdFsColorBg) st.draft.fs_lyric_color_bg = cb.color;
    else if (cb.id == kIdPlColorText) st.draft_pl_colors.text = cb.color;
    else if (cb.id == kIdPlColorHilight) st.draft_pl_colors.hilight = cb.color;
    else if (cb.id == kIdPlColorDuration) st.draft_pl_colors.duration = cb.color;
    else if (cb.id == kIdPlColorSelect) st.draft_pl_colors.select_bg = cb.color;
    else if (cb.id == kIdPlColorBg) st.draft_pl_colors.bkgnd = cb.color;
    else if (cb.id == kIdPlColorBg2) st.draft_pl_colors.bkgnd2 = cb.color;
    else if (cb.id == kIdVisColorPeak) st.draft_vis_colors.spectrum_peak = cb.color;
    else if (cb.id == kIdVisColorTop) st.draft_vis_colors.spectrum_top = cb.color;
    else if (cb.id == kIdVisColorMid) st.draft_vis_colors.spectrum_mid = cb.color;
    else if (cb.id == kIdVisColorBtm) st.draft_vis_colors.spectrum_btm = cb.color;
    else if (cb.id == kIdVisColorWave) st.draft_vis_colors.blur_scope = cb.color;
    else if (cb.id == kIdVisColorText) st.draft_vis_colors.text = cb.color;
  }
}

bool hotkeysEqual(std::vector<HotKeyBinding> const& a, std::vector<HotKeyBinding> const& b)
{
  if (a.size() != b.size())
    return false;
  for (size_t i = 0; i < a.size(); ++i)
  {
    if (a[i].command != b[i].command || a[i].local != b[i].local || a[i].global != b[i].global)
      return false;
  }
  return true;
}

bool deskLrcProfilesEqual(std::array<DeskLrcProfile, 3> const& a, std::array<DeskLrcProfile, 3> const& b)
{
  for (size_t i = 0; i < a.size(); ++i)
  {
    if (a[i].text != b[i].text || a[i].hilight != b[i].hilight || a[i].outline != b[i].outline)
      return false;
  }
  return true;
}

void commitChangedDraft(OptDialogState& st)
{
  auto syncField = [](auto& dst, auto const& draft_val, auto& base_val) {
    if (draft_val != base_val)
    {
      dst = draft_val;
      base_val = draft_val;
    }
  };

  if (st.params.config)
  {
    PlayerConfig& dst = *st.params.config;
    PlayerConfig const& dr = st.draft;
    PlayerConfig& bs = st.base_config;

    // Page 1: 常规
    syncField(dst.font_family, dr.font_family, bs.font_family);
    syncField(dst.start_minimized, dr.start_minimized, bs.start_minimized);
    syncField(dst.minimize_to_tray, dr.minimize_to_tray, bs.minimize_to_tray);
    syncField(dst.close_to_tray, dr.close_to_tray, bs.close_to_tray);
    syncField(dst.tips_on_open, dr.tips_on_open, bs.tips_on_open);
    syncField(dst.show_hotkey_in_tips, dr.show_hotkey_in_tips, bs.show_hotkey_in_tips);
    syncField(dst.menu_tips, dr.menu_tips, bs.menu_tips);
    syncField(dst.ui_theme, dr.ui_theme, bs.ui_theme);
    syncField(dst.ui_scale_percent, dr.ui_scale_percent, bs.ui_scale_percent);
    syncField(dst.snap_windows, dr.snap_windows, bs.snap_windows);
    syncField(dst.snap_px, dr.snap_px, bs.snap_px);
    syncField(dst.scroll_taskbar_title, dr.scroll_taskbar_title, bs.scroll_taskbar_title);
    syncField(dst.title_slide_enabled, dr.title_slide_enabled, bs.title_slide_enabled);
    syncField(dst.title_slide_sec, dr.title_slide_sec, bs.title_slide_sec);
    syncField(dst.cmdline_clear_playlist, dr.cmdline_clear_playlist, bs.cmdline_clear_playlist);
    syncField(dst.cmdline_target_list, dr.cmdline_target_list, bs.cmdline_target_list);

    // Page 2: 播放
    syncField(dst.auto_play_on_start, dr.auto_play_on_start, bs.auto_play_on_start);
    syncField(dst.resume_playback, dr.resume_playback, bs.resume_playback);
    syncField(dst.stop_on_error, dr.stop_on_error, bs.stop_on_error);
    syncField(dst.track_interval_sec, dr.track_interval_sec, bs.track_interval_sec);
    syncField(dst.thread_priority, dr.thread_priority, bs.thread_priority);
    syncField(dst.buffer_ms, dr.buffer_ms, bs.buffer_ms);
    syncField(dst.playback_speed, dr.playback_speed, bs.playback_speed);
    syncField(dst.replay_gain_mode, dr.replay_gain_mode, bs.replay_gain_mode);
    syncField(dst.replay_gain_preamp_db, dr.replay_gain_preamp_db, bs.replay_gain_preamp_db);

    // Page 3: 快捷键
    syncField(dst.global_hotkeys_enabled, dr.global_hotkeys_enabled, bs.global_hotkeys_enabled);
    if (!hotkeysEqual(dr.hotkeys, bs.hotkeys))
    {
      dst.hotkeys = dr.hotkeys;
      bs.hotkeys = dr.hotkeys;
    }

    // Page 4: 视觉效果
    syncField(dst.visual_mode, dr.visual_mode, bs.visual_mode);
    syncField(dst.visual_fps, dr.visual_fps, bs.visual_fps);
    syncField(dst.dream_logical_preset, dr.dream_logical_preset, bs.dream_logical_preset);
    syncField(dst.spectrum_bars, dr.spectrum_bars, bs.spectrum_bars);
    syncField(dst.spectrum_peak_hold, dr.spectrum_peak_hold, bs.spectrum_peak_hold);
    syncField(dst.scope_samples, dr.scope_samples, bs.scope_samples);
    syncField(dst.scope_line_width, dr.scope_line_width, bs.scope_line_width);

    // Page 5: 播放列表
    syncField(dst.enable_drag_drop, dr.enable_drag_drop, bs.enable_drag_drop);
    syncField(dst.disable_delete_file, dr.disable_delete_file, bs.disable_delete_file);
    syncField(dst.skip_invalid, dr.skip_invalid, bs.skip_invalid);
    syncField(dst.item_tips, dr.item_tips, bs.item_tips);
    syncField(dst.read_info_mode, dr.read_info_mode, bs.read_info_mode);
    syncField(dst.save_tags, dr.save_tags, bs.save_tags);
    syncField(dst.title_number, dr.title_number, bs.title_number);
    syncField(dst.tag_format, dr.tag_format, bs.tag_format);
    syncField(dst.tag_title_format, dr.tag_title_format, bs.tag_title_format);
    syncField(dst.default_title_format, dr.default_title_format, bs.default_title_format);
    syncField(dst.playlist_font_family, dr.playlist_font_family, bs.playlist_font_family);
    syncField(dst.playlist_font_size, dr.playlist_font_size, bs.playlist_font_size);

    // Page 6: 歌词秀
    syncField(dst.lyric_align, dr.lyric_align, bs.lyric_align);
    syncField(dst.lyric_fade_mode, dr.lyric_fade_mode, bs.lyric_fade_mode);
    syncField(dst.lyric_line_space, dr.lyric_line_space, bs.lyric_line_space);
    syncField(dst.lyric_fade_current, dr.lyric_fade_current, bs.lyric_fade_current);
    syncField(dst.lyric_karaoke, dr.lyric_karaoke, bs.lyric_karaoke);
    syncField(dst.lyric_transparent, dr.lyric_transparent, bs.lyric_transparent);
    syncField(dst.lyric_trans_skin, dr.lyric_trans_skin, bs.lyric_trans_skin);
    syncField(dst.lyric_auto_width, dr.lyric_auto_width, bs.lyric_auto_width);
    syncField(dst.lyric_drag_seek, dr.lyric_drag_seek, bs.lyric_drag_seek);
    syncField(dst.lyric_save_compress, dr.lyric_save_compress, bs.lyric_save_compress);
    syncField(dst.lyric_save_modified, dr.lyric_save_modified, bs.lyric_save_modified);
    syncField(dst.lyric_font_family, dr.lyric_font_family, bs.lyric_font_family);
    syncField(dst.lyric_font_size, dr.lyric_font_size, bs.lyric_font_size);
    syncField(dst.lyric_font_weight, dr.lyric_font_weight, bs.lyric_font_weight);
    syncField(dst.lyric_font_italic, dr.lyric_font_italic, bs.lyric_font_italic);
    syncField(dst.lyric_auto_load, dr.lyric_auto_load, bs.lyric_auto_load);
    syncField(dst.lyric_trim_spaces, dr.lyric_trim_spaces, bs.lyric_trim_spaces);
    syncField(dst.lyric_auto_visible, dr.lyric_auto_visible, bs.lyric_auto_visible);

    syncField(dst.desklrc_two_lines, dr.desklrc_two_lines, bs.desklrc_two_lines);
    syncField(dst.desklrc_align, dr.desklrc_align, bs.desklrc_align);
    syncField(dst.desklrc_font_family, dr.desklrc_font_family, bs.desklrc_font_family);
    syncField(dst.desklrc_font_size, dr.desklrc_font_size, bs.desklrc_font_size);
    syncField(dst.desklrc_font_weight, dr.desklrc_font_weight, bs.desklrc_font_weight);
    syncField(dst.desklrc_font_italic, dr.desklrc_font_italic, bs.desklrc_font_italic);
    syncField(dst.desklrc_color_text, dr.desklrc_color_text, bs.desklrc_color_text);
    syncField(dst.desklrc_color_hilight, dr.desklrc_color_hilight, bs.desklrc_color_hilight);
    syncField(dst.desklrc_color_outline, dr.desklrc_color_outline, bs.desklrc_color_outline);
    syncField(dst.desklrc_color_bg, dr.desklrc_color_bg, bs.desklrc_color_bg);
    syncField(dst.desklrc_karaoke, dr.desklrc_karaoke, bs.desklrc_karaoke);
    syncField(dst.desklrc_auto_width, dr.desklrc_auto_width, bs.desklrc_auto_width);
    syncField(dst.desklrc_unlock_on_close, dr.desklrc_unlock_on_close, bs.desklrc_unlock_on_close);
    syncField(dst.desklrc_outline, dr.desklrc_outline, bs.desklrc_outline);
    syncField(dst.desklrc_shadow, dr.desklrc_shadow, bs.desklrc_shadow);
    syncField(dst.desklrc_show_bg, dr.desklrc_show_bg, bs.desklrc_show_bg);
    syncField(dst.desklrc_text_alpha, dr.desklrc_text_alpha, bs.desklrc_text_alpha);
    syncField(dst.desklrc_bg_alpha, dr.desklrc_bg_alpha, bs.desklrc_bg_alpha);
    if (!deskLrcProfilesEqual(dr.desklrc_profiles, bs.desklrc_profiles))
    {
      dst.desklrc_profiles = dr.desklrc_profiles;
      bs.desklrc_profiles = dr.desklrc_profiles;
    }

    // Page 7: 歌词搜索
    syncField(dst.lyric_search_dirs, dr.lyric_search_dirs, bs.lyric_search_dirs);
    syncField(dst.lyric_search_auto, dr.lyric_search_auto, bs.lyric_search_auto);
    syncField(dst.lyric_search_save_to_song_dir, dr.lyric_search_save_to_song_dir, bs.lyric_search_save_to_song_dir);

    // Page 8: 音频设备
    syncField(dst.output_mode, dr.output_mode, bs.output_mode);
    syncField(dst.output_device_uid, dr.output_device_uid, bs.output_device_uid);
    syncField(dst.mix_opts.channels, dr.mix_opts.channels, bs.mix_opts.channels);
    syncField(dst.mix_opts.normalize_matrix, dr.mix_opts.normalize_matrix, bs.mix_opts.normalize_matrix);
    syncField(dst.mix_opts.resample_rate, dr.mix_opts.resample_rate, bs.mix_opts.resample_rate);
    syncField(dst.mix_opts.resample_quality, dr.mix_opts.resample_quality, bs.mix_opts.resample_quality);

    // Page 9: 更换皮肤
    syncField(dst.skin_path, dr.skin_path, bs.skin_path);

    // Page 10: 全屏显示
    syncField(dst.fs_unified, dr.fs_unified, bs.fs_unified);
    syncField(dst.fs_edit_visual_type, dr.fs_edit_visual_type, bs.fs_edit_visual_type);
    syncField(dst.fs_pos_relation, dr.fs_pos_relation, bs.fs_pos_relation);
    syncField(dst.fs_lyric_percent, dr.fs_lyric_percent, bs.fs_lyric_percent);
    syncField(dst.fs_lyric_scroll_mode, dr.fs_lyric_scroll_mode, bs.fs_lyric_scroll_mode);
    syncField(dst.fs_lyric_font_size, dr.fs_lyric_font_size, bs.fs_lyric_font_size);
    syncField(dst.fs_lyric_align, dr.fs_lyric_align, bs.fs_lyric_align);
    syncField(dst.fs_lyric_fade_mode, dr.fs_lyric_fade_mode, bs.fs_lyric_fade_mode);
    syncField(dst.fs_lyric_line_space, dr.fs_lyric_line_space, bs.fs_lyric_line_space);
    syncField(dst.fs_lyric_fade_current, dr.fs_lyric_fade_current, bs.fs_lyric_fade_current);
    syncField(dst.fs_lyric_karaoke, dr.fs_lyric_karaoke, bs.fs_lyric_karaoke);
    syncField(dst.fs_lyric_transparent, dr.fs_lyric_transparent, bs.fs_lyric_transparent);
    syncField(dst.fs_lyric_auto_font, dr.fs_lyric_auto_font, bs.fs_lyric_auto_font);
    syncField(dst.fs_lyric_color_text, dr.fs_lyric_color_text, bs.fs_lyric_color_text);
    syncField(dst.fs_lyric_color_hilight, dr.fs_lyric_color_hilight, bs.fs_lyric_color_hilight);
    syncField(dst.fs_lyric_color_bg, dr.fs_lyric_color_bg, bs.fs_lyric_color_bg);
    syncField(dst.fs_lyric_font_family, dr.fs_lyric_font_family, bs.fs_lyric_font_family);
    syncField(dst.fs_render_scale_percent, dr.fs_render_scale_percent, bs.fs_render_scale_percent);
    syncField(dst.fs_display_mode, dr.fs_display_mode, bs.fs_display_mode);
  }

  if (st.params.playlist_colors)
  {
    auto& dst = *st.params.playlist_colors;
    auto const& dr = st.draft_pl_colors;
    auto& bs = st.base_pl_colors;
    syncField(dst.text, dr.text, bs.text);
    syncField(dst.hilight, dr.hilight, bs.hilight);
    syncField(dst.duration, dr.duration, bs.duration);
    syncField(dst.select_bg, dr.select_bg, bs.select_bg);
    syncField(dst.bkgnd, dr.bkgnd, bs.bkgnd);
    syncField(dst.bkgnd2, dr.bkgnd2, bs.bkgnd2);
  }

  if (st.params.visual_colors)
  {
    auto& dst = *st.params.visual_colors;
    auto const& dr = st.draft_vis_colors;
    auto& bs = st.base_vis_colors;
    syncField(dst.spectrum_peak, dr.spectrum_peak, bs.spectrum_peak);
    syncField(dst.spectrum_top, dr.spectrum_top, bs.spectrum_top);
    syncField(dst.spectrum_mid, dr.spectrum_mid, bs.spectrum_mid);
    syncField(dst.spectrum_btm, dr.spectrum_btm, bs.spectrum_btm);
    syncField(dst.blur_scope, dr.blur_scope, bs.blur_scope);
    syncField(dst.text, dr.text, bs.text);
    syncField(dst.scope_fade, dr.scope_fade, bs.scope_fade);
  }

  if (st.params.lyric_colors)
  {
    auto& dst = *st.params.lyric_colors;
    auto const& dr = st.draft_lrc_colors;
    auto& bs = st.base_lrc_colors;
    syncField(dst.text, dr.text, bs.text);
    syncField(dst.hilight, dr.hilight, bs.hilight);
    syncField(dst.bkgnd, dr.bkgnd, bs.bkgnd);
  }
}

void pushLiveDeskLrc(OptDialogState& st)
{
  if (!st.params.on_live_desklrc)
    return;
  auto isChk = [](HWND h) { return h && SendMessageW(h, BM_GETCHECK, 0, 0) == BST_CHECKED; };
  if (st.combo_desk_lines) st.draft.desklrc_two_lines = (SendMessageW(st.combo_desk_lines, CB_GETCURSEL, 0, 0) == 1);
  if (st.combo_desk_align) st.draft.desklrc_align = std::clamp(static_cast<int>(SendMessageW(st.combo_desk_align, CB_GETCURSEL, 0, 0)), 0, 3);
  // Skip ed_desk_lrc_font intentionally (text typing takes time; applied on 全部保存).
  if (st.ed_desk_lrc_size) st.draft.desklrc_font_size = std::clamp(_wtoi(getOptEditStr(st.ed_desk_lrc_size).c_str()), 12, 72);
  if (st.chk_desk_karaoke) st.draft.desklrc_karaoke = isChk(st.chk_desk_karaoke);
  if (st.chk_desk_auto_width) st.draft.desklrc_auto_width = isChk(st.chk_desk_auto_width);
  if (st.chk_desk_unlock_close) st.draft.desklrc_unlock_on_close = isChk(st.chk_desk_unlock_close);
  if (st.chk_desk_outline) st.draft.desklrc_outline = isChk(st.chk_desk_outline);
  if (st.chk_desk_shadow) st.draft.desklrc_shadow = isChk(st.chk_desk_shadow);
  if (st.chk_desk_show_bg) st.draft.desklrc_show_bg = isChk(st.chk_desk_show_bg);
  if (st.chk_lrc_auto_load) st.draft.lyric_auto_load = isChk(st.chk_lrc_auto_load);
  if (st.chk_lrc_trim_spaces) st.draft.lyric_trim_spaces = isChk(st.chk_lrc_trim_spaces);
  if (st.chk_lrc_auto_show) st.draft.lyric_auto_visible = isChk(st.chk_lrc_auto_show);
  if (st.slider_desk_text_alpha)
    st.draft.desklrc_text_alpha = std::clamp(255 - static_cast<int>(SendMessageW(st.slider_desk_text_alpha, TBM_GETPOS, 0, 0)), 0, 255);
  if (st.slider_desk_bg_alpha)
    st.draft.desklrc_bg_alpha = std::clamp(255 - static_cast<int>(SendMessageW(st.slider_desk_bg_alpha, TBM_GETPOS, 0, 0)), 0, 255);
  for (auto const& cb : st.color_btns)
  {
    if (cb.id == kIdColorBtnBase + 3) st.draft.desklrc_color_text = cb.color;
    else if (cb.id == kIdColorBtnBase + 4) st.draft.desklrc_color_hilight = cb.color;
    else if (cb.id == kIdDeskColorOutline) st.draft.desklrc_color_outline = cb.color;
    else if (cb.id == kIdDeskColorBg) st.draft.desklrc_color_bg = cb.color;
  }
  st.params.on_live_desklrc(st.draft);
}

void pushLiveWinLrc(OptDialogState& st)
{
  if (!st.params.on_live_winlrc)
    return;
  auto isChk = [](HWND h) { return h && SendMessageW(h, BM_GETCHECK, 0, 0) == BST_CHECKED; };
  if (st.combo_lrc_align)
    st.draft.lyric_align = std::clamp(static_cast<int>(SendMessageW(st.combo_lrc_align, CB_GETCURSEL, 0, 0)), 0, 2);
  if (st.combo_lrc_fade)
    st.draft.lyric_fade_mode = std::clamp(static_cast<int>(SendMessageW(st.combo_lrc_fade, CB_GETCURSEL, 0, 0)), 0, 3);
  if (st.ed_lrc_space)
    st.draft.lyric_line_space = std::clamp(_wtoi(getOptEditStr(st.ed_lrc_space).c_str()), 0, 32);
  if (st.ed_win_lrc_size)
    st.draft.lyric_font_size = std::clamp(_wtoi(getOptEditStr(st.ed_win_lrc_size).c_str()), 8, 48);
  if (st.chk_lrc_fade_cur) st.draft.lyric_fade_current = isChk(st.chk_lrc_fade_cur);
  if (st.chk_lrc_karaoke) st.draft.lyric_karaoke = isChk(st.chk_lrc_karaoke);
  if (st.chk_lrc_trans) st.draft.lyric_transparent = isChk(st.chk_lrc_trans);
  if (st.chk_lrc_trans_skin) st.draft.lyric_trans_skin = isChk(st.chk_lrc_trans_skin);
  if (st.chk_lrc_auto_width) st.draft.lyric_auto_width = isChk(st.chk_lrc_auto_width);
  if (st.chk_lrc_drag_seek) st.draft.lyric_drag_seek = isChk(st.chk_lrc_drag_seek);
  if (st.chk_lrc_save_compress) st.draft.lyric_save_compress = isChk(st.chk_lrc_save_compress);
  if (st.combo_lrc_save_mod)
    st.draft.lyric_save_modified = std::clamp(static_cast<int>(SendMessageW(st.combo_lrc_save_mod, CB_GETCURSEL, 0, 0)), 0, 2);
  for (auto const& cb : st.color_btns)
  {
    if (cb.id == kIdColorBtnBase + 0) st.draft_lrc_colors.text = cb.color;
    else if (cb.id == kIdColorBtnBase + 1) st.draft_lrc_colors.hilight = cb.color;
    else if (cb.id == kIdColorBtnBase + 2) st.draft_lrc_colors.bkgnd = cb.color;
  }
  st.params.on_live_winlrc(st.draft, st.draft_lrc_colors);
}

void pushLiveFullscreen(OptDialogState& st)
{
  if (!st.params.on_live_fullscreen)
    return;
  auto isChk = [](HWND h) { return h && SendMessageW(h, BM_GETCHECK, 0, 0) == BST_CHECKED; };
  st.draft.fs_unified = isChk(st.chk_fs_unified);
  int const slot = std::clamp(st.fs_active_slot, 0, 4);
  if (st.combo_fs_pos)
  {
    size_t const psel = static_cast<size_t>(SendMessageW(st.combo_fs_pos, CB_GETCURSEL, 0, 0));
    if (psel < kFsPosLabels.size())
      st.draft.fs_pos_relation[static_cast<size_t>(slot)] = static_cast<int>(psel);
  }
  if (st.combo_fs_pct)
  {
    size_t const csel = static_cast<size_t>(SendMessageW(st.combo_fs_pct, CB_GETCURSEL, 0, 0));
    if (csel < kFsLyricPctOptions.size())
      st.draft.fs_lyric_percent[static_cast<size_t>(slot)] = kFsLyricPctOptions[csel];
  }
  // Skip ed_fs_font intentionally (applied on 全部保存).
  if (st.ed_fs_font_size)
    st.draft.fs_lyric_font_size = std::clamp(_wtoi(getOptEditStr(st.ed_fs_font_size).c_str()), 12, 96);
  if (st.combo_fs_align)
  {
    size_t const asel = static_cast<size_t>(SendMessageW(st.combo_fs_align, CB_GETCURSEL, 0, 0));
    if (asel < kFsAlignLabels.size())
      st.draft.fs_lyric_align = static_cast<int>(asel);
  }
  if (st.combo_fs_fade)
  {
    size_t const fsel = static_cast<size_t>(SendMessageW(st.combo_fs_fade, CB_GETCURSEL, 0, 0));
    if (fsel < kFsFadeLabels.size())
      st.draft.fs_lyric_fade_mode = static_cast<int>(fsel);
  }
  if (st.ed_fs_space)
    st.draft.fs_lyric_line_space = std::clamp(_wtoi(getOptEditStr(st.ed_fs_space).c_str()), 0, 64);
  if (st.chk_fs_fade_cur) st.draft.fs_lyric_fade_current = isChk(st.chk_fs_fade_cur);
  if (st.chk_fs_karaoke) st.draft.fs_lyric_karaoke = isChk(st.chk_fs_karaoke);
  if (st.chk_fs_trans) st.draft.fs_lyric_transparent = isChk(st.chk_fs_trans);
  if (st.chk_fs_autofont) st.draft.fs_lyric_auto_font = isChk(st.chk_fs_autofont);
  if (st.ed_fs_render_scale)
    st.draft.fs_render_scale_percent = std::clamp(_wtoi(getOptEditStr(st.ed_fs_render_scale).c_str()), 20, 100);
  if (st.combo_fs_display_mode)
    st.draft.fs_display_mode = std::clamp(static_cast<int>(SendMessageW(st.combo_fs_display_mode, CB_GETCURSEL, 0, 0)), 0, 1);
  for (auto const& cb : st.color_btns)
  {
    if (cb.id == kIdFsColorText) st.draft.fs_lyric_color_text = cb.color;
    else if (cb.id == kIdFsColorHilight) st.draft.fs_lyric_color_hilight = cb.color;
    else if (cb.id == kIdFsColorBg) st.draft.fs_lyric_color_bg = cb.color;
  }
  st.params.on_live_fullscreen(st.draft);
}

void pushLivePlaylist(OptDialogState& st)
{
  if (!st.params.on_live_playlist)
    return;
  if (st.ed_pl_font_size)
    st.draft.playlist_font_size = std::clamp(_wtoi(getOptEditStr(st.ed_pl_font_size).c_str()), 8, 36);
  if (st.chk_show_num)
    st.draft.title_number = (SendMessageW(st.chk_show_num, BM_GETCHECK, 0, 0) == BST_CHECKED);
  for (auto const& cb : st.color_btns)
  {
    if (cb.id == kIdPlColorText) st.draft_pl_colors.text = cb.color;
    else if (cb.id == kIdPlColorHilight) st.draft_pl_colors.hilight = cb.color;
    else if (cb.id == kIdPlColorDuration) st.draft_pl_colors.duration = cb.color;
    else if (cb.id == kIdPlColorSelect) st.draft_pl_colors.select_bg = cb.color;
    else if (cb.id == kIdPlColorBg) st.draft_pl_colors.bkgnd = cb.color;
    else if (cb.id == kIdPlColorBg2) st.draft_pl_colors.bkgnd2 = cb.color;
  }
  st.params.on_live_playlist(st.draft, st.draft_pl_colors);
}

LRESULT CALLBACK darkButtonSubclassProc(
    HWND hwnd,
    UINT msg,
    WPARAM wparam,
    LPARAM lparam,
    UINT_PTR uIdSubclass,
    DWORD_PTR dwRefData)
{
  auto* st = reinterpret_cast<OptDialogState*>(dwRefData);
  if (msg == WM_NCDESTROY)
  {
    RemoveWindowSubclass(hwnd, darkButtonSubclassProc, uIdSubclass);
    return DefSubclassProc(hwnd, msg, wparam, lparam);
  }
  if (msg == WM_PAINT && st && st->is_dark)
  {
    LONG_PTR const style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    LONG_PTR const type = style & BS_TYPEMASK;
    if (type == BS_CHECKBOX || type == BS_AUTOCHECKBOX ||
        type == BS_RADIOBUTTON || type == BS_AUTORADIOBUTTON ||
        type == BS_GROUPBOX)
    {
      PAINTSTRUCT ps{};
      HDC hdc = BeginPaint(hwnd, &ps);
      RECT rc{};
      GetClientRect(hwnd, &rc);

      HBRUSH bg_br = st->dark_bg_brush ? st->dark_bg_brush : static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
      FillRect(hdc, &rc, bg_br);

      HFONT font = reinterpret_cast<HFONT>(SendMessageW(hwnd, WM_GETFONT, 0, 0));
      HGDIOBJ old_font = font ? SelectObject(hdc, font) : nullptr;
      SetBkMode(hdc, TRANSPARENT);
      bool const enabled = IsWindowEnabled(hwnd) != FALSE;
      SetTextColor(hdc, enabled ? RGB(232, 232, 232) : RGB(130, 130, 130));

      wchar_t text[256]{};
      GetWindowTextW(hwnd, text, 256);

      if (type == BS_GROUPBOX)
      {
        TEXTMETRICW tm{};
        GetTextMetricsW(hdc, &tm);
        int const top_off = tm.tmHeight / 2;
        RECT frame_rc{rc.left, rc.top + top_off, rc.right - 1, rc.bottom - 1};
        HPEN pen = CreatePen(PS_SOLID, 1, RGB(74, 74, 74));
        HGDIOBJ old_pen = SelectObject(hdc, pen);
        HGDIOBJ old_br = SelectObject(hdc, GetStockObject(NULL_BRUSH));
        Rectangle(hdc, frame_rc.left, frame_rc.top, frame_rc.right, frame_rc.bottom);
        SelectObject(hdc, old_br);
        SelectObject(hdc, old_pen);
        DeleteObject(pen);

        if (text[0] != L'\0')
        {
          int const pad = MulDiv(8, st->dpi, 96);
          RECT trc{rc.left + pad, rc.top, rc.right - pad, rc.top + tm.tmHeight + 2};
          DrawTextW(hdc, text, -1, &trc, DT_LEFT | DT_SINGLELINE | DT_CALCRECT);
          trc.left -= 2;
          trc.right += 2;
          FillRect(hdc, &trc, bg_br);
          trc.left += 2;
          DrawTextW(hdc, text, -1, &trc, DT_LEFT | DT_SINGLELINE);
        }
      }
      else
      {
        int const box_sz = MulDiv(13, st->dpi, 96);
        int const box_y = rc.top + ((rc.bottom - rc.top) - box_sz) / 2;
        RECT box_rc{rc.left, box_y, rc.left + box_sz, box_y + box_sz};
        bool const checked = (SendMessageW(hwnd, BM_GETCHECK, 0, 0) == BST_CHECKED);

        COLORREF const fill_c = checked ? RGB(0, 120, 212) : RGB(42, 42, 42);
        COLORREF const border_c = checked ? RGB(0, 120, 212) : (enabled ? RGB(155, 155, 155) : RGB(95, 95, 95));
        HBRUSH fbr = CreateSolidBrush(fill_c);
        HPEN bpen = CreatePen(PS_SOLID, 1, border_c);
        HGDIOBJ old_br = SelectObject(hdc, fbr);
        HGDIOBJ old_pen = SelectObject(hdc, bpen);

        if (type == BS_RADIOBUTTON || type == BS_AUTORADIOBUTTON)
        {
          if (checked)
          {
            HBRUSH inner_br = CreateSolidBrush(RGB(42, 42, 42));
            SelectObject(hdc, inner_br);
            Ellipse(hdc, box_rc.left, box_rc.top, box_rc.right, box_rc.bottom);
            SelectObject(hdc, fbr);
            int const inset = std::max(3, box_sz / 4);
            Ellipse(hdc, box_rc.left + inset, box_rc.top + inset, box_rc.right - inset, box_rc.bottom - inset);
            DeleteObject(inner_br);
          }
          else
          {
            Ellipse(hdc, box_rc.left, box_rc.top, box_rc.right, box_rc.bottom);
          }
        }
        else
        {
          Rectangle(hdc, box_rc.left, box_rc.top, box_rc.right, box_rc.bottom);
          if (checked)
          {
            HPEN cpen = CreatePen(PS_SOLID, std::max(1, MulDiv(2, st->dpi, 96)), RGB(255, 255, 255));
            SelectObject(hdc, cpen);
            int const cx = box_rc.left + box_sz / 2;
            int const cy = box_rc.top + box_sz / 2;
            MoveToEx(hdc, box_rc.left + box_sz / 4, cy, nullptr);
            LineTo(hdc, cx - 1, box_rc.bottom - box_sz / 4);
            LineTo(hdc, box_rc.right - box_sz / 5, box_rc.top + box_sz / 4);
            SelectObject(hdc, bpen);
            DeleteObject(cpen);
          }
        }

        SelectObject(hdc, old_br);
        SelectObject(hdc, old_pen);
        DeleteObject(fbr);
        DeleteObject(bpen);

        if (text[0] != L'\0')
        {
          int const gap = MulDiv(5, st->dpi, 96);
          RECT trc{box_rc.right + gap, rc.top, rc.right, rc.bottom};
          DrawTextW(hdc, text, -1, &trc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        }
      }

      if (old_font)
        SelectObject(hdc, old_font);
      EndPaint(hwnd, &ps);
      return 0;
    }
  }
  return DefSubclassProc(hwnd, msg, wparam, lparam);
}

LRESULT CALLBACK darkHeaderSubclassProc(
    HWND hwnd,
    UINT msg,
    WPARAM wparam,
    LPARAM lparam,
    UINT_PTR uIdSubclass,
    DWORD_PTR dwRefData)
{
  auto* st = reinterpret_cast<OptDialogState*>(dwRefData);
  if (msg == WM_NCDESTROY)
  {
    RemoveWindowSubclass(hwnd, darkHeaderSubclassProc, uIdSubclass);
    return DefSubclassProc(hwnd, msg, wparam, lparam);
  }
  if (msg == WM_ERASEBKGND && st && st->is_dark)
  {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    HBRUSH hbr = CreateSolidBrush(RGB(48, 48, 48));
    FillRect(reinterpret_cast<HDC>(wparam), &rc, hbr);
    DeleteObject(hbr);
    return 1;
  }
  return DefSubclassProc(hwnd, msg, wparam, lparam);
}

LRESULT CALLBACK darkListViewSubclassProc(
    HWND hwnd,
    UINT msg,
    WPARAM wparam,
    LPARAM lparam,
    UINT_PTR uIdSubclass,
    DWORD_PTR dwRefData)
{
  auto* st = reinterpret_cast<OptDialogState*>(dwRefData);
  if (msg == WM_NCDESTROY)
  {
    RemoveWindowSubclass(hwnd, darkListViewSubclassProc, uIdSubclass);
    return DefSubclassProc(hwnd, msg, wparam, lparam);
  }
  if (msg == WM_NOTIFY && st && st->is_dark)
  {
    auto* nm = reinterpret_cast<NMHDR*>(lparam);
    if (nm && nm->code == NM_CUSTOMDRAW && nm->hwndFrom == ListView_GetHeader(hwnd))
    {
      auto* cd = reinterpret_cast<NMCUSTOMDRAW*>(lparam);
      if (cd->dwDrawStage == CDDS_PREPAINT)
      {
        RECT hdr_rc{};
        GetClientRect(nm->hwndFrom, &hdr_rc);
        HBRUSH hbr = CreateSolidBrush(RGB(48, 48, 48));
        FillRect(cd->hdc, &hdr_rc, hbr);
        DeleteObject(hbr);
        HPEN pen = CreatePen(PS_SOLID, 1, RGB(68, 68, 68));
        HGDIOBJ old_pen = SelectObject(cd->hdc, pen);
        MoveToEx(cd->hdc, hdr_rc.left, hdr_rc.bottom - 1, nullptr);
        LineTo(cd->hdc, hdr_rc.right, hdr_rc.bottom - 1);
        SelectObject(cd->hdc, old_pen);
        DeleteObject(pen);
        return CDRF_NOTIFYITEMDRAW;
      }
      if (cd->dwDrawStage == CDDS_ITEMPREPAINT)
      {
        HBRUSH hbr = CreateSolidBrush(RGB(48, 48, 48));
        FillRect(cd->hdc, &cd->rc, hbr);
        DeleteObject(hbr);
        HPEN pen = CreatePen(PS_SOLID, 1, RGB(68, 68, 68));
        HGDIOBJ old_pen = SelectObject(cd->hdc, pen);
        MoveToEx(cd->hdc, cd->rc.right - 1, cd->rc.top, nullptr);
        LineTo(cd->hdc, cd->rc.right - 1, cd->rc.bottom);
        MoveToEx(cd->hdc, cd->rc.left, cd->rc.bottom - 1, nullptr);
        LineTo(cd->hdc, cd->rc.right, cd->rc.bottom - 1);
        SelectObject(cd->hdc, old_pen);
        DeleteObject(pen);

        HDITEMW hdi{};
        wchar_t buf[128]{};
        hdi.mask = HDI_TEXT;
        hdi.pszText = buf;
        hdi.cchTextMax = 128;
        Header_GetItem(nm->hwndFrom, static_cast<int>(cd->dwItemSpec), &hdi);
        SetBkMode(cd->hdc, TRANSPARENT);
        SetTextColor(cd->hdc, RGB(232, 232, 232));
        RECT trc = cd->rc;
        trc.left += MulDiv(6, st->dpi, 96);
        DrawTextW(cd->hdc, buf, -1, &trc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        return CDRF_SKIPDEFAULT;
      }
    }
  }
  return DefSubclassProc(hwnd, msg, wparam, lparam);
}

void stepNumSpin(NumSpinBinding const& b, int delta_steps)
{
  if (!b.edit || delta_steps == 0)
    return;
  int const len = GetWindowTextLengthW(b.edit);
  std::wstring buf(static_cast<size_t>(std::max(0, len)) + 1, L'\0');
  if (len > 0)
    GetWindowTextW(b.edit, buf.data(), len + 1);
  double cur = _wtof(buf.c_str());
  double next = std::clamp(cur + static_cast<double>(delta_steps) * b.step, b.min_val, b.max_val);
  if (b.is_float)
  {
    std::wstring txt = (b.float_decimals == 2)
        ? tt::core::formatString(L"%.2f", next)
        : tt::core::formatString(L"%.1f", next);
    SetWindowTextW(b.edit, txt.c_str());
  }
  else
  {
    long long const iv = std::llround(next);
    std::wstring txt = std::to_wstring(iv);
    SetWindowTextW(b.edit, txt.c_str());
  }
}

LRESULT CALLBACK darkEditSubclassProc(
    HWND hwnd,
    UINT msg,
    WPARAM wparam,
    LPARAM lparam,
    UINT_PTR uIdSubclass,
    DWORD_PTR dwRefData)
{
  auto* st = reinterpret_cast<OptDialogState*>(dwRefData);
  if (msg == WM_NCDESTROY)
  {
    RemoveWindowSubclass(hwnd, darkEditSubclassProc, uIdSubclass);
    return DefSubclassProc(hwnd, msg, wparam, lparam);
  }
  if (msg == WM_MOUSEWHEEL && st)
  {
    for (auto const& nb : st->num_spins)
    {
      if (nb.edit == hwnd)
      {
        int const delta = GET_WHEEL_DELTA_WPARAM(wparam);
        if (delta != 0)
        {
          stepNumSpin(nb, delta > 0 ? 1 : -1);
          if (nb.edit == st->ed_desk_lrc_size)
            pushLiveDeskLrc(*st);
          else if (nb.edit == st->ed_win_lrc_size || nb.edit == st->ed_lrc_space)
            pushLiveWinLrc(*st);
          else if (nb.edit == st->ed_fs_font_size || nb.edit == st->ed_fs_space)
            pushLiveFullscreen(*st);
          else if (nb.edit == st->ed_pl_font_size)
            pushLivePlaylist(*st);
        }
        return 0;
      }
    }
  }
  if (msg == WM_NCPAINT && st && st->is_dark)
  {
    HDC hdc = GetWindowDC(hwnd);
    if (hdc)
    {
      RECT rc{};
      GetWindowRect(hwnd, &rc);
      OffsetRect(&rc, -rc.left, -rc.top);

      HBRUSH bg_br = st->dark_edit_brush ? st->dark_edit_brush : static_cast<HBRUSH>(GetStockObject(DKGRAY_BRUSH));
      HPEN pen = CreatePen(PS_SOLID, 1, RGB(88, 88, 88));
      HGDIOBJ old_pen = SelectObject(hdc, pen);
      HGDIOBJ old_br = SelectObject(hdc, GetStockObject(NULL_BRUSH));
      Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
      SelectObject(hdc, old_br);
      SelectObject(hdc, old_pen);
      DeleteObject(pen);

      RECT inner{rc.left + 1, rc.top + 1, rc.right - 1, rc.bottom - 1};
      if (rc.right - rc.left > 4 && rc.bottom - rc.top > 4)
      {
        HRGN rgn_outer = CreateRectRgnIndirect(&inner);
        RECT client_rc{rc.left + 2, rc.top + 2, rc.right - 2, rc.bottom - 2};
        HRGN rgn_inner = CreateRectRgnIndirect(&client_rc);
        CombineRgn(rgn_outer, rgn_outer, rgn_inner, RGN_DIFF);
        FillRgn(hdc, rgn_outer, bg_br);
        DeleteObject(rgn_inner);
        DeleteObject(rgn_outer);
      }
      ReleaseDC(hwnd, hdc);
      return 0;
    }
  }
  return DefSubclassProc(hwnd, msg, wparam, lparam);
}

LRESULT CALLBACK darkTabSubclassProc(
    HWND hwnd,
    UINT msg,
    WPARAM wparam,
    LPARAM lparam,
    UINT_PTR uIdSubclass,
    DWORD_PTR dwRefData)
{
  auto* st = reinterpret_cast<OptDialogState*>(dwRefData);
  if (msg == WM_NCDESTROY)
  {
    RemoveWindowSubclass(hwnd, darkTabSubclassProc, uIdSubclass);
    return DefSubclassProc(hwnd, msg, wparam, lparam);
  }
  if (!st || !st->is_dark)
    return DefSubclassProc(hwnd, msg, wparam, lparam);

  if (msg == WM_ERASEBKGND)
    return 1;

  if (msg == WM_PAINT)
  {
    PAINTSTRUCT ps{};
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT rc{};
    GetClientRect(hwnd, &rc);

    HBRUSH bg_br = CreateSolidBrush(RGB(32, 32, 32));
    FillRect(hdc, &rc, bg_br);
    DeleteObject(bg_br);

    RECT body = rc;
    TabCtrl_AdjustRect(hwnd, FALSE, &body);
    body.left = rc.left;
    body.right = rc.right;
    body.bottom = rc.bottom;
    body.top = std::max<LONG>(rc.top + 18, body.top - 2);

    HPEN border_pen = CreatePen(PS_SOLID, 1, RGB(70, 70, 70));
    HGDIOBJ old_pen = SelectObject(hdc, border_pen);
    HGDIOBJ old_br = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Rectangle(hdc, body.left, body.top, body.right, body.bottom);

    HFONT font = reinterpret_cast<HFONT>(SendMessageW(hwnd, WM_GETFONT, 0, 0));
    HGDIOBJ old_font = font ? SelectObject(hdc, font) : nullptr;
    SetBkMode(hdc, TRANSPARENT);

    int const count = TabCtrl_GetItemCount(hwnd);
    int const cur = TabCtrl_GetCurSel(hwnd);
    for (int i = 0; i < count; ++i)
    {
      RECT item_rc{};
      if (!TabCtrl_GetItemRect(hwnd, i, &item_rc))
        continue;
      bool const sel = (i == cur);
      RECT tab_rc = item_rc;
      tab_rc.bottom = body.top + 1;
      if (i == 0)
        tab_rc.left = body.left;
      if (sel)
      {
        tab_rc.top = std::max<LONG>(0, tab_rc.top - 2);
      }
      HBRUSH tab_br = CreateSolidBrush(sel ? RGB(32, 32, 32) : RGB(45, 45, 45));
      FillRect(hdc, &tab_rc, tab_br);
      DeleteObject(tab_br);

      MoveToEx(hdc, tab_rc.left, tab_rc.bottom - 1, nullptr);
      LineTo(hdc, tab_rc.left, tab_rc.top);
      LineTo(hdc, tab_rc.right - 1, tab_rc.top);
      LineTo(hdc, tab_rc.right - 1, tab_rc.bottom);
      if (sel)
      {
        HPEN erase_pen = CreatePen(PS_SOLID, 1, RGB(32, 32, 32));
        HGDIOBJ p2 = SelectObject(hdc, erase_pen);
        MoveToEx(hdc, tab_rc.left + 1, body.top, nullptr);
        LineTo(hdc, tab_rc.right - 1, body.top);
        SelectObject(hdc, p2);
        DeleteObject(erase_pen);
      }

      wchar_t buf[64]{};
      TCITEMW tci{};
      tci.mask = TCIF_TEXT;
      tci.pszText = buf;
      tci.cchTextMax = 64;
      TabCtrl_GetItem(hwnd, i, &tci);
      SetTextColor(hdc, sel ? RGB(240, 240, 240) : RGB(190, 190, 190));
      DrawTextW(hdc, buf, -1, &tab_rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }

    if (old_font)
      SelectObject(hdc, old_font);
    SelectObject(hdc, old_br);
    SelectObject(hdc, old_pen);
    DeleteObject(border_pen);
    EndPaint(hwnd, &ps);
    return 0;
  }
  return DefSubclassProc(hwnd, msg, wparam, lparam);
}

LRESULT CALLBACK darkSpinSubclassProc(
    HWND hwnd,
    UINT msg,
    WPARAM wparam,
    LPARAM lparam,
    UINT_PTR uIdSubclass,
    DWORD_PTR dwRefData)
{
  auto* st = reinterpret_cast<OptDialogState*>(dwRefData);
  if (msg == WM_NCDESTROY)
  {
    RemoveWindowSubclass(hwnd, darkSpinSubclassProc, uIdSubclass);
    return DefSubclassProc(hwnd, msg, wparam, lparam);
  }
  if (!st || !st->is_dark)
    return DefSubclassProc(hwnd, msg, wparam, lparam);
  if (msg == WM_ERASEBKGND)
    return 1;
  if (msg == WM_PAINT)
  {
    PAINTSTRUCT ps{};
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT rc{};
    GetClientRect(hwnd, &rc);
    HBRUSH bg_br = CreateSolidBrush(RGB(45, 45, 45));
    FillRect(hdc, &rc, bg_br);
    DeleteObject(bg_br);

    HPEN pen = CreatePen(PS_SOLID, 1, RGB(82, 82, 82));
    HGDIOBJ old_pen = SelectObject(hdc, pen);
    HGDIOBJ old_br = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
    int const mid_y = (rc.top + rc.bottom) / 2;
    MoveToEx(hdc, rc.left, mid_y, nullptr);
    LineTo(hdc, rc.right, mid_y);

    HBRUSH arrow_br = CreateSolidBrush(RGB(220, 220, 220));
    HPEN arrow_pen = CreatePen(PS_SOLID, 1, RGB(220, 220, 220));
    SelectObject(hdc, arrow_br);
    SelectObject(hdc, arrow_pen);
    int const cx = (rc.left + rc.right) / 2;
    int const top_cy = (rc.top + mid_y) / 2;
    int const bot_cy = (mid_y + rc.bottom) / 2;
    POINT up_pts[3] = {{cx, top_cy - 2}, {cx - 3, top_cy + 1}, {cx + 3, top_cy + 1}};
    POINT dn_pts[3] = {{cx, bot_cy + 2}, {cx - 3, bot_cy - 1}, {cx + 3, bot_cy - 1}};
    Polygon(hdc, up_pts, 3);
    Polygon(hdc, dn_pts, 3);

    SelectObject(hdc, old_br);
    SelectObject(hdc, old_pen);
    DeleteObject(arrow_br);
    DeleteObject(arrow_pen);
    DeleteObject(pen);
    EndPaint(hwnd, &ps);
    return 0;
  }
  return DefSubclassProc(hwnd, msg, wparam, lparam);
}

LRESULT CALLBACK darkHotkeySubclassProc(
    HWND hwnd,
    UINT msg,
    WPARAM wparam,
    LPARAM lparam,
    UINT_PTR uIdSubclass,
    DWORD_PTR dwRefData)
{
  auto* st = reinterpret_cast<OptDialogState*>(dwRefData);
  if (msg == WM_NCDESTROY)
  {
    RemoveWindowSubclass(hwnd, darkHotkeySubclassProc, uIdSubclass);
    return DefSubclassProc(hwnd, msg, wparam, lparam);
  }
  if (!st || !st->is_dark)
    return DefSubclassProc(hwnd, msg, wparam, lparam);
  if (msg == WM_ERASEBKGND)
    return 1;
  if (msg == WM_PAINT)
  {
    PAINTSTRUCT ps{};
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT rc{};
    GetClientRect(hwnd, &rc);
    HBRUSH bg_br = CreateSolidBrush(RGB(45, 45, 45));
    FillRect(hdc, &rc, bg_br);
    DeleteObject(bg_br);

    bool const focused = (GetFocus() == hwnd);
    HPEN pen = CreatePen(PS_SOLID, 1, focused ? RGB(76, 154, 245) : RGB(88, 88, 88));
    HGDIOBJ old_pen = SelectObject(hdc, pen);
    HGDIOBJ old_br = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
    SelectObject(hdc, old_br);
    SelectObject(hdc, old_pen);
    DeleteObject(pen);

    LRESULT const hk = SendMessageW(hwnd, HKM_GETHOTKEY, 0, 0);
    UINT const vk = LOBYTE(LOWORD(hk));
    UINT const mods = HIBYTE(LOWORD(hk));
    std::wstring text;
    if (vk == 0)
    {
      text = L"None";
    }
    else
    {
      if (mods & HOTKEYF_CONTROL) text += L"Ctrl + ";
      if (mods & HOTKEYF_SHIFT) text += L"Shift + ";
      if (mods & HOTKEYF_ALT) text += L"Alt + ";
      UINT const scan = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
      LONG lParamKey = static_cast<LONG>(scan << 16);
      if (mods & HOTKEYF_EXT) lParamKey |= (1 << 24);
      wchar_t kname[64]{};
      if (GetKeyNameTextW(lParamKey, kname, 64) > 0)
        text += kname;
      else
        text += std::to_wstring(vk);
    }

    HFONT font = reinterpret_cast<HFONT>(SendMessageW(hwnd, WM_GETFONT, 0, 0));
    HGDIOBJ old_font = font ? SelectObject(hdc, font) : nullptr;
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(238, 238, 238));
    RECT trc = rc;
    trc.left += 5;
    trc.right -= 4;
    DrawTextW(hdc, text.c_str(), -1, &trc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    if (old_font)
      SelectObject(hdc, old_font);
    EndPaint(hwnd, &ps);
    return 0;
  }
  return DefSubclassProc(hwnd, msg, wparam, lparam);
}

void attachDarkSubclasses(HWND dlg, OptDialogState* st)
{
  EnumChildWindows(
      dlg,
      [](HWND child, LPARAM lp) -> BOOL {
        wchar_t cls[64]{};
        GetClassNameW(child, cls, 64);
        if (_wcsicmp(cls, L"Button") == 0)
        {
          LONG_PTR const type = GetWindowLongPtrW(child, GWL_STYLE) & BS_TYPEMASK;
          if (type == BS_CHECKBOX || type == BS_AUTOCHECKBOX ||
              type == BS_RADIOBUTTON || type == BS_AUTORADIOBUTTON ||
              type == BS_GROUPBOX)
          {
            SetWindowSubclass(child, darkButtonSubclassProc, 1, static_cast<DWORD_PTR>(lp));
          }
        }
        else if (_wcsicmp(cls, L"SysListView32") == 0)
        {
          SetWindowSubclass(child, darkListViewSubclassProc, 2, static_cast<DWORD_PTR>(lp));
          if (HWND hdr = ListView_GetHeader(child))
            SetWindowSubclass(hdr, darkHeaderSubclassProc, 3, static_cast<DWORD_PTR>(lp));
        }
        else if (_wcsicmp(cls, L"Edit") == 0)
        {
          SetWindowSubclass(child, darkEditSubclassProc, 3, static_cast<DWORD_PTR>(lp));
        }
        else if (_wcsicmp(cls, WC_TABCONTROLW) == 0)
        {
          SetWindowSubclass(child, darkTabSubclassProc, 4, static_cast<DWORD_PTR>(lp));
        }
        else if (_wcsicmp(cls, UPDOWN_CLASSW) == 0)
        {
          SetWindowSubclass(child, darkSpinSubclassProc, 5, static_cast<DWORD_PTR>(lp));
        }
        else if (_wcsicmp(cls, HOTKEY_CLASSW) == 0)
        {
          SetWindowSubclass(child, darkHotkeySubclassProc, 6, static_cast<DWORD_PTR>(lp));
        }
        return TRUE;
      },
      reinterpret_cast<LPARAM>(st));
}

LRESULT CALLBACK optionsWndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
  auto* st = reinterpret_cast<OptDialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  switch (msg)
  {
    case WM_ERASEBKGND:
      if (st && st->is_dark && st->dark_bg_brush)
      {
        RECT rc{};
        GetClientRect(hwnd, &rc);
        FillRect(reinterpret_cast<HDC>(wparam), &rc, st->dark_bg_brush);
        return 1;
      }
      break;
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
      if (st)
      {
        HDC hdc = reinterpret_cast<HDC>(wparam);
        if (st->is_dark && st->dark_bg_brush)
        {
          SetTextColor(hdc, RGB(232, 232, 232));
          SetBkColor(hdc, RGB(32, 32, 32));
          return reinterpret_cast<LRESULT>(st->dark_bg_brush);
        }
        HWND ctrl = reinterpret_cast<HWND>(lparam);
        bool in_tab = false;
        if (st->current_page == 4)
        {
          for (auto const& vec : st->vis_sub_ctrls)
            if (std::find(vec.begin(), vec.end(), ctrl) != vec.end()) { in_tab = true; break; }
        }
        else if (st->current_page == 6)
        {
          for (auto const& vec : st->lrc_sub_ctrls)
            if (std::find(vec.begin(), vec.end(), ctrl) != vec.end()) { in_tab = true; break; }
        }
        if (in_tab)
        {
          SetBkColor(hdc, RGB(255, 255, 255));
          return reinterpret_cast<LRESULT>(GetStockObject(WHITE_BRUSH));
        }
      }
      break;
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX:
      if (st && st->is_dark && st->dark_edit_brush)
      {
        HDC hdc = reinterpret_cast<HDC>(wparam);
        SetTextColor(hdc, RGB(238, 238, 238));
        SetBkColor(hdc, RGB(45, 45, 45));
        return reinterpret_cast<LRESULT>(st->dark_edit_brush);
      }
      break;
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
        COLORREF const bg = selected ? RGB(43, 108, 196) : (st->is_dark ? RGB(38, 38, 38) : RGB(255, 255, 255));
        COLORREF const fg = selected ? RGB(255, 255, 255) : (st->is_dark ? RGB(230, 230, 230) : RGB(40, 44, 52));
        HBRUSH bg_br = CreateSolidBrush(bg);
        FillRect(dis->hDC, &dis->rcItem, bg_br);
        DeleteObject(bg_br);

        if (!selected)
        {
          HPEN pen = CreatePen(PS_SOLID, 1, st->is_dark ? RGB(60, 60, 60) : RGB(232, 236, 242));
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
        FillRect(dis->hDC, &dis->rcItem,
                 (st->is_dark && st->dark_bg_brush)
                     ? st->dark_bg_brush
                     : reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1));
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
        SetTextColor(dis->hDC, st->is_dark ? RGB(110, 175, 245) : RGB(35, 90, 180));
        RECT src{dis->rcItem.left + MulDiv(204, st->dpi, 96), dis->rcItem.top + MulDiv(12, st->dpi, 96), dis->rcItem.right, dis->rcItem.bottom};
        DrawTextW(dis->hDC, L"重建版", -1, &src, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        SelectObject(dis->hDC, old_f);
        return TRUE;
      }
      if (dis->CtlID == kIdSkinPreview)
      {
        HBRUSH bg = CreateSolidBrush(st->is_dark ? RGB(28, 28, 28) : RGB(246, 247, 250));
        FillRect(dis->hDC, &dis->rcItem, bg);
        DeleteObject(bg);
        HBRUSH border_br = CreateSolidBrush(st->is_dark ? RGB(75, 75, 75) : RGB(160, 160, 160));
        FrameRect(dis->hDC, &dis->rcItem, border_br);
        DeleteObject(border_br);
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
      if (st && (reinterpret_cast<HWND>(lparam) == st->slider_desk_text_alpha ||
                 reinterpret_cast<HWND>(lparam) == st->slider_desk_bg_alpha))
      {
        pushLiveDeskLrc(*st);
        return 0;
      }
      break;
    case WM_NOTIFY:
      if (st)
      {
        auto* nm = reinterpret_cast<NMHDR*>(lparam);
        if (nm && nm->code == UDN_DELTAPOS)
        {
          auto* nmud = reinterpret_cast<NMUPDOWN*>(lparam);
          for (auto const& nb : st->num_spins)
          {
            if (nb.spin == nm->hwndFrom)
            {
              stepNumSpin(nb, nmud->iDelta);
              if (nb.edit == st->ed_desk_lrc_size)
                pushLiveDeskLrc(*st);
              else if (nb.edit == st->ed_win_lrc_size || nb.edit == st->ed_lrc_space)
                pushLiveWinLrc(*st);
              else if (nb.edit == st->ed_fs_font_size || nb.edit == st->ed_fs_space)
                pushLiveFullscreen(*st);
              else if (nb.edit == st->ed_pl_font_size)
                pushLivePlaylist(*st);
              SetWindowLongPtrW(hwnd, DWLP_MSGRESULT, 1);
              return TRUE;
            }
          }
        }
        if (nm && nm->hwndFrom == st->vis_sub_tab && nm->code == TCN_SELCHANGE)
        {
          showVisSubTab(*st, TabCtrl_GetCurSel(st->vis_sub_tab));
          return 0;
        }
        if (nm && nm->hwndFrom == st->lrc_sub_tab && nm->code == TCN_SELCHANGE)
        {
          showLyricSubTab(*st, TabCtrl_GetCurSel(st->lrc_sub_tab));
          return 0;
        }
        if (nm && st->is_dark && nm->code == NM_CUSTOMDRAW &&
            (nm->hwndFrom == st->slider_vis_fps || nm->hwndFrom == st->slider_desk_text_alpha || nm->hwndFrom == st->slider_desk_bg_alpha))
        {
          auto* cd = reinterpret_cast<NMCUSTOMDRAW*>(lparam);
          if (cd->dwDrawStage == CDDS_PREPAINT)
            return CDRF_NOTIFYITEMDRAW;
          if (cd->dwDrawStage == CDDS_ITEMPREPAINT)
          {
            if (cd->dwItemSpec == TBCD_TICS)
              return CDRF_SKIPDEFAULT;
            if (cd->dwItemSpec == TBCD_CHANNEL)
            {
              RECT trc = cd->rc;
              int const cy = (trc.top + trc.bottom) / 2;
              int const half_h = std::max(1, MulDiv(2, st->dpi, 96));
              RECT bar{trc.left, cy - half_h, trc.right, cy + half_h};
              HBRUSH bg_br = CreateSolidBrush(RGB(78, 78, 78));
              FillRect(cd->hdc, &bar, bg_br);
              DeleteObject(bg_br);

              int const rmin = static_cast<int>(SendMessageW(nm->hwndFrom, TBM_GETRANGEMIN, 0, 0));
              int const rmax = static_cast<int>(SendMessageW(nm->hwndFrom, TBM_GETRANGEMAX, 0, 0));
              int const pos = static_cast<int>(SendMessageW(nm->hwndFrom, TBM_GETPOS, 0, 0));
              if (rmax > rmin)
              {
                double const ratio = std::clamp(static_cast<double>(pos - rmin) / static_cast<double>(rmax - rmin), 0.0, 1.0);
                RECT fill_rc = bar;
                fill_rc.right = bar.left + static_cast<LONG>(std::lround(ratio * static_cast<double>(bar.right - bar.left)));
                if (fill_rc.right > fill_rc.left)
                {
                  HBRUSH acc_br = CreateSolidBrush(RGB(0, 120, 212));
                  FillRect(cd->hdc, &fill_rc, acc_br);
                  DeleteObject(acc_br);
                }
              }
              return CDRF_SKIPDEFAULT;
            }
            if (cd->dwItemSpec == TBCD_THUMB)
            {
              bool const pressed = (cd->uItemState & CDIS_SELECTED) != 0;
              bool const hot = (cd->uItemState & CDIS_HOT) != 0;
              COLORREF const fill_c = pressed ? RGB(0, 100, 190) : (hot ? RGB(0, 145, 240) : RGB(210, 210, 210));
              COLORREF const border_c = pressed ? RGB(0, 120, 212) : (hot ? RGB(80, 185, 255) : RGB(150, 150, 150));
              HBRUSH fbr = CreateSolidBrush(fill_c);
              HPEN pen = CreatePen(PS_SOLID, 1, border_c);
              HGDIOBJ old_br = SelectObject(cd->hdc, fbr);
              HGDIOBJ old_pen = SelectObject(cd->hdc, pen);
              Rectangle(cd->hdc, cd->rc.left, cd->rc.top, cd->rc.right, cd->rc.bottom);
              SelectObject(cd->hdc, old_br);
              SelectObject(cd->hdc, old_pen);
              DeleteObject(fbr);
              DeleteObject(pen);
              return CDRF_SKIPDEFAULT;
            }
          }
        }
        if (nm && nm->hwndFrom == st->lv_hotkeys && nm->code == LVN_ITEMCHANGED)
        {
          auto const* nmlv = reinterpret_cast<NMLISTVIEW const*>(lparam);
          if ((nmlv->uNewState & LVIS_SELECTED) != 0 &&
              nmlv->iItem >= 0 &&
              static_cast<size_t>(nmlv->iItem) < st->draft.hotkeys.size())
          {
            st->hk_selected_row = nmlv->iItem;
            auto const& b = st->draft.hotkeys[static_cast<size_t>(nmlv->iItem)];
            if (st->hk_local)
              SendMessageW(st->hk_local, HKM_SETHOTKEY, MAKEWORD(b.local.vk, b.local.modifiers), 0);
            if (st->hk_global)
              SendMessageW(st->hk_global, HKM_SETHOTKEY, MAKEWORD(b.global.vk, b.global.modifiers), 0);
          }
          return 0;
        }
        if (nm && st->is_dark && nm->code == NM_CUSTOMDRAW &&
            (nm->hwndFrom == st->lv_dev_info || nm->hwndFrom == st->lv_hotkeys || nm->hwndFrom == st->lv_lrc_dirs))
        {
          auto* lvcd = reinterpret_cast<NMLVCUSTOMDRAW*>(lparam);
          if (lvcd->nmcd.dwDrawStage == CDDS_PREPAINT)
            return CDRF_NOTIFYITEMDRAW;
          if (lvcd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT)
            return CDRF_NOTIFYPOSTPAINT;
          if (lvcd->nmcd.dwDrawStage == CDDS_ITEMPOSTPAINT)
          {
            RECT rc{};
            rc.left = LVIR_BOUNDS;
            SendMessageW(nm->hwndFrom, LVM_GETITEMRECT, lvcd->nmcd.dwItemSpec, reinterpret_cast<LPARAM>(&rc));
            HPEN pen = CreatePen(PS_SOLID, 1, RGB(58, 58, 58));
            HGDIOBJ old_pen = SelectObject(lvcd->nmcd.hdc, pen);
            MoveToEx(lvcd->nmcd.hdc, rc.left, rc.bottom - 1, nullptr);
            LineTo(lvcd->nmcd.hdc, rc.right, rc.bottom - 1);
            if (HWND hdr = ListView_GetHeader(nm->hwndFrom))
            {
              int const col_count = Header_GetItemCount(hdr);
              int col_x = rc.left;
              for (int c = 0; c < col_count - 1; ++c)
              {
                col_x += ListView_GetColumnWidth(nm->hwndFrom, c);
                MoveToEx(lvcd->nmcd.hdc, col_x - 1, rc.top, nullptr);
                LineTo(lvcd->nmcd.hdc, col_x - 1, rc.bottom);
              }
            }
            SelectObject(lvcd->nmcd.hdc, old_pen);
            DeleteObject(pen);
            return CDRF_DODEFAULT;
          }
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
        populateOptDeviceProps(*st);
        return 0;
      }
      if (LOWORD(wparam) == kIdComboDevice && HIWORD(wparam) == CBN_SELCHANGE)
      {
        populateOptDeviceProps(*st);
        return 0;
      }
      if ((LOWORD(wparam) == kIdFsUnifiedChk && HIWORD(wparam) == BN_CLICKED) ||
          (LOWORD(wparam) == kIdFsVisualCombo && HIWORD(wparam) == CBN_SELCHANGE))
      {
        int const old_slot = std::clamp(st->fs_active_slot, 0, 4);
        if (st->combo_fs_pos)
        {
          size_t const psel = static_cast<size_t>(SendMessageW(st->combo_fs_pos, CB_GETCURSEL, 0, 0));
          if (psel < kFsPosLabels.size())
            st->draft.fs_pos_relation[static_cast<size_t>(old_slot)] = static_cast<int>(psel);
        }
        if (st->combo_fs_pct)
        {
          size_t const csel = static_cast<size_t>(SendMessageW(st->combo_fs_pct, CB_GETCURSEL, 0, 0));
          if (csel < kFsLyricPctOptions.size())
            st->draft.fs_lyric_percent[static_cast<size_t>(old_slot)] = kFsLyricPctOptions[csel];
        }
        bool const unified = st->chk_fs_unified && (SendMessageW(st->chk_fs_unified, BM_GETCHECK, 0, 0) == BST_CHECKED);
        int const vsel = st->combo_fs_visual ? std::clamp(static_cast<int>(SendMessageW(st->combo_fs_visual, CB_GETCURSEL, 0, 0)), 0, 3) : 0;
        st->fs_active_slot = unified ? 0 : (vsel + 1);
        if (st->combo_fs_visual)
          EnableWindow(st->combo_fs_visual, !unified);
        int const new_slot = std::clamp(st->fs_active_slot, 0, 4);
        if (st->combo_fs_pos)
          SendMessageW(st->combo_fs_pos, CB_SETCURSEL, static_cast<size_t>(std::clamp(st->draft.fs_pos_relation[static_cast<size_t>(new_slot)], 0, 4)), 0);
        if (st->combo_fs_pct)
        {
          size_t pct_sel = kFsLyricPctOptions.size() - 1;
          for (size_t i = 0; i < kFsLyricPctOptions.size(); ++i)
          {
            if (kFsLyricPctOptions[i] == st->draft.fs_lyric_percent[static_cast<size_t>(new_slot)])
              pct_sel = i;
          }
          SendMessageW(st->combo_fs_pct, CB_SETCURSEL, pct_sel, 0);
        }
        return 0;
      }
      if (LOWORD(wparam) == kIdChkTagFormat && HIWORD(wparam) == BN_CLICKED)
      {
        if (st->ed_tag_format)
          EnableWindow(st->ed_tag_format, SendMessageW(st->chk_tag_format, BM_GETCHECK, 0, 0) == BST_CHECKED ? TRUE : FALSE);
        return 0;
      }
      if (LOWORD(wparam) == kIdComboOutChannels && HIWORD(wparam) == CBN_SELCHANGE)
      {
        int const sel = static_cast<int>(SendMessageW(st->combo_downmix, CB_GETCURSEL, 0, 0));
        if (st->chk_norm_matrix)
        {
          EnableWindow(st->chk_norm_matrix, sel > 0);
          InvalidateRect(st->chk_norm_matrix, nullptr, TRUE);
          UpdateWindow(st->chk_norm_matrix);
        }
        populateOptDeviceProps(*st);
        return 0;
      }
      if (LOWORD(wparam) == kIdHkSet && HIWORD(wparam) == BN_CLICKED)
      {
        int row = st->hk_selected_row;
        if (row < 0 && st->lv_hotkeys)
          row = ListView_GetNextItem(st->lv_hotkeys, -1, LVNI_SELECTED);
        if (row >= 0 && static_cast<size_t>(row) < st->draft.hotkeys.size())
        {
          WORD const loc_w = st->hk_local ? static_cast<WORD>(SendMessageW(st->hk_local, HKM_GETHOTKEY, 0, 0)) : 0;
          WORD const glb_w = st->hk_global ? static_cast<WORD>(SendMessageW(st->hk_global, HKM_GETHOTKEY, 0, 0)) : 0;
          auto& b = st->draft.hotkeys[static_cast<size_t>(row)];
          b.local = {LOBYTE(loc_w), HIBYTE(loc_w)};
          b.global = {LOBYTE(glb_w), HIBYTE(glb_w)};
          std::wstring loc_s = formatHotKeyChord(b.local);
          std::wstring glb_s = formatHotKeyChord(b.global);
          ListView_SetItemText(st->lv_hotkeys, row, 1, loc_s.data());
          ListView_SetItemText(st->lv_hotkeys, row, 2, glb_s.data());
        }
        return 0;
      }
      if (LOWORD(wparam) == kIdHkReset && HIWORD(wparam) == BN_CLICKED)
      {
        st->draft.hotkeys = defaultHotKeyBindings();
        if (st->lv_hotkeys)
        {
          for (size_t i = 0; i < st->draft.hotkeys.size(); ++i)
          {
            std::wstring loc_s = formatHotKeyChord(st->draft.hotkeys[i].local);
            std::wstring glb_s = formatHotKeyChord(st->draft.hotkeys[i].global);
            ListView_SetItemText(st->lv_hotkeys, static_cast<int>(i), 1, loc_s.data());
            ListView_SetItemText(st->lv_hotkeys, static_cast<int>(i), 2, glb_s.data());
          }
          int const row = (st->hk_selected_row >= 0 && static_cast<size_t>(st->hk_selected_row) < st->draft.hotkeys.size()) ? st->hk_selected_row : 0;
          if (!st->draft.hotkeys.empty())
          {
            auto const& b = st->draft.hotkeys[static_cast<size_t>(row)];
            if (st->hk_local)
              SendMessageW(st->hk_local, HKM_SETHOTKEY, MAKEWORD(b.local.vk, b.local.modifiers), 0);
            if (st->hk_global)
              SendMessageW(st->hk_global, HKM_SETHOTKEY, MAKEWORD(b.global.vk, b.global.modifiers), 0);
          }
        }
        return 0;
      }
      if (LOWORD(wparam) == kIdComboResample && HIWORD(wparam) == CBN_SELCHANGE)
      {
        int const sel = static_cast<int>(SendMessageW(st->combo_resample, CB_GETCURSEL, 0, 0));
        if (st->combo_resample_q)
        {
          EnableWindow(st->combo_resample_q, sel > 0);
          InvalidateRect(st->combo_resample_q, nullptr, TRUE);
          UpdateWindow(st->combo_resample_q);
        }
        populateOptDeviceProps(*st);
        return 0;
      }
      if ((LOWORD(wparam) == kIdComboResampleQ && HIWORD(wparam) == CBN_SELCHANGE) ||
          (LOWORD(wparam) == kIdChkNormMatrix && HIWORD(wparam) == BN_CLICKED))
      {
        if (st->params.on_live_mix_opts)
        {
          tt::audio::ChannelMixOptions live = st->draft.mix_opts;
          live.normalize_matrix = st->chk_norm_matrix && (SendMessageW(st->chk_norm_matrix, BM_GETCHECK, 0, 0) == BST_CHECKED);
          if (st->combo_resample_q)
          {
            int const qsel = static_cast<int>(SendMessageW(st->combo_resample_q, CB_GETCURSEL, 0, 0));
            if (qsel >= 0 && qsel <= 4)
              live.resample_quality = qsel;
          }
          st->params.on_live_mix_opts(live);
        }
        return 0;
      }
      if (LOWORD(wparam) == kIdBtnUiFont && HIWORD(wparam) == BN_CLICKED)
      {
        LOGFONTW lf{};
        lf.lfWeight = FW_NORMAL;
        lf.lfCharSet = DEFAULT_CHARSET;
        auto const cur_chain = tt::core::parseFontFamilyList(st->draft.font_family);
        std::wstring const init_face = cur_chain.empty() ? L"Segoe UI" : cur_chain.front();
        wcsncpy_s(lf.lfFaceName, init_face.c_str(), _TRUNCATE);
        CHOOSEFONTW cf{sizeof(cf)};
        cf.hwndOwner = hwnd;
        cf.lpLogFont = &lf;
        cf.Flags = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT | CF_FORCEFONTEXIST | CF_LIMITSIZE;
        cf.nSizeMin = 8;
        cf.nSizeMax = 16;
        if (ChooseFontW(&cf))
        {
          st->draft.font_family = lf.lfFaceName;
        }
        return 0;
      }
      if (LOWORD(wparam) == kIdDeskComboLines && HIWORD(wparam) == CBN_SELCHANGE)
      {
        if (st->combo_desk_lines && st->combo_desk_align)
        {
          bool const two_lines = (SendMessageW(st->combo_desk_lines, CB_GETCURSEL, 0, 0) == 1);
          int cur_align = static_cast<int>(SendMessageW(st->combo_desk_align, CB_GETCURSEL, 0, 0));
          if (!two_lines && cur_align == 3)
            cur_align = 0;
          SendMessageW(st->combo_desk_align, CB_RESETCONTENT, 0, 0);
          for (wchar_t const* al : {L"居中", L"左对齐", L"右对齐"})
            SendMessageW(st->combo_desk_align, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(al));
          if (two_lines)
            SendMessageW(st->combo_desk_align, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"左右分离"));
          SendMessageW(st->combo_desk_align, CB_SETCURSEL, std::clamp(cur_align, 0, two_lines ? 3 : 2), 0);
          pushLiveDeskLrc(*st);
        }
        return 0;
      }
      if (st && lparam != 0)
      {
        HWND src = reinterpret_cast<HWND>(lparam);
        if ((HIWORD(wparam) == CBN_SELCHANGE && src == st->combo_desk_align) ||
            (HIWORD(wparam) == BN_CLICKED &&
             (src == st->chk_desk_karaoke || src == st->chk_desk_auto_width ||
              src == st->chk_desk_unlock_close || src == st->chk_desk_shadow)))
        {
          pushLiveDeskLrc(*st);
          return 0;
        }
        if ((HIWORD(wparam) == CBN_SELCHANGE &&
             (src == st->combo_fs_align || src == st->combo_fs_fade)) ||
            (HIWORD(wparam) == BN_CLICKED &&
             (src == st->chk_fs_fade_cur || src == st->chk_fs_karaoke ||
              src == st->chk_fs_trans || src == st->chk_fs_autofont)))
        {
          pushLiveFullscreen(*st);
          return 0;
        }
        if ((HIWORD(wparam) == CBN_SELCHANGE && (src == st->combo_lrc_align || src == st->combo_lrc_fade)) ||
            (HIWORD(wparam) == BN_CLICKED &&
             (src == st->chk_lrc_fade_cur || src == st->chk_lrc_karaoke ||
              src == st->chk_lrc_trans || src == st->chk_lrc_trans_skin ||
              src == st->chk_lrc_auto_width || src == st->chk_lrc_drag_seek)))
        {
          if (src == st->chk_lrc_trans && st->chk_lrc_trans_skin)
          {
            bool const tr_on = (SendMessageW(st->chk_lrc_trans, BM_GETCHECK, 0, 0) == BST_CHECKED);
            EnableWindow(st->chk_lrc_trans_skin, tr_on ? TRUE : FALSE);
            InvalidateRect(st->chk_lrc_trans_skin, nullptr, TRUE);
          }
          pushLiveWinLrc(*st);
          return 0;
        }
        if (HIWORD(wparam) == BN_CLICKED && src == st->chk_show_num)
        {
          pushLivePlaylist(*st);
          return 0;
        }
        if (HIWORD(wparam) == EN_KILLFOCUS)
        {
          for (auto const& ns : st->num_spins)
          {
            if (ns.edit != src)
              continue;
            std::wstring const raw = getOptEditStr(ns.edit);
            if (ns.is_float)
            {
              double v = _wtof(raw.c_str());
              if (ns.edit == st->ed_speed && v <= 0.0)
                v = 1.0;
              double const clamped = std::clamp(v, ns.min_val, ns.max_val);
              wchar_t fmt[16]{};
              swprintf_s(fmt, L"%%.%df", std::clamp(ns.float_decimals, 0, 4));
              SetWindowTextW(ns.edit, tt::core::formatString(fmt, clamped).c_str());
            }
            else
            {
              int const min_i = static_cast<int>(std::lround(ns.min_val));
              int const max_i = static_cast<int>(std::lround(ns.max_val));
              int const clamped = std::clamp(_wtoi(raw.c_str()), min_i, max_i);
              SetWindowTextW(ns.edit, std::to_wstring(clamped).c_str());
            }
            return 0;
          }
        }
        if (HIWORD(wparam) == EN_CHANGE && IsWindowVisible(src) && !st->syncing_skin_ui)
        {
          if (src == st->ed_pl_font_size)
          {
            pushLivePlaylist(*st);
            return 0;
          }
          if (src == st->ed_desk_lrc_size)
          {
            pushLiveDeskLrc(*st);
            return 0;
          }
          if (src == st->ed_win_lrc_size || src == st->ed_lrc_space)
          {
            pushLiveWinLrc(*st);
            return 0;
          }
          if (src == st->ed_fs_font_size || src == st->ed_fs_space)
          {
            pushLiveFullscreen(*st);
            return 0;
          }
        }
      }
      if (LOWORD(wparam) == kIdDeskChkOutline)
      {
        bool const on = (SendMessageW(st->chk_desk_outline, BM_GETCHECK, 0, 0) == BST_CHECKED);
        if (st->btn_desk_color_outline)
          EnableWindow(st->btn_desk_color_outline, on ? TRUE : FALSE);
        pushLiveDeskLrc(*st);
        return 0;
      }
      if (LOWORD(wparam) == kIdDeskChkShowBg)
      {
        bool const on = (SendMessageW(st->chk_desk_show_bg, BM_GETCHECK, 0, 0) == BST_CHECKED);
        if (st->btn_desk_color_bg)
          EnableWindow(st->btn_desk_color_bg, on ? TRUE : FALSE);
        pushLiveDeskLrc(*st);
        return 0;
      }
      if (LOWORD(wparam) == kIdWinBtnFont || LOWORD(wparam) == kIdDeskBtnFont)
      {
        bool const is_desk = (LOWORD(wparam) == kIdDeskBtnFont);
        std::wstring& fam = is_desk ? st->draft.desklrc_font_family : st->draft.lyric_font_family;
        int& sz_pt = is_desk ? st->draft.desklrc_font_size : st->draft.lyric_font_size;
        int& weight = is_desk ? st->draft.desklrc_font_weight : st->draft.lyric_font_weight;
        bool& italic = is_desk ? st->draft.desklrc_font_italic : st->draft.lyric_font_italic;
        HWND ed_fam = is_desk ? st->ed_desk_lrc_font : st->ed_win_lrc_font;
        if (ed_fam)
          fam = tt::core::normalizeFontFamilyList(getOptEditStr(ed_fam));
        auto const cur_list = tt::core::parseFontFamilyList(fam);
        std::wstring const init_face = cur_list.empty() ? L"Microsoft YaHei UI" : cur_list.front();

        LOGFONTW lf{};
        HDC hdc = GetDC(hwnd);
        int const log_py = hdc ? GetDeviceCaps(hdc, LOGPIXELSY) : 96;
        if (hdc) ReleaseDC(hwnd, hdc);
        lf.lfHeight = -MulDiv(std::max(8, sz_pt), log_py, 72);
        lf.lfWeight = std::clamp(weight, 100, 900);
        lf.lfItalic = italic ? TRUE : FALSE;
        lf.lfCharSet = DEFAULT_CHARSET;
        wcsncpy_s(lf.lfFaceName, init_face.c_str(), _TRUNCATE);
        CHOOSEFONTW cf{sizeof(cf)};
        cf.hwndOwner = hwnd;
        cf.lpLogFont = &lf;
        cf.Flags = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT | CF_FORCEFONTEXIST;
        if (ChooseFontW(&cf))
        {
          fam = lf.lfFaceName;
          sz_pt = std::clamp(cf.iPointSize / 10, is_desk ? 12 : 8, is_desk ? 72 : 48);
          weight = (lf.lfWeight > 0) ? std::clamp<int>(lf.lfWeight, 100, 900) : FW_NORMAL;
          italic = (lf.lfItalic != FALSE);
          if (ed_fam)
            SetWindowTextW(ed_fam, fam.c_str());
        }
        return 0;
      }
      if (LOWORD(wparam) == kIdDeskBtnPreset)
      {
        static wchar_t const* const kPresetNames[3] = {L"千千物语", L"盛夏果实", L"桃之夭夭"};
        HMENU menu = CreatePopupMenu();
        HMENU edit_sub = CreatePopupMenu();
        for (UINT i = 0; i < 3; ++i)
        {
          AppendMenuW(menu, MF_STRING, 1 + i, kPresetNames[i]);
          AppendMenuW(edit_sub, MF_STRING, 11 + i, kPresetNames[i]);
        }
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(edit_sub), L"修改预设方案");

        RECT br{};
        GetWindowRect(reinterpret_cast<HWND>(lparam), &br);
        UINT const cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, br.left, br.bottom, 0, hwnd, nullptr);
        DestroyMenu(menu);

        auto getBtnColor = [&](UINT_PTR id, std::uint32_t fallback) {
          for (auto const& cb : st->color_btns)
            if (cb.id == id) return cb.color;
          return fallback;
        };
        auto setBtnColor = [&](UINT_PTR id, std::uint32_t col) {
          for (auto& cb : st->color_btns)
          {
            if (cb.id == id)
            {
              cb.color = col;
              if (HWND b = GetDlgItem(hwnd, static_cast<int>(id)))
                InvalidateRect(b, nullptr, FALSE);
              break;
            }
          }
        };

        if (cmd >= 1 && cmd <= 3)
        {
          auto const& prof = st->draft.desklrc_profiles[cmd - 1];
          setBtnColor(kIdColorBtnBase + 3, prof.text);
          setBtnColor(kIdColorBtnBase + 4, prof.hilight);
          setBtnColor(kIdDeskColorOutline, prof.outline);
          pushLiveDeskLrc(*st);
        }
        else if (cmd >= 11 && cmd <= 13)
        {
          size_t const idx = cmd - 11;
          auto& prof = st->draft.desklrc_profiles[idx];
          prof.text = getBtnColor(kIdColorBtnBase + 3, prof.text);
          prof.hilight = getBtnColor(kIdColorBtnBase + 4, prof.hilight);
          prof.outline = getBtnColor(kIdDeskColorOutline, prof.outline);
          if (st->params.config)
            st->params.config->desklrc_profiles[idx] = prof;
          pushLiveDeskLrc(*st);
        }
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
              if (cb.id == kIdColorBtnBase + 0 || cb.id == kIdColorBtnBase + 1 || cb.id == kIdColorBtnBase + 2)
              {
                pushLiveWinLrc(*st);
              }
              else if (cb.id == kIdColorBtnBase + 3 || cb.id == kIdColorBtnBase + 4 ||
                  cb.id == kIdDeskColorOutline || cb.id == kIdDeskColorBg)
              {
                pushLiveDeskLrc(*st);
              }
              else if (cb.id == kIdFsColorText || cb.id == kIdFsColorHilight || cb.id == kIdFsColorBg)
              {
                pushLiveFullscreen(*st);
              }
              else if (cb.id >= kIdPlColorText && cb.id <= kIdPlColorBg2)
              {
                pushLivePlaylist(*st);
              }
            }
            break;
          }
        }
        return 0;
      }
      if (LOWORD(wparam) == IDOK)
      {
        for (auto const& ns : st->num_spins)
        {
          if (!ns.edit)
            continue;
          std::wstring const raw = getOptEditStr(ns.edit);
          if (ns.is_float)
          {
            double v = _wtof(raw.c_str());
            if (ns.edit == st->ed_speed && v <= 0.0)
              v = 1.0;
            double const clamped = std::clamp(v, ns.min_val, ns.max_val);
            wchar_t fmt[16]{};
            swprintf_s(fmt, L"%%.%df", std::clamp(ns.float_decimals, 0, 4));
            SetWindowTextW(ns.edit, tt::core::formatString(fmt, clamped).c_str());
          }
          else
          {
            int const min_i = static_cast<int>(std::lround(ns.min_val));
            int const max_i = static_cast<int>(std::lround(ns.max_val));
            int const clamped = std::clamp(_wtoi(raw.c_str()), min_i, max_i);
            SetWindowTextW(ns.edit, std::to_wstring(clamped).c_str());
          }
        }
        collectDraftFromControls(*st);
        commitChangedDraft(*st);
        st->accepted = true;
        auto const applyThemeNow = [&](int theme_mode) {
          bool const new_dark = tt::win::resolveDarkMode(theme_mode);
          tt::win::applyAppTheme(theme_mode);
          if (new_dark != st->is_dark)
          {
            st->is_dark = new_dark;
            tt::win::applyWindowDarkTitleBar(hwnd, new_dark);
            EnumChildWindows(
                hwnd,
                [](HWND child, LPARAM lp) -> BOOL {
                  tt::win::applyControlDarkTheme(child, lp != 0);
                  return TRUE;
                },
                new_dark ? 1 : 0);
            RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_FRAME | RDW_UPDATENOW);
          }
        };
        applyThemeNow(st->params.config ? st->params.config->ui_theme : st->draft.ui_theme);
        if (st->params.on_save)
          st->params.on_save();
        return 0;
      }
      if (LOWORD(wparam) == IDCANCEL)
      {
        st->done = true;
        DestroyWindow(hwnd);
        return 0;
      }
      break;
    case WM_SETTINGCHANGE:
      if (st && tt::win::isImmersiveColorSetChange(lparam))
      {
        int const theme_mode = st->params.config ? st->params.config->ui_theme : st->draft.ui_theme;
        tt::win::applyAppTheme(theme_mode);
        bool const new_dark = tt::win::resolveDarkMode(theme_mode);
        if (new_dark != st->is_dark)
        {
          st->is_dark = new_dark;
          tt::win::applyWindowDarkTitleBar(hwnd, new_dark);
          EnumChildWindows(
              hwnd,
              [](HWND child, LPARAM lp) -> BOOL {
                tt::win::applyControlDarkTheme(child, lp != 0);
                return TRUE;
              },
              new_dark ? 1 : 0);
          RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_FRAME | RDW_UPDATENOW);
        }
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

HWND active_options_dlg = nullptr;

} // namespace detail

void notifyOptionsDialogSkinChanged()
{
  HWND const dlg = detail::active_options_dlg;
  if (!dlg || !IsWindow(dlg))
    return;
  auto* st = reinterpret_cast<detail::OptDialogState*>(GetWindowLongPtrW(dlg, GWLP_USERDATA));
  if (!st)
    return;

  if (st->params.config)
  {
    st->draft.skin_path = st->params.config->skin_path;
    st->draft.playlist_font_family = st->params.config->playlist_font_family;
    st->draft.playlist_font_size = st->params.config->playlist_font_size;
    st->draft.lyric_font_family = st->params.config->lyric_font_family;
    st->draft.lyric_font_size = st->params.config->lyric_font_size;
    st->base_config.skin_path = st->draft.skin_path;
    st->base_config.playlist_font_family = st->draft.playlist_font_family;
    st->base_config.playlist_font_size = st->draft.playlist_font_size;
    st->base_config.lyric_font_family = st->draft.lyric_font_family;
    st->base_config.lyric_font_size = st->draft.lyric_font_size;
  }
  if (st->params.playlist_colors)
  {
    st->draft_pl_colors = *st->params.playlist_colors;
    st->base_pl_colors = st->draft_pl_colors;
  }
  if (st->params.visual_colors)
  {
    st->draft_vis_colors = *st->params.visual_colors;
    st->base_vis_colors = st->draft_vis_colors;
  }
  if (st->params.lyric_colors)
  {
    st->draft_lrc_colors = *st->params.lyric_colors;
    st->base_lrc_colors = st->draft_lrc_colors;
  }

  for (auto& cb : st->color_btns)
  {
    bool updated = true;
    if (cb.id == detail::kIdColorBtnBase + 0)
      cb.color = st->draft_lrc_colors.text;
    else if (cb.id == detail::kIdColorBtnBase + 1)
      cb.color = st->draft_lrc_colors.hilight;
    else if (cb.id == detail::kIdColorBtnBase + 2)
      cb.color = st->draft_lrc_colors.bkgnd;
    else if (cb.id == detail::kIdPlColorText)
      cb.color = st->draft_pl_colors.text;
    else if (cb.id == detail::kIdPlColorHilight)
      cb.color = st->draft_pl_colors.hilight;
    else if (cb.id == detail::kIdPlColorDuration)
      cb.color = st->draft_pl_colors.duration ? st->draft_pl_colors.duration : st->draft_pl_colors.text;
    else if (cb.id == detail::kIdPlColorSelect)
      cb.color = st->draft_pl_colors.select_bg;
    else if (cb.id == detail::kIdPlColorBg)
      cb.color = st->draft_pl_colors.bkgnd;
    else if (cb.id == detail::kIdPlColorBg2)
      cb.color = st->draft_pl_colors.bkgnd2;
    else if (cb.id == detail::kIdVisColorPeak)
      cb.color = st->draft_vis_colors.spectrum_peak;
    else if (cb.id == detail::kIdVisColorTop)
      cb.color = st->draft_vis_colors.spectrum_top;
    else if (cb.id == detail::kIdVisColorMid)
      cb.color = st->draft_vis_colors.spectrum_mid;
    else if (cb.id == detail::kIdVisColorBtm)
      cb.color = st->draft_vis_colors.spectrum_btm;
    else if (cb.id == detail::kIdVisColorWave)
      cb.color = st->draft_vis_colors.blur_scope;
    else if (cb.id == detail::kIdVisColorText)
      cb.color = st->draft_vis_colors.text;
    else
      updated = false;
    if (updated)
    {
      if (HWND btn = GetDlgItem(dlg, static_cast<int>(cb.id)))
        InvalidateRect(btn, nullptr, FALSE);
    }
  }

  st->syncing_skin_ui = true;
  if (st->ed_pl_font)
    SetWindowTextW(st->ed_pl_font, st->draft.playlist_font_family.c_str());
  if (st->ed_pl_font_size)
    SetWindowTextW(st->ed_pl_font_size, std::to_wstring(st->draft.playlist_font_size).c_str());
  if (st->ed_win_lrc_font)
    SetWindowTextW(st->ed_win_lrc_font, st->draft.lyric_font_family.c_str());
  if (st->ed_win_lrc_size)
    SetWindowTextW(st->ed_win_lrc_size, std::to_wstring(st->draft.lyric_font_size).c_str());
  if (st->combo_vis_fade)
    SendMessageW(st->combo_vis_fade, CB_SETCURSEL, static_cast<size_t>(st->draft_vis_colors.scope_fade), 0);
  if (st->list_skins)
  {
    int active_idx = 0;
    for (size_t i = 0; i < st->skin_paths.size(); ++i)
    {
      if (_wcsicmp(st->skin_paths[i].c_str(), st->draft.skin_path.c_str()) == 0)
      {
        active_idx = static_cast<int>(i);
        break;
      }
    }
    int const cur_sel = static_cast<int>(SendMessageW(st->list_skins, LB_GETCURSEL, 0, 0));
    if (cur_sel != active_idx)
    {
      SendMessageW(st->list_skins, LB_SETCURSEL, active_idx, 0);
      detail::updateSkinSelectionPreview(*st);
    }
  }
  st->syncing_skin_ui = false;
}

bool showOptionsDialog(OptionsDialogParams const& params)
{
  if (!params.config)
    return false;

  if (detail::active_options_dlg && IsWindow(detail::active_options_dlg))
  {
    SetForegroundWindow(detail::active_options_dlg);
    return false;
  }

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

  int const sys_dpi = params.owner ? tt::win::windowDpi(params.owner) : 96;
  int const dpi = sys_dpi;
  auto px = [dpi](int d) { return MulDiv(d, dpi, 96); };
  // Client area: 280x215 DLU -> 1.65x (462x355 px content) + 120px left nav + padding = 592x430 client
  DWORD const dlg_style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
  DWORD const dlg_ex_style = WS_EX_DLGMODALFRAME;
  RECT wr{0, 0, px(592), px(430)};
  AdjustWindowRectExForDpi(&wr, dlg_style, FALSE, dlg_ex_style, static_cast<UINT>(sys_dpi));
  int const w = static_cast<int>(wr.right - wr.left);
  int const h = static_cast<int>(wr.bottom - wr.top);
  static bool has_last_pos = false;
  static POINT last_pos{};
  HMONITOR mon = has_last_pos
      ? MonitorFromPoint(last_pos, MONITOR_DEFAULTTONEAREST)
      : (params.owner ? MonitorFromWindow(params.owner, MONITOR_DEFAULTTONEAREST)
                      : MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY));
  MONITORINFO mi{};
  mi.cbSize = sizeof(mi);
  int x = CW_USEDEFAULT;
  int y = CW_USEDEFAULT;
  if (GetMonitorInfoW(mon, &mi))
  {
    if (has_last_pos)
    {
      x = static_cast<int>(last_pos.x);
      y = static_cast<int>(last_pos.y);
    }
    else
    {
      x = static_cast<int>(mi.rcWork.left + (mi.rcWork.right - mi.rcWork.left - w) / 2);
      y = static_cast<int>(mi.rcWork.top + (mi.rcWork.bottom - mi.rcWork.top - h) / 2);
    }
    x = std::clamp(x, static_cast<int>(mi.rcWork.left), static_cast<int>(std::max<LONG>(mi.rcWork.left, mi.rcWork.right - w)));
    y = std::clamp(y, static_cast<int>(mi.rcWork.top), static_cast<int>(std::max<LONG>(mi.rcWork.top, mi.rcWork.bottom - h)));
  }

  HWND dlg = CreateWindowExW(
      dlg_ex_style, L"TTPlayerOptionsSheet", L"千千静听 - 选项",
      dlg_style, x, y, w, h, params.owner, nullptr, params.instance, nullptr);
  if (!dlg)
    return false;

  detail::OptDialogState st;
  st.params = params;
  st.draft = *params.config;
  if (params.playlist_colors)
    st.draft_pl_colors = *params.playlist_colors;
  if (params.visual_colors)
    st.draft_vis_colors = *params.visual_colors;
  if (params.lyric_colors)
    st.draft_lrc_colors = *params.lyric_colors;
  st.dlg = dlg;
  st.dpi = dpi;
  st.is_dark = tt::win::resolveDarkMode(st.draft.ui_theme);
  st.dark_bg_brush = CreateSolidBrush(RGB(32, 32, 32));
  st.dark_edit_brush = CreateSolidBrush(RGB(45, 45, 45));
  tt::win::applyAppTheme(st.draft.ui_theme);
  tt::win::applyWindowDarkTitleBar(dlg, st.is_dark);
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
    DWORD const vcenter = (h0 <= 15 && (extra & SS_CENTERIMAGE) == 0) ? SS_CENTERIMAGE : 0;
    return addP(p, CreateWindowExW(0, L"STATIC", txt, WS_CHILD | vcenter | extra, ox(x0), oy(y0), ow(w0), oh(h0), dlg, nullptr, params.instance, nullptr));
  };
  auto mkChk = [&](int p, int x0, int y0, int w0, int h0, wchar_t const* txt, bool val, UINT_PTR id = 0) {
    HWND hw = addP(p, CreateWindowExW(0, L"BUTTON", txt, WS_CHILD | WS_TABSTOP | BS_AUTOCHECKBOX, ox(x0), oy(y0), ow(w0), oh(h0), dlg, reinterpret_cast<HMENU>(id), params.instance, nullptr));
    SendMessageW(hw, BM_SETCHECK, val ? BST_CHECKED : BST_UNCHECKED, 0);
    return hw;
  };
  auto mkEd = [&](int p, int x0, int y0, int w0, int h0, std::wstring const& val, DWORD extra = 0) {
    return addP(p, CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", val.c_str(), WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL | extra, ox(x0), oy(y0), ow(w0), oh(h0), dlg, nullptr, params.instance, nullptr));
  };
  auto mkSpinEd = [&](int p, int x0, int y0, int w0, int h0, std::wstring const& val, double min_v, double max_v, double step, bool is_float = false, DWORD extra = ES_NUMBER, int float_decimals = 1) {
    int const spin_w = 11;
    int const ed_w = std::max(16, w0 - spin_w);
    HWND ed = mkEd(p, x0, y0, ed_w, h0, val, extra);
    HWND sp = addP(p, CreateWindowExW(0, UPDOWN_CLASSW, L"", WS_CHILD | UDS_ARROWKEYS, ox(x0 + ed_w), oy(y0), ow(spin_w), oh(h0), dlg, nullptr, params.instance, nullptr));
    SendMessageW(sp, UDM_SETRANGE32, static_cast<WPARAM>(-100000), 100000);
    SendMessageW(sp, UDM_SETPOS32, 0, 0);
    st.num_spins.push_back({ed, sp, min_v, max_v, step, is_float, float_decimals});
    return ed;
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
  mkLbl(0, 53, 32, 24, 12, L"作者");
  mkLbl(0, 78, 32, 64, 12, L"nanling / Gemini");
  mkLbl(0, 146, 32, 38, 12, L"版权所有");
  mkLbl(0, 186, 32, 54, 12, L"2003-2011");
  mkLbl(0, 53, 45, 24, 12, L"版本");
  mkLbl(0, 78, 45, 64, 12, L"Rebuild (x64)");
  mkLbl(0, 146, 45, 38, 12, L"构建日期");
  std::wstring build_date = tt::core::utf8ToWide(__DATE__);
  {
    constexpr std::array<char const*, 12> kMonths = {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun",
        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec",
    };
    char const* raw = __DATE__;
    if (std::strlen(raw) >= 11)
    {
      int month = 0;
      for (int i = 0; i < 12; ++i)
      {
        if (std::strncmp(raw, kMonths[static_cast<size_t>(i)], 3) == 0)
        {
          month = i + 1;
          break;
        }
      }
      int const day = std::atoi(raw + 4);
      int const year = std::atoi(raw + 7);
      if (month >= 1 && month <= 12 && day >= 1 && day <= 31 && year > 0)
        build_date = tt::core::formatString(L"%04d-%02d-%02d", year, month, day);
    }
  }
  mkLbl(0, 186, 45, 68, 12, build_date.c_str());
  mkGrp(0, 7, 58, 266, 150, L"简介");
  std::wstring const about_text =
      L"　　纯离线高分屏音乐播放器（Windows 10 1703+ x64），基于 Direct3D 11 / Direct2D 1.3 / DirectWrite 3 与 BASS / BASS_FX / BASSWASAPI / TagLib 构建。\r\n\r\n"
      L"　　一个集播放、音效、转换、歌词等多种功能于一身的专业音频播放软件。\r\n\r\n"
      L"　　拥有自主研发的全新音频引擎，支持DirectSound、内核音频流(Kernel Streaming)和ASIO音频流输出、AddIn插件扩展技术，具有资源占用低、运行效率高、扩展能力强等优点。\r\n\r\n"
      L"　　支持MP3/mp3PRO、AAC/AAC+、M4A/MP4、WMA、APE、MPC、OGG、WAVE、CD、FLAC、RM、TTA、AIFF、AU等音频格式以及多种MOD和MIDI音乐，支持CUE音轨索引文件，支持所有格式到WAVE、MP3、APE、WMA等格式的转换，通过基于COM接口的AddIn插件可以支持更多格式的播放和转换。\r\n\r\n"
      L"　　支持采样频率转换(SSRC)和多种比特输出方式，支持回放增益，支持10波段均衡器、多级杜比环绕、淡入淡出音效，兼容并可同时激活多个Winamp2的音效插件。\r\n\r\n"
      L"　　支持ID3v1/v2、WMA、RM、APE和Vorbis标签，支持批量修改标签和以标签重命名文件。\r\n\r\n"
      L"　　支持同步歌词滚动显示和拖动定位播放，并且支持在线歌词搜索和歌词编辑功能。\r\n\r\n"
      L"　　支持多播放列表和音频文件搜索，支持多种视觉效果，采用XML格式的ZIP压缩的皮肤，同时具有磁性窗口、半透明/淡入淡出窗口、窗口阴影、任务栏图标、自定义快捷键、信息滚动、菜单功能提示等功能。\r\n\r\n"
      L"　　真正免费且无需注册，也不存在任何功能或时间限制。";
  addP(0, CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", about_text.c_str(), WS_CHILD | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL, ox(13), oy(69), ow(254), oh(132), dlg, nullptr, params.instance, nullptr));

  // ==================== Page 1: 常规 (DLG 250) ====================
  mkGrp(1, 7, 7, 266, 134, L"选项");
  mkLbl(1, 13, 19, 36, 13, L"界面主题", SS_CENTERIMAGE);
  st.combo_ui_theme = addP(1, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(50), oy(19), ow(40), oh(72), dlg, nullptr, params.instance, nullptr));
  {
    int tsel = 0;
    for (size_t i = 0; i < detail::kThemeOptions.size(); ++i)
    {
      SendMessageW(st.combo_ui_theme, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(detail::kThemeOptions[i].label));
      if (detail::kThemeOptions[i].value == st.draft.ui_theme)
        tsel = static_cast<int>(i);
    }
    SendMessageW(st.combo_ui_theme, CB_SETCURSEL, tsel, 0);
  }
  st.chk_start_min = mkChk(1, 13, 37, 114, 11, L"启动播放器后最小化", st.draft.start_minimized);
  st.chk_min_tray = mkChk(1, 132, 37, 118, 11, L"在系统栏显示程序图标", st.draft.minimize_to_tray);
  st.chk_hotkey_tips = mkChk(1, 13, 51, 114, 11, L"在工具提示中显示快捷键", st.draft.show_hotkey_in_tips);
  st.chk_menu_tips = mkChk(1, 13, 65, 140, 11, L"在菜单上显示命令提示", st.draft.menu_tips);
  st.chk_scroll_taskbar = mkChk(1, 13, 79, 114, 11, L"在任务栏滚动歌曲标题", st.draft.scroll_taskbar_title);
  st.chk_close_tray = mkChk(1, 132, 79, 118, 11, L"关闭时最小化到托盘", st.draft.close_to_tray);
  st.chk_snap = mkChk(1, 13, 93, 90, 12, L"当窗口靠近时自动粘合", st.draft.snap_windows);
  st.ed_snap_px = mkSpinEd(1, 106, 93, 34, 12, std::to_wstring(st.draft.snap_px), 0, 50, 1);
  mkLbl(1, 146, 93, 22, 12, L"像素");
  st.chk_title_slide = mkChk(1, 13, 107, 148, 12, L"标题栏自动切换歌曲信息，滚动延时间隔", st.draft.title_slide_enabled);
  st.ed_scroll_sec = mkSpinEd(1, 166, 107, 24, 12, std::to_wstring(st.draft.title_slide_sec), 1, 60, 1);
  mkLbl(1, 200, 107, 16, 12, L"秒");
  mkLbl(1, 13, 123, 36, 13, L"界面字体", SS_CENTERIMAGE);
  addP(1, CreateWindowExW(0, L"BUTTON", L"选择...", WS_CHILD | WS_TABSTOP | BS_PUSHBUTTON, ox(50), oy(122), ow(42), oh(14), dlg, reinterpret_cast<HMENU>(detail::kIdBtnUiFont), params.instance, nullptr));
  mkLbl(1, 132, 123, 68, 13, L"皮肤界面缩放", SS_CENTERIMAGE);
  st.combo_ui_scale = addP(1, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(182), oy(123), ow(56), oh(120), dlg, nullptr, params.instance, nullptr));
  {
    int ssel = 0;
    for (size_t i = 0; i < detail::kUiScaleOptions.size(); ++i)
    {
      SendMessageW(st.combo_ui_scale, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(detail::kUiScaleOptions[i].label));
      if (detail::kUiScaleOptions[i].value == st.draft.ui_scale_percent)
        ssel = static_cast<int>(i);
    }
    SendMessageW(st.combo_ui_scale, CB_SETCURSEL, ssel, 0);
  }

  mkGrp(1, 7, 148, 266, 52, L"命令行方式(从外部开启或增加文件)");
  st.chk_cmd_clear = mkChk(1, 13, 162, 190, 11, L"从命令行方式打开文件时先清除当前播放列表", st.draft.cmdline_clear_playlist);
  st.chk_cmd_target = mkChk(1, 13, 177, 142, 12, L"从命令行方式操作时总是针对这个列表", !st.draft.cmdline_target_list.empty());
  st.ed_cmd_target = mkEd(1, 160, 177, 104, 12, st.draft.cmdline_target_list.empty() ? L"默认" : st.draft.cmdline_target_list);

  // ==================== Page 2: 播放 (DLG 251) ====================
  mkGrp(2, 7, 7, 266, 60, L"播放");
  st.chk_auto_play = mkChk(2, 13, 18, 96, 11, L"程序启动时自动播放", st.draft.auto_play_on_start);
  st.chk_resume_play = mkChk(2, 146, 18, 110, 11, L"继续上一次的播放进度", st.draft.resume_playback);
  mkLbl(2, 13, 32, 86, 13, L"连续播放文件时间间隔");
  st.ed_track_interval = mkSpinEd(2, 96, 32, 24, 13, std::to_wstring(st.draft.track_interval_sec), 0, 60, 1);
  mkLbl(2, 126, 32, 10, 13, L"秒");
  st.chk_stop_on_error = mkChk(2, 146, 32, 114, 13, L"出现错误时不再继续播放", st.draft.stop_on_error);
  mkLbl(2, 13, 47, 50, 13, L"播放优先级");
  st.combo_priority = addP(2, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(56), oy(47), ow(48), oh(96), dlg, nullptr, params.instance, nullptr));
  for (wchar_t const* pr : {L"空闲", L"低于普通", L"普通", L"高于普通", L"最高", L"实时"})
    SendMessageW(st.combo_priority, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(pr));
  SendMessageW(st.combo_priority, CB_SETCURSEL, std::clamp(st.draft.thread_priority, 0, 5), 0);
  mkLbl(2, 146, 47, 68, 13, L"播放速度 (0.25-4.00)");
  st.ed_speed = mkSpinEd(2, 218, 47, 36, 13, tt::core::formatString(L"%.2f", st.draft.playback_speed), 0.25, 4.0, 0.05, true, 0, 2);

  mkGrp(2, 7, 74, 266, 78, L"回放增益");
  st.chk_rg_enable = mkChk(2, 13, 86, 240, 11, L"启用回放增益(使用增益信息将不同文件的音量调节到相同水平)", st.draft.replay_gain_mode > 0);
  mkLbl(2, 13, 100, 44, 13, L"增益模式");
  st.combo_rg_mode = addP(2, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(48), oy(100), ow(68), oh(60), dlg, nullptr, params.instance, nullptr));
  SendMessageW(st.combo_rg_mode, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"按音轨增益"));
  SendMessageW(st.combo_rg_mode, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"按专辑增益"));
  SendMessageW(st.combo_rg_mode, CB_SETCURSEL, st.draft.replay_gain_mode == 2 ? 1 : 0, 0);
  mkLbl(2, 146, 100, 52, 13, L"前置增益(dB)");
  st.ed_rg_preamp = mkSpinEd(2, 196, 100, 48, 13, tt::core::formatString(L"%.1f", st.draft.replay_gain_preamp_db), -96.0, 96.0, 3.0, true, 0);
  mkLbl(2, 13, 119, 254, 26, L"「回放增益」是通过读取音频文件内嵌增益标签并结合前置增益调节音量，以减少不同音频文件之间的音量差异");

  // ==================== Page 3: 快捷键 (DLG 252) ====================
  if (st.draft.hotkeys.empty())
    st.draft.hotkeys = defaultHotKeyBindings();
  st.lv_hotkeys = addP(3, CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"", WS_CHILD | WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS, ox(7), oy(7), ow(266), oh(166), dlg, nullptr, params.instance, nullptr));
  ListView_SetExtendedListViewStyle(st.lv_hotkeys, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
  {
    LVCOLUMNW col{};
    col.mask = LVCF_TEXT | LVCF_WIDTH;
    col.cx = ow(104); col.pszText = const_cast<LPWSTR>(L"功能"); ListView_InsertColumn(st.lv_hotkeys, 0, &col);
    col.cx = ow(76); col.pszText = const_cast<LPWSTR>(L"快捷键"); ListView_InsertColumn(st.lv_hotkeys, 1, &col);
    col.cx = ow(76); col.pszText = const_cast<LPWSTR>(L"全局键"); ListView_InsertColumn(st.lv_hotkeys, 2, &col);
    for (size_t i = 0; i < st.draft.hotkeys.size(); ++i)
    {
      auto const& b = st.draft.hotkeys[i];
      std::wstring fn = hotKeyCommandLabel(b.command);
      std::wstring loc_s = formatHotKeyChord(b.local);
      std::wstring glb_s = formatHotKeyChord(b.global);
      LVITEMW it{};
      it.mask = LVIF_TEXT;
      it.iItem = static_cast<int>(i);
      it.pszText = fn.data();
      ListView_InsertItem(st.lv_hotkeys, &it);
      ListView_SetItemText(st.lv_hotkeys, static_cast<int>(i), 1, loc_s.data());
      ListView_SetItemText(st.lv_hotkeys, static_cast<int>(i), 2, glb_s.data());
    }
  }
  mkLbl(3, 7, 179, 29, 14, L"快捷键");
  st.hk_local = addP(3, CreateWindowExW(0, HOTKEY_CLASSW, L"", WS_CHILD | WS_TABSTOP, ox(36), oy(178), ow(82), oh(14), dlg, nullptr, params.instance, nullptr));
  mkLbl(3, 122, 179, 29, 14, L"全局键");
  st.hk_global = addP(3, CreateWindowExW(0, HOTKEY_CLASSW, L"", WS_CHILD | WS_TABSTOP, ox(152), oy(178), ow(82), oh(14), dlg, nullptr, params.instance, nullptr));
  st.btn_hk_set = mkBtn(3, 238, 178, 35, 14, L"设置", detail::kIdHkSet);
  st.chk_hotkeys = mkChk(3, 7, 198, 175, 11, L"启用全局快捷键(播放器后台时也能响应)", st.draft.global_hotkeys_enabled);
  st.btn_hk_reset = mkBtn(3, 223, 196, 50, 14, L"恢复默认", detail::kIdHkReset);
  attachHotKeyControlEnhancement(st.hk_local);
  attachHotKeyControlEnhancement(st.hk_global);
  if (!st.draft.hotkeys.empty())
  {
    st.hk_selected_row = 0;
    ListView_SetItemState(st.lv_hotkeys, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    SendMessageW(st.hk_local, HKM_SETHOTKEY, MAKEWORD(st.draft.hotkeys[0].local.vk, st.draft.hotkeys[0].local.modifiers), 0);
    SendMessageW(st.hk_global, HKM_SETHOTKEY, MAKEWORD(st.draft.hotkeys[0].global.vk, st.draft.hotkeys[0].global.modifiers), 0);
  }

  // ==================== Page 4: 视觉效果 (DLG 253) ====================
  auto addVisSub = [&](int s, HWND h) -> HWND {
    if (h) st.vis_sub_ctrls[s].push_back(h);
    return h;
  };
  auto mkVisSubLbl = [&](int s, int x0, int y0, int w0, int h0, wchar_t const* txt) {
    return addVisSub(s, CreateWindowExW(0, L"STATIC", txt, WS_CHILD | SS_CENTERIMAGE, ox(x0), oy(y0), ow(w0), oh(h0), dlg, nullptr, params.instance, nullptr));
  };
  auto mkVisSubChk = [&](int s, int x0, int y0, int w0, int h0, wchar_t const* txt, bool val, UINT_PTR cid = 0) {
    HWND c = addVisSub(s, CreateWindowExW(0, L"BUTTON", txt, WS_CHILD | WS_TABSTOP | BS_AUTOCHECKBOX, ox(x0), oy(y0), ow(w0), oh(h0), dlg, reinterpret_cast<HMENU>(cid), params.instance, nullptr));
    if (val) SendMessageW(c, BM_SETCHECK, BST_CHECKED, 0);
    return c;
  };
  auto mkVisColorBtn = [&](int page_or_sub, bool is_sub, UINT_PTR cid, int x0, int y0, int w0, int h0, wchar_t const* txt, std::uint32_t col) {
    HWND b = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_TABSTOP | BS_OWNERDRAW, ox(x0), oy(y0), ow(w0), oh(h0), dlg, reinterpret_cast<HMENU>(cid), params.instance, nullptr);
    if (is_sub)
      addVisSub(page_or_sub, b);
    else
      addP(page_or_sub, b);
    st.color_btns.push_back({cid, col, txt});
  };

  mkGrp(4, 7, 7, 266, 78, L"选项");
  mkLbl(4, 13, 20, 53, 13, L"视觉效果类型");
  st.combo_vis_type = addP(4, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(68), oy(20), ow(48), oh(96), dlg, nullptr, params.instance, nullptr));
  for (wchar_t const* vt : tt::visual::kVisualModeLabels)
    SendMessageW(st.combo_vis_type, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(vt));
  SendMessageW(st.combo_vis_type, CB_SETCURSEL, static_cast<size_t>(std::clamp(static_cast<int>(st.draft.visual_mode), 0, static_cast<int>(tt::visual::kVisualModeLabels.size()) - 1)), 0);

  mkLbl(4, 13, 37, 53, 13, L"分析显示速度");
  st.slider_vis_fps = addP(4, CreateWindowExW(0, TRACKBAR_CLASSW, L"", WS_CHILD | WS_TABSTOP | TBS_HORZ | TBS_NOTICKS, ox(67), oy(37), ow(98), oh(13), dlg, reinterpret_cast<HMENU>(detail::kIdVisSpeedSlider), params.instance, nullptr));
  SendMessageW(st.slider_vis_fps, TBM_SETRANGE, TRUE, MAKELPARAM(10, 60));
  SendMessageW(st.slider_vis_fps, TBM_SETPOS, TRUE, std::clamp(st.draft.visual_fps, 10, 60));
  std::wstring fps_txt = std::to_wstring(std::clamp(st.draft.visual_fps, 10, 60)) + L" 帧/秒";
  st.lbl_vis_fps = mkLbl(4, 168, 37, 48, 13, fps_txt.c_str());
  mkLbl(4, 70, 51, 14, 9, L"10");
  mkLbl(4, 152, 51, 18, 9, L"60");

  mkLbl(4, 13, 65, 53, 13, L"最大渲染尺寸");
  st.ed_fs_render_scale = mkSpinEd(4, 68, 65, 34, 13, std::to_wstring(st.draft.fs_render_scale_percent), 20, 100, 5);
  mkLbl(4, 105, 65, 14, 13, L"%");

  st.vis_sub_tab = addP(4, CreateWindowExW(0, WC_TABCONTROLW, L"", WS_CHILD | WS_TABSTOP, ox(7), oy(92), ow(266), oh(66), dlg, reinterpret_cast<HMENU>(detail::kIdVisSubTab), params.instance, nullptr));
  {
    TCITEMW tie{};
    tie.mask = TCIF_TEXT;
    tie.pszText = const_cast<LPWSTR>(L"梦幻星空");
    TabCtrl_InsertItem(st.vis_sub_tab, 0, &tie);
    tie.pszText = const_cast<LPWSTR>(L"频谱分析");
    TabCtrl_InsertItem(st.vis_sub_tab, 1, &tie);
    tie.pszText = const_cast<LPWSTR>(L"示波显示");
    TabCtrl_InsertItem(st.vis_sub_tab, 2, &tie);
  }

  auto const& vc = st.draft_vis_colors;
  // Sub-tab 0: 梦幻星空
  mkVisSubLbl(0, 14, 116, 52, 13, L"逻辑像素数量");
  st.combo_vis_dream_pixels = addVisSub(0, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(68), oy(116), ow(64), oh(120), dlg, nullptr, params.instance, nullptr));
  size_t dream_sel = 0;
  for (size_t i = 0; i < tt::visual::DreamLogicalPresetLen; ++i)
  {
    auto const& opt = tt::visual::kDreamLogicalPixelOptions[i];
    SendMessageW(st.combo_vis_dream_pixels, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(opt.label));
    if (opt.preset == st.draft.dream_logical_preset)
      dream_sel = i;
  }
  SendMessageW(st.combo_vis_dream_pixels, CB_SETCURSEL, dream_sel, 0);
  mkVisSubLbl(0, 14, 134, 240, 13, L"渲染逻辑尺寸将根据窗口大小等比缩放到接近的像素数量");

  // Sub-tab 1: 频谱分析
  mkVisSubLbl(1, 14, 116, 38, 13, L"配色方案");
  mkVisColorBtn(1, true, detail::kIdVisColorPeak, 54, 116, 50, 14, L"高峰", vc.spectrum_peak);
  mkVisColorBtn(1, true, detail::kIdVisColorTop, 107, 116, 50, 14, L"顶端", vc.spectrum_top);
  mkVisColorBtn(1, true, detail::kIdVisColorMid, 160, 116, 50, 14, L"中端", vc.spectrum_mid);
  mkVisColorBtn(1, true, detail::kIdVisColorBtm, 213, 116, 50, 14, L"底端", vc.spectrum_btm);
  mkVisSubLbl(1, 14, 138, 38, 13, L"频谱柱数");
  st.combo_vis_bars = addVisSub(1, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(54), oy(138), ow(40), oh(96), dlg, nullptr, params.instance, nullptr));
  size_t vis_sel = 1;
  for (size_t i = 0; i < detail::kVisBarOptions.size(); ++i)
  {
    std::wstring bs = std::to_wstring(detail::kVisBarOptions[i]);
    SendMessageW(st.combo_vis_bars, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(bs.c_str()));
    if (detail::kVisBarOptions[i] == st.draft.spectrum_bars)
      vis_sel = i;
  }
  SendMessageW(st.combo_vis_bars, CB_SETCURSEL, vis_sel, 0);
  st.chk_vis_peak = mkVisSubChk(1, 100, 138, 100, 11, L"峰值保持", st.draft.spectrum_peak_hold);

  // Sub-tab 2: 示波显示
  mkVisSubLbl(2, 14, 116, 38, 13, L"配色方案");
  mkVisColorBtn(2, true, detail::kIdVisColorWave, 54, 116, 48, 14, L"波形", vc.blur_scope);
  mkVisSubLbl(2, 114, 116, 38, 13, L"线条粗细");
  st.ed_vis_scope_width = mkSpinEd(4, 154, 116, 40, 13, tt::core::formatString(L"%.1f", st.draft.scope_line_width), 0.5, 16.0, 0.5, true);
  for (int k = 0; k < 2 && !st.page_ctrls[4].empty(); ++k)
  {
    addVisSub(2, st.page_ctrls[4].back());
    st.page_ctrls[4].pop_back();
  }
  mkVisSubLbl(2, 14, 138, 38, 13, L"消逝速度");
  st.combo_vis_fade = addVisSub(2, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(54), oy(138), ow(48), oh(64), dlg, nullptr, params.instance, nullptr));
  for (wchar_t const* lbl : tt::skin::kScopeFadeLabels)
    SendMessageW(st.combo_vis_fade, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(lbl));
  size_t const fade_sel = std::clamp(static_cast<size_t>(vc.scope_fade), size_t{0}, tt::skin::ScopeFadeModeLen - 1);
  SendMessageW(st.combo_vis_fade, CB_SETCURSEL, fade_sel, 0);
  mkVisSubLbl(2, 114, 138, 38, 13, L"采样点数");
  st.combo_vis_scope_samples = addVisSub(2, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(154), oy(138), ow(40), oh(64), dlg, nullptr, params.instance, nullptr));
  size_t scope_sel = 1;
  for (size_t i = 0; i < detail::kVisScopeSampleOptions.size(); ++i)
  {
    std::wstring ss = std::to_wstring(detail::kVisScopeSampleOptions[i]);
    SendMessageW(st.combo_vis_scope_samples, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(ss.c_str()));
    if (detail::kVisScopeSampleOptions[i] == st.draft.scope_samples)
      scope_sel = i;
  }
  SendMessageW(st.combo_vis_scope_samples, CB_SETCURSEL, scope_sel, 0);

  // ==================== Page 5: 播放列表 (DLG 254) ====================
  mkGrp(5, 7, 7, 266, 62, L"选项");
  st.chk_drag_drop = mkChk(5, 13, 18, 132, 11, L"允许在播放列表上进行拖放操作", st.draft.enable_drag_drop);
  st.chk_disable_del = mkChk(5, 152, 18, 114, 11, L"禁用物理删除功能", st.draft.disable_delete_file);
  st.chk_skip_invalid = mkChk(5, 13, 32, 132, 11, L"加载列表时忽略不存在的文件", st.draft.skip_invalid);
  st.chk_item_tips = mkChk(5, 152, 32, 114, 11, L"在每个曲目上提示文件信息", st.draft.item_tips);
  mkLbl(5, 13, 47, 12, 13, L"当");
  st.combo_read_info = addP(5, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(24), oy(47), ow(32), oh(64), dlg, nullptr, params.instance, nullptr));
  size_t read_sel = 0;
  for (size_t idx = 0; idx < detail::kReadInfoOptions.size(); ++idx)
  {
    SendMessageW(st.combo_read_info, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(detail::kReadInfoOptions[idx].label));
    if (detail::kReadInfoOptions[idx].value == st.draft.read_info_mode)
      read_sel = idx;
  }
  SendMessageW(st.combo_read_info, CB_SETCURSEL, read_sel, 0);
  mkLbl(5, 64, 47, 80, 13, L"时读取文件信息");

  mkGrp(5, 7, 74, 266, 46, L"显示");
  mkLbl(5, 13, 85, 22, 13, L"颜色");
  auto mkPlColorBtn = [&](UINT_PTR cid, int x0, int y0, int w0, int h0, wchar_t const* txt, std::uint32_t col) {
    addP(5, CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_TABSTOP | BS_OWNERDRAW, ox(x0), oy(y0), ow(w0), oh(h0), dlg, reinterpret_cast<HMENU>(cid), params.instance, nullptr));
    st.color_btns.push_back({cid, col, txt});
  };
  auto const& skc = st.draft_pl_colors;
  mkPlColorBtn(detail::kIdPlColorText, 36, 85, 36, 14, L"标题", skc.text);
  mkPlColorBtn(detail::kIdPlColorHilight, 73, 85, 36, 14, L"加亮", skc.hilight);
  mkPlColorBtn(detail::kIdPlColorDuration, 110, 85, 46, 14, L"序号/长度", skc.duration ? skc.duration : skc.text);
  mkPlColorBtn(detail::kIdPlColorSelect, 157, 85, 36, 14, L"选择", skc.select_bg);
  mkPlColorBtn(detail::kIdPlColorBg, 194, 85, 36, 14, L"背景", skc.bkgnd);
  mkPlColorBtn(detail::kIdPlColorBg2, 231, 85, 36, 14, L"背景2", skc.bkgnd2);
  mkLbl(5, 13, 102, 22, 13, L"字体");
  st.ed_pl_font = mkEd(5, 36, 102, 158, 13, st.draft.playlist_font_family);
  mkLbl(5, 198, 102, 22, 13, L"字号");
  st.ed_pl_font_size = mkSpinEd(5, 222, 102, 40, 13, std::to_wstring(st.draft.playlist_font_size), 8, 36, 1);

  mkGrp(5, 7, 125, 266, 75, L"标题格式");
  st.chk_show_num = mkChk(5, 13, 136, 110, 11, L"在歌曲标题前显示序号", st.draft.title_number);
  st.chk_tag_format = addP(5, CreateWindowExW(0, L"BUTTON", L"有标签时的格式", WS_CHILD | WS_TABSTOP | BS_AUTOCHECKBOX, ox(13), oy(149), ow(70), oh(13), dlg, reinterpret_cast<HMENU>(detail::kIdChkTagFormat), params.instance, nullptr));
  SendMessageW(st.chk_tag_format, BM_SETCHECK, st.draft.tag_format ? BST_CHECKED : BST_UNCHECKED, 0);
  st.ed_tag_format = mkEd(5, 82, 148, 70, 13, st.draft.tag_title_format);
  EnableWindow(st.ed_tag_format, st.draft.tag_format ? TRUE : FALSE);
  mkLbl(5, 163, 149, 38, 13, L"默认格式");
  st.ed_default_format = mkEd(5, 198, 149, 69, 13, st.draft.default_title_format);
  mkLbl(5, 14, 166, 254, 30, L"%F:文件名   %E:扩展名    %P:上级路径  %C:编码      %B:码率\r\n%A:艺术家   %T:标题      %L:专辑      %G:流派      %I:音轨号\r\n%Y:年代     %D:备注      %R:星级      %(字段名):其他标签字段");

  // ==================== Page 6: 歌词秀 (1:1 Classic/Sonic layout) ====================
  st.lrc_sub_tab = addP(6, CreateWindowExW(0, WC_TABCONTROLW, L"", WS_CHILD | WS_TABSTOP, ox(7), oy(4), ow(266), oh(122), dlg, reinterpret_cast<HMENU>(detail::kIdLyricSubTab), params.instance, nullptr));
  {
    TCITEMW tie{};
    tie.mask = TCIF_TEXT;
    tie.pszText = const_cast<LPWSTR>(L"窗口模式"); TabCtrl_InsertItem(st.lrc_sub_tab, 0, &tie);
    tie.pszText = const_cast<LPWSTR>(L"桌面模式"); TabCtrl_InsertItem(st.lrc_sub_tab, 1, &tie);
    TabCtrl_SetCurSel(st.lrc_sub_tab, st.draft.desklrc_mode ? 1 : 0);
  }
  auto addLrcSub = [&](int s, HWND hw) { st.lrc_sub_ctrls[s].push_back(hw); return hw; };
  auto addLrcLbl = [&](int s, int x0, int y0, int w0, int h0, wchar_t const* txt) {
    return addLrcSub(s, CreateWindowExW(0, L"STATIC", txt, WS_CHILD | SS_CENTERIMAGE, ox(x0), oy(y0), ow(w0), oh(h0), dlg, nullptr, params.instance, nullptr));
  };
  auto addLrcChk = [&](int s, int x0, int y0, int w0, int h0, wchar_t const* txt, bool checked, UINT_PTR id = 0, bool enabled = true) {
    HWND h = addLrcSub(s, CreateWindowExW(0, L"BUTTON", txt, WS_CHILD | WS_TABSTOP | BS_AUTOCHECKBOX, ox(x0), oy(y0), ow(w0), oh(h0), dlg, reinterpret_cast<HMENU>(id), params.instance, nullptr));
    SendMessageW(h, BM_SETCHECK, checked ? BST_CHECKED : BST_UNCHECKED, 0);
    if (!enabled) EnableWindow(h, FALSE);
    return h;
  };
  auto addLrcBtn = [&](int s, int x0, int y0, int w0, int h0, wchar_t const* txt, UINT_PTR id, bool enabled = true) {
    HWND h = addLrcSub(s, CreateWindowExW(0, L"BUTTON", txt, WS_CHILD | WS_TABSTOP | BS_PUSHBUTTON, ox(x0), oy(y0), ow(w0), oh(h0), dlg, reinterpret_cast<HMENU>(id), params.instance, nullptr));
    if (!enabled) EnableWindow(h, FALSE);
    return h;
  };

  // SubTab 0: 窗口模式
  addLrcLbl(0, 16, 22, 42, 13, L"淡入淡出");
  st.combo_lrc_fade = addLrcSub(0, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(52), oy(22), ow(56), oh(68), dlg, nullptr, params.instance, nullptr));
  for (wchar_t const* fm : {L"无", L"1/16 高度", L"1/8 高度", L"1/4 高度"})
    SendMessageW(st.combo_lrc_fade, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(fm));
  SendMessageW(st.combo_lrc_fade, CB_SETCURSEL, std::clamp(st.draft.lyric_fade_mode, 0, 3), 0);

  addLrcLbl(0, 144, 22, 36, 13, L"对齐方式");
  st.combo_lrc_align = addLrcSub(0, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(180), oy(22), ow(44), oh(60), dlg, nullptr, params.instance, nullptr));
  for (wchar_t const* al : {L"左对齐", L"居中", L"右对齐"})
    SendMessageW(st.combo_lrc_align, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(al));
  SendMessageW(st.combo_lrc_align, CB_SETCURSEL, std::clamp(st.draft.lyric_align, 0, 2), 0);

  addLrcLbl(0, 16, 40, 42, 13, L"竖直行距");
  st.ed_lrc_space = addLrcSub(0, CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", std::to_wstring(st.draft.lyric_line_space).c_str(), WS_CHILD | WS_TABSTOP | ES_NUMBER, ox(52), oy(40), ow(20), oh(13), dlg, nullptr, params.instance, nullptr));
  {
    HWND sp = addLrcSub(0, CreateWindowExW(0, UPDOWN_CLASSW, L"", WS_CHILD | UDS_ARROWKEYS, ox(52 + 20), oy(40), ow(10), oh(13), dlg, nullptr, params.instance, nullptr));
    SendMessageW(sp, UDM_SETRANGE32, static_cast<WPARAM>(-100000), 100000);
    SendMessageW(sp, UDM_SETBUDDY, reinterpret_cast<WPARAM>(st.ed_lrc_space), 0);
    st.num_spins.push_back({st.ed_lrc_space, sp, 0.0, 32.0, 1.0, false});
  }
  addLrcLbl(0, 90, 40, 26, 13, L"像素");

  st.chk_lrc_auto_width = addLrcChk(0, 148, 40, 120, 11, L"自动调整窗口以适应歌词宽度", st.draft.lyric_auto_width);
  st.chk_lrc_fade_cur = addLrcChk(0, 16, 56, 118, 11, L"淡入淡出当前行的歌词", st.draft.lyric_fade_current);
  st.chk_lrc_karaoke = addLrcChk(0, 148, 56, 118, 11, L"卡拉OK方式显示当前行歌词", st.draft.lyric_karaoke);
  st.chk_lrc_trans = addLrcChk(0, 16, 70, 118, 11, L"使用背景色来透明", st.draft.lyric_transparent);
  st.chk_lrc_trans_skin = addLrcChk(0, 148, 70, 118, 11, L"连皮肤也作为背景一起透明", st.draft.lyric_trans_skin, 0, st.draft.lyric_transparent);

  addLrcLbl(0, 16, 85, 22, 13, L"颜色");
  {
    UINT_PTR c0 = detail::kIdColorBtnBase + 0;
    UINT_PTR c1 = detail::kIdColorBtnBase + 1;
    UINT_PTR c2 = detail::kIdColorBtnBase + 2;
    next_color_id = std::max(next_color_id, c2 + 1);
    st.color_btns.push_back({c0, st.draft_lrc_colors.text, L"普通"});
    st.color_btns.push_back({c1, st.draft_lrc_colors.hilight, L"加亮"});
    st.color_btns.push_back({c2, st.draft_lrc_colors.bkgnd, L"背景"});
    addLrcSub(0, CreateWindowExW(0, L"BUTTON", L"普通", WS_CHILD | WS_TABSTOP | BS_OWNERDRAW, ox(40), oy(85), ow(38), oh(14), dlg, reinterpret_cast<HMENU>(c0), params.instance, nullptr));
    addLrcSub(0, CreateWindowExW(0, L"BUTTON", L"加亮", WS_CHILD | WS_TABSTOP | BS_OWNERDRAW, ox(82), oy(85), ow(38), oh(14), dlg, reinterpret_cast<HMENU>(c1), params.instance, nullptr));
    addLrcSub(0, CreateWindowExW(0, L"BUTTON", L"背景", WS_CHILD | WS_TABSTOP | BS_OWNERDRAW, ox(124), oy(85), ow(38), oh(14), dlg, reinterpret_cast<HMENU>(c2), params.instance, nullptr));
  }
  addLrcLbl(0, 16, 106, 20, 13, L"字体");
  st.ed_win_lrc_font = addLrcSub(0, CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", st.draft.lyric_font_family.c_str(), WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL, ox(38), oy(106), ow(156), oh(13), dlg, nullptr, params.instance, nullptr));
  addLrcLbl(0, 202, 106, 22, 13, L"字号");
  st.ed_win_lrc_size = addLrcSub(0, CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", std::to_wstring(st.draft.lyric_font_size).c_str(), WS_CHILD | WS_TABSTOP | ES_NUMBER, ox(222), oy(106), ow(28), oh(13), dlg, nullptr, params.instance, nullptr));
  {
    HWND sp = addLrcSub(0, CreateWindowExW(0, UPDOWN_CLASSW, L"", WS_CHILD | UDS_ARROWKEYS, ox(222 + 28), oy(106), ow(12), oh(13), dlg, nullptr, params.instance, nullptr));
    SendMessageW(sp, UDM_SETRANGE32, static_cast<WPARAM>(-100000), 100000);
    SendMessageW(sp, UDM_SETBUDDY, reinterpret_cast<WPARAM>(st.ed_win_lrc_size), 0);
    st.num_spins.push_back({st.ed_win_lrc_size, sp, 8.0, 48.0, 1.0, false});
  }

  // SubTab 1: 桌面模式
  addLrcLbl(1, 16, 22, 42, 13, L"歌词行数");
  st.combo_desk_lines = addLrcSub(1, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(52), oy(22), ow(56), oh(48), dlg, reinterpret_cast<HMENU>(detail::kIdDeskComboLines), params.instance, nullptr));
  SendMessageW(st.combo_desk_lines, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"单行显示"));
  SendMessageW(st.combo_desk_lines, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"双行显示"));
  SendMessageW(st.combo_desk_lines, CB_SETCURSEL, st.draft.desklrc_two_lines ? 1 : 0, 0);

  addLrcLbl(1, 144, 22, 42, 13, L"对齐方式");
  st.combo_desk_align = addLrcSub(1, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(180), oy(22), ow(44), oh(60), dlg, nullptr, params.instance, nullptr));
  for (wchar_t const* al : {L"居中", L"左对齐", L"右对齐"})
    SendMessageW(st.combo_desk_align, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(al));
  if (st.draft.desklrc_two_lines)
    SendMessageW(st.combo_desk_align, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"左右分离"));
  SendMessageW(st.combo_desk_align, CB_SETCURSEL, std::clamp(st.draft.desklrc_align, 0, st.draft.desklrc_two_lines ? 3 : 2), 0);

  st.chk_desk_karaoke = addLrcChk(1, 16, 39, 126, 11, L"卡拉OK方式显示当前行歌词", st.draft.desklrc_karaoke);
  st.chk_desk_auto_width = addLrcChk(1, 148, 39, 120, 11, L"自动调整窗口以适应歌词宽度", st.draft.desklrc_auto_width);

  addLrcLbl(1, 16, 56, 20, 13, L"字体");
  st.ed_desk_lrc_font = addLrcSub(1, CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", st.draft.desklrc_font_family.c_str(), WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL, ox(38), oy(56), ow(156), oh(13), dlg, nullptr, params.instance, nullptr));
  addLrcLbl(1, 202, 56, 22, 13, L"字号");
  st.ed_desk_lrc_size = addLrcSub(1, CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", std::to_wstring(st.draft.desklrc_font_size).c_str(), WS_CHILD | WS_TABSTOP | ES_NUMBER, ox(222), oy(56), ow(28), oh(13), dlg, nullptr, params.instance, nullptr));
  {
    HWND sp = addLrcSub(1, CreateWindowExW(0, UPDOWN_CLASSW, L"", WS_CHILD | UDS_ARROWKEYS, ox(222 + 28), oy(56), ow(12), oh(13), dlg, nullptr, params.instance, nullptr));
    SendMessageW(sp, UDM_SETRANGE32, static_cast<WPARAM>(-100000), 100000);
    SendMessageW(sp, UDM_SETBUDDY, reinterpret_cast<WPARAM>(st.ed_desk_lrc_size), 0);
    st.num_spins.push_back({st.ed_desk_lrc_size, sp, 12.0, 72.0, 1.0, false});
  }
  st.chk_desk_unlock_close = addLrcChk(1, 16, 74, 118, 11, L"关闭时自动解锁桌面歌词", st.draft.desklrc_unlock_on_close);
  st.chk_desk_shadow = addLrcChk(1, 148, 74, 38, 11, L"阴影", st.draft.desklrc_shadow);
  st.chk_desk_outline = addLrcChk(1, 190, 74, 12, 11, L"", st.draft.desklrc_outline, detail::kIdDeskChkOutline);
  {
    UINT_PTR c_out = detail::kIdDeskColorOutline;
    next_color_id = std::max(next_color_id, c_out + 1);
    st.color_btns.push_back({c_out, st.draft.desklrc_color_outline, L"描边"});
    st.btn_desk_color_outline = addLrcSub(1, CreateWindowExW(0, L"BUTTON", L"描边", WS_CHILD | WS_TABSTOP | BS_OWNERDRAW, ox(203), oy(74), ow(38), oh(13), dlg, reinterpret_cast<HMENU>(c_out), params.instance, nullptr));
    EnableWindow(st.btn_desk_color_outline, st.draft.desklrc_outline ? TRUE : FALSE);
  }

  addLrcLbl(1, 16, 92, 22, 13, L"颜色");
  {
    UINT_PTR c3 = detail::kIdColorBtnBase + 3; // 未播放
    UINT_PTR c4 = detail::kIdColorBtnBase + 4; // 已播放
    UINT_PTR c_bg = detail::kIdDeskColorBg;
    next_color_id = std::max(next_color_id, c_bg + 1);
    st.color_btns.push_back({c4, st.draft.desklrc_color_hilight, L"已播放"});
    st.color_btns.push_back({c3, st.draft.desklrc_color_text, L"未播放"});
    st.color_btns.push_back({c_bg, st.draft.desklrc_color_bg, L"背景"});
    addLrcSub(1, CreateWindowExW(0, L"BUTTON", L"已播放", WS_CHILD | WS_TABSTOP | BS_OWNERDRAW, ox(40), oy(92), ow(44), oh(14), dlg, reinterpret_cast<HMENU>(c4), params.instance, nullptr));
    addLrcSub(1, CreateWindowExW(0, L"BUTTON", L"未播放", WS_CHILD | WS_TABSTOP | BS_OWNERDRAW, ox(88), oy(92), ow(44), oh(14), dlg, reinterpret_cast<HMENU>(c3), params.instance, nullptr));
    st.chk_desk_show_bg = addLrcChk(1, 148, 92, 12, 11, L"", st.draft.desklrc_show_bg, detail::kIdDeskChkShowBg);
    st.btn_desk_color_bg = addLrcSub(1, CreateWindowExW(0, L"BUTTON", L"背景", WS_CHILD | WS_TABSTOP | BS_OWNERDRAW, ox(161), oy(92), ow(38), oh(14), dlg, reinterpret_cast<HMENU>(c_bg), params.instance, nullptr));
    EnableWindow(st.btn_desk_color_bg, st.draft.desklrc_show_bg ? TRUE : FALSE);
  }
  addLrcBtn(1, 204, 92, 58, 14, L"预设方案", detail::kIdDeskBtnPreset);

  addLrcLbl(1, 16, 110, 22, 13, L"文字");
  addLrcLbl(1, 39, 110, 24, 13, L"不透明");
  st.slider_desk_text_alpha = addLrcSub(1, CreateWindowExW(0, TRACKBAR_CLASSW, L"", WS_CHILD | WS_TABSTOP | TBS_HORZ | TBS_NOTICKS, ox(64), oy(110), ow(56), oh(14), dlg, nullptr, params.instance, nullptr));
  SendMessageW(st.slider_desk_text_alpha, TBM_SETRANGE, TRUE, MAKELONG(0, 255));
  SendMessageW(st.slider_desk_text_alpha, TBM_SETPOS, TRUE, std::clamp(255 - st.draft.desklrc_text_alpha, 0, 255));
  addLrcLbl(1, 121, 110, 20, 13, L"透明");

  addLrcLbl(1, 148, 110, 22, 13, L"背景");
  addLrcLbl(1, 171, 110, 24, 13, L"不透明");
  st.slider_desk_bg_alpha = addLrcSub(1, CreateWindowExW(0, TRACKBAR_CLASSW, L"", WS_CHILD | WS_TABSTOP | TBS_HORZ | TBS_NOTICKS, ox(196), oy(110), ow(50), oh(14), dlg, nullptr, params.instance, nullptr));
  SendMessageW(st.slider_desk_bg_alpha, TBM_SETRANGE, TRUE, MAKELONG(0, 255));
  SendMessageW(st.slider_desk_bg_alpha, TBM_SETPOS, TRUE, std::clamp(255 - st.draft.desklrc_bg_alpha, 0, 255));
  addLrcLbl(1, 247, 110, 20, 13, L"透明");

  mkGrp(6, 7, 132, 266, 68, L"选项");
  st.chk_lrc_auto_load = mkChk(6, 13, 145, 124, 10, L"播放音频文件时自动加载歌词", st.draft.lyric_auto_load);
  st.chk_lrc_trim_spaces = mkChk(6, 146, 145, 120, 10, L"加载时剪裁行首和行尾的空格", st.draft.lyric_trim_spaces);
  st.chk_lrc_auto_show = mkChk(6, 13, 158, 180, 10, L"有歌词时自动显示歌词秀，否则自动隐藏", st.draft.lyric_auto_visible);
  st.chk_lrc_drag_seek = mkChk(6, 13, 171, 248, 10, L"左键拖动歌词来定位播放", st.draft.lyric_drag_seek);
  st.chk_lrc_save_compress = mkChk(6, 13, 184, 138, 10, L"用行压缩方式保存以减小大小", st.draft.lyric_save_compress);
  st.combo_lrc_save_mod = addP(6, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(154), oy(183), ow(40), oh(52), dlg, nullptr, params.instance, nullptr));
  for (wchar_t const* sm : {L"提示", L"总是", L"从不"})
    SendMessageW(st.combo_lrc_save_mod, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(sm));
  SendMessageW(st.combo_lrc_save_mod, CB_SETCURSEL, static_cast<size_t>(std::clamp(st.draft.lyric_save_modified, 0, 2)), 0);
  mkLbl(6, 198, 184, 66, 12, L"保存修改过的歌词");

  // ==================== Page 7: 歌词搜索 (DLG 257) ====================
  mkGrp(7, 7, 7, 266, 73, L"本地搜索(选中表示同时搜索子文件夹，上下移动来设置搜索顺序)");
  st.lv_lrc_dirs = addP(7, CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"", WS_CHILD | WS_TABSTOP | LVS_REPORT | LVS_NOCOLUMNHEADER, ox(13), oy(18), ow(234), oh(56), dlg, nullptr, params.instance, nullptr));
  mkBtn(7, 251, 18, 15, 14, L"+");
  mkBtn(7, 251, 32, 15, 14, L"-");
  mkBtn(7, 251, 46, 15, 14, L"↑");
  mkBtn(7, 251, 60, 15, 14, L"↓");

  mkGrp(7, 7, 83, 266, 102, L"在线搜索");
  mkLbl(7, 14, 95, 45, 13, L"歌词服务器");
  HWND c_srv = addP(7, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(60), oy(95), ow(170), oh(57), dlg, nullptr, params.instance, nullptr));
  SendMessageW(c_srv, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"未启用网络模块 (预留 WinHTTP)"));
  SendMessageW(c_srv, CB_SETCURSEL, 0, 0);
  st.chk_lrc_auto = mkChk(7, 13, 113, 126, 10, L"播放音频文件时自动在线搜索", st.draft.lyric_search_auto);
  EnableWindow(st.chk_lrc_auto, FALSE);
  mkChk(7, 146, 113, 122, 10, L"当歌曲信息完整时才自动搜索", true);
  mkChk(7, 13, 127, 130, 10, L"有多个可选下载时自动选择最佳", true);
  mkChk(7, 146, 127, 122, 10, L"下载后与音频文件进行关联", true);
  mkChk(7, 13, 141, 130, 10, L"自动覆盖已存在的歌词文件", false);
  mkChk(7, 13, 155, 130, 10, L"保存成与歌曲文件相同的文件名", true);
  st.chk_lrc_save_song = mkChk(7, 146, 155, 122, 10, L"保存到歌曲所在的文件夹", st.draft.lyric_search_save_to_song_dir);
  mkLbl(7, 18, 169, 74, 13, L"保存到其它文件夹");
  st.ed_lrc_dirs = mkEd(7, 94, 169, 152, 13, st.draft.lyric_search_dirs);
  mkBtn(7, 250, 169, 16, 13, L"...");

  // ==================== Page 8: 音频设备 (DLG 260) ====================
  mkLbl(8, 7, 7, 38, 13, L"输出方式");
  st.rad_shared = addP(8, CreateWindowExW(0, L"BUTTON", L"共享输出模式", WS_CHILD | WS_TABSTOP | BS_AUTORADIOBUTTON | WS_GROUP, ox(44), oy(7), ow(84), oh(13), dlg, reinterpret_cast<HMENU>(detail::kIdRadioShared), params.instance, nullptr));
  st.rad_wasapi = addP(8, CreateWindowExW(0, L"BUTTON", L"WASAPI 独占模式", WS_CHILD | WS_TABSTOP | BS_AUTORADIOBUTTON, ox(132), oy(7), ow(88), oh(13), dlg, reinterpret_cast<HMENU>(detail::kIdRadioWasapi), params.instance, nullptr));
  bool const is_wasapi = (st.draft.output_mode == tt::audio::OutputMode::WasapiExclusive);
  SendMessageW(is_wasapi ? st.rad_wasapi : st.rad_shared, BM_SETCHECK, BST_CHECKED, 0);

  mkLbl(8, 7, 24, 38, 13, L"输出设备");
  st.combo_dev = addP(8, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(44), oy(24), ow(224), oh(120), dlg, reinterpret_cast<HMENU>(detail::kIdComboDevice), params.instance, nullptr));
  detail::populateOptDevices(st, is_wasapi);

  mkLbl(8, 7, 43, 38, 13, L"缓冲长度");
  st.ed_dev_buf = mkSpinEd(8, 44, 43, 40, 13, std::to_wstring(st.draft.buffer_ms), 100, 5000, 50);
  mkLbl(8, 88, 43, 22, 13, L"毫秒");
  mkLbl(8, 7, 63, 38, 12, L"输出声道", SS_CENTERIMAGE);
  st.combo_downmix = addP(8, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(44), oy(63), ow(56), oh(72), dlg, reinterpret_cast<HMENU>(detail::kIdComboOutChannels), params.instance, nullptr));
  for (wchar_t const* dm : {L"源输入", L"单声道", L"立体声"})
    SendMessageW(st.combo_downmix, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(dm));
  int const oc_sel = std::clamp(static_cast<int>(st.draft.mix_opts.channels), 0, 2);
  SendMessageW(st.combo_downmix, CB_SETCURSEL, oc_sel, 0);
  st.chk_norm_matrix = mkChk(8, 108, 63, 68, 12, L"标准化矩阵", st.draft.mix_opts.normalize_matrix, detail::kIdChkNormMatrix);
  EnableWindow(st.chk_norm_matrix, oc_sel > 0);

  mkLbl(8, 7, 82, 38, 12, L"重采样率", SS_CENTERIMAGE);
  st.combo_resample = addP(8, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(44), oy(82), ow(56), oh(120), dlg, reinterpret_cast<HMENU>(detail::kIdComboResample), params.instance, nullptr));
  {
    int rsel = 0;
    for (size_t i = 0; i < detail::kResampleRateOptions.size(); ++i)
    {
      SendMessageW(st.combo_resample, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(detail::kResampleRateOptions[i].label));
      if (detail::kResampleRateOptions[i].value == st.draft.mix_opts.resample_rate)
        rsel = static_cast<int>(i);
    }
    SendMessageW(st.combo_resample, CB_SETCURSEL, rsel, 0);

    mkLbl(8, 108, 82, 24, 12, L"品质", SS_CENTERIMAGE);
    st.combo_resample_q = addP(8, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(128), oy(82), ow(80), oh(96), dlg, reinterpret_cast<HMENU>(detail::kIdComboResampleQ), params.instance, nullptr));
    for (wchar_t const* ql : {L"线性 (最低)", L"8 点 sinc", L"16 点 sinc (默认)", L"32 点 sinc", L"64 点 sinc (最高)"})
      SendMessageW(st.combo_resample_q, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(ql));
    SendMessageW(st.combo_resample_q, CB_SETCURSEL, std::clamp(st.draft.mix_opts.resample_quality, 0, 4), 0);
    EnableWindow(st.combo_resample_q, rsel > 0);
  }

  st.lv_dev_info = addP(8, CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"", WS_CHILD | WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL, ox(7), oy(102), ow(261), oh(106), dlg, nullptr, params.instance, nullptr));
  ListView_SetExtendedListViewStyle(st.lv_dev_info, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
  {
    LVCOLUMNW col{};
    col.mask = LVCF_TEXT | LVCF_WIDTH;
    col.cx = ow(48); col.pszText = const_cast<LPWSTR>(L"属性"); ListView_InsertColumn(st.lv_dev_info, 0, &col);
    col.cx = ow(112); col.pszText = const_cast<LPWSTR>(L"值"); ListView_InsertColumn(st.lv_dev_info, 1, &col);
    detail::populateOptDeviceProps(st);
  }
  ListView_SetColumnWidth(st.lv_dev_info, 1, LVSCW_AUTOSIZE_USEHEADER);

  // ==================== Page 9: 皮肤 (DLG 261) ====================
  mkLbl(9, 7, 7, 68, 10, L"请选择程序皮肤");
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
  mkBtn(9, 7, 194, 38, 14, L"应用", detail::kIdSkinApply);
  mkBtn(9, 49, 194, 38, 14, L"删除", detail::kIdSkinDelete);

  mkLbl(9, 93, 7, 40, 10, L"皮肤预览");
  st.lbl_skin_name = mkLbl(9, 134, 7, 139, 10, L"", SS_RIGHT);
  st.skin_preview_box = addP(9, CreateWindowExW(0, L"STATIC", L"", WS_CHILD | SS_OWNERDRAW, ox(93), oy(18), ow(180), oh(136), dlg, reinterpret_cast<HMENU>(detail::kIdSkinPreview), params.instance, nullptr));
  mkLbl(9, 93, 159, 30, 10, L"作者");
  st.lbl_skin_author = mkLbl(9, 125, 159, 148, 10, L"");
  mkLbl(9, 93, 171, 30, 10, L"主页");
  st.lbl_skin_url = mkLbl(9, 125, 171, 148, 10, L"");
  mkLbl(9, 93, 183, 30, 10, L"邮箱");
  st.lbl_skin_email = mkLbl(9, 125, 183, 148, 10, L"");
  detail::updateSkinSelectionPreview(st);

  // ==================== Page 10: 全屏显示 (DLG 263) ====================
  mkGrp(10, 7, 7, 266, 54, L"视觉效果与歌词同屏显示");
  mkLbl(10, 13, 20, 36, 13, L"视觉效果");
  st.combo_fs_visual = addP(10, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(52), oy(20), ow(72), oh(88), dlg, reinterpret_cast<HMENU>(detail::kIdFsVisualCombo), params.instance, nullptr));
  for (wchar_t const* vt : detail::kFsVisualTypeLabels)
    SendMessageW(st.combo_fs_visual, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(vt));
  SendMessageW(st.combo_fs_visual, CB_SETCURSEL, static_cast<size_t>(std::clamp(st.draft.fs_edit_visual_type - 1, 0, 3)), 0);
  st.chk_fs_unified = mkChk(10, 146, 20, 118, 12, L"对所有视觉效果使用统一设置", st.draft.fs_unified, detail::kIdFsUnifiedChk);
  EnableWindow(st.combo_fs_visual, !st.draft.fs_unified);

  st.fs_active_slot = st.draft.fs_unified ? 0 : std::clamp(st.draft.fs_edit_visual_type, 1, 4);
  mkLbl(10, 13, 38, 36, 13, L"位置布局", SS_CENTERIMAGE);
  st.combo_fs_pos = addP(10, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(52), oy(38), ow(84), oh(88), dlg, reinterpret_cast<HMENU>(detail::kIdFsPosCombo), params.instance, nullptr));
  for (wchar_t const* pl : detail::kFsPosLabels)
    SendMessageW(st.combo_fs_pos, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(pl));
  SendMessageW(st.combo_fs_pos, CB_SETCURSEL, static_cast<size_t>(std::clamp(st.draft.fs_pos_relation[static_cast<size_t>(st.fs_active_slot)], 0, 4)), 0);

  mkLbl(10, 146, 38, 48, 13, L"歌词占据屏幕", SS_CENTERIMAGE);
  st.combo_fs_pct = addP(10, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(200), oy(38), ow(36), oh(110), dlg, reinterpret_cast<HMENU>(detail::kIdFsPctCombo), params.instance, nullptr));
  size_t pct_sel = detail::kFsLyricPctOptions.size() - 1;
  for (size_t i = 0; i < detail::kFsLyricPctOptions.size(); ++i)
  {
    std::wstring ps = std::to_wstring(detail::kFsLyricPctOptions[i]) + L"%";
    SendMessageW(st.combo_fs_pct, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(ps.c_str()));
    if (detail::kFsLyricPctOptions[i] == st.draft.fs_lyric_percent[static_cast<size_t>(st.fs_active_slot)])
      pct_sel = i;
  }
  SendMessageW(st.combo_fs_pct, CB_SETCURSEL, pct_sel, 0);

  mkGrp(10, 7, 65, 266, 102, L"歌词全屏显示");
  mkLbl(10, 13, 77, 22, 13, L"字体", SS_CENTERIMAGE);
  st.ed_fs_font = mkEd(10, 36, 77, 168, 13, st.draft.fs_lyric_font_family);
  mkLbl(10, 212, 77, 22, 13, L"字号", SS_CENTERIMAGE);
  st.ed_fs_font_size = mkSpinEd(10, 232, 77, 28, 13, std::to_wstring(st.draft.fs_lyric_font_size), 12, 96, 1);

  mkLbl(10, 13, 95, 36, 13, L"淡入淡出");
  st.combo_fs_fade = addP(10, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(52), oy(95), ow(48), oh(80), dlg, nullptr, params.instance, nullptr));
  for (wchar_t const* fl : detail::kFsFadeLabels)
    SendMessageW(st.combo_fs_fade, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(fl));
  SendMessageW(st.combo_fs_fade, CB_SETCURSEL, static_cast<size_t>(std::clamp(st.draft.fs_lyric_fade_mode, 0, 3)), 0);

  mkLbl(10, 146, 95, 38, 13, L"垂直行距");
  st.ed_fs_space = mkSpinEd(10, 180, 95, 28, 13, std::to_wstring(st.draft.fs_lyric_line_space), 0, 64, 1);
  mkLbl(10, 212, 95, 24, 13, L"像素");

  st.chk_fs_fade_cur = mkChk(10, 13, 113, 120, 11, L"淡入淡出当前行的歌词", st.draft.fs_lyric_fade_current);
  st.chk_fs_karaoke = mkChk(10, 146, 113, 120, 11, L"卡拉OK方式显示当前行歌词", st.draft.fs_lyric_karaoke);
  st.chk_fs_trans = mkChk(10, 13, 128, 120, 11, L"背景透明并支持鼠标穿透", st.draft.fs_lyric_transparent);
  st.chk_fs_autofont = mkChk(10, 146, 128, 120, 11, L"自动调整字体以适应歌词宽度", st.draft.fs_lyric_auto_font);

  mkLbl(10, 13, 146, 22, 13, L"颜色");
  auto mkFsColorBtn = [&](UINT_PTR cid, int x0, int y0, int w0, int h0, wchar_t const* txt, std::uint32_t col) {
    addP(10, CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_TABSTOP | BS_OWNERDRAW, ox(x0), oy(y0), ow(w0), oh(h0), dlg, reinterpret_cast<HMENU>(cid), params.instance, nullptr));
    st.color_btns.push_back({cid, col, txt});
  };
  mkFsColorBtn(detail::kIdFsColorText, 36, 146, 32, 14, L"普通", st.draft.fs_lyric_color_text);
  mkFsColorBtn(detail::kIdFsColorHilight, 70, 146, 32, 14, L"加亮", st.draft.fs_lyric_color_hilight);
  mkFsColorBtn(detail::kIdFsColorBg, 104, 146, 32, 14, L"背景", st.draft.fs_lyric_color_bg);
  mkLbl(10, 146, 146, 36, 13, L"对齐方式", SS_CENTERIMAGE);
  st.combo_fs_align = addP(10, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(185), oy(146), ow(40), oh(72), dlg, nullptr, params.instance, nullptr));
  for (wchar_t const* al : detail::kFsAlignLabels)
    SendMessageW(st.combo_fs_align, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(al));
  SendMessageW(st.combo_fs_align, CB_SETCURSEL, static_cast<size_t>(std::clamp(st.draft.fs_lyric_align, 0, 2)), 0);

  mkGrp(10, 7, 171, 266, 36, L"渲染选项");
  mkLbl(10, 13, 185, 36, 13, L"显示模式");
  st.combo_fs_display_mode = addP(10, CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST | WS_TABSTOP, ox(52), oy(185), ow(40), oh(64), dlg, nullptr, params.instance, nullptr));
  SendMessageW(st.combo_fs_display_mode, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"全屏"));
  SendMessageW(st.combo_fs_display_mode, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"窗口"));
  SendMessageW(st.combo_fs_display_mode, CB_SETCURSEL, static_cast<size_t>(std::clamp(st.draft.fs_display_mode, 0, 1)), 0);

  // ==================== Bottom bar (original buttons, no links or reset) ====================
  CreateWindowExW(0, L"BUTTON", L"全部保存", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, px(414), px(396), px(82), px(25), dlg, reinterpret_cast<HMENU>(IDOK), params.instance, nullptr);
  CreateWindowExW(0, L"BUTTON", L"关闭", WS_CHILD | WS_VISIBLE | WS_TABSTOP, px(502), px(396), px(80), px(25), dlg, reinterpret_cast<HMENU>(IDCANCEL), params.instance, nullptr);

  HFONT font = detail::createOptDialogFont(dpi, params.config->font_family);
  EnumChildWindows(
      dlg,
      [](HWND child, LPARAM lp) -> BOOL {
        SendMessageW(child, WM_SETFONT, static_cast<WPARAM>(lp), TRUE);
        return TRUE;
      },
      reinterpret_cast<LPARAM>(font));

  detail::attachDarkSubclasses(dlg, &st);
  if (st.is_dark)
  {
    EnumChildWindows(
        dlg,
        [](HWND child, LPARAM) -> BOOL {
          tt::win::applyControlDarkTheme(child, true);
          return TRUE;
        },
        0);
  }
  st.syncing_skin_ui = true;
  detail::collectDraftFromControls(st);
  st.syncing_skin_ui = false;
  st.base_config = st.draft;
  st.base_pl_colors = st.draft_pl_colors;
  st.base_vis_colors = st.draft_vis_colors;
  st.base_lrc_colors = st.draft_lrc_colors;

  detail::showOptPage(st, init_pg);

  detail::active_options_dlg = dlg;
  ShowWindow(dlg, SW_SHOW);

  MSG msg{};
  while (!st.done)
  {
    BOOL const gm = GetMessageW(&msg, nullptr, 0, 0);
    if (gm <= 0)
      break;
    if (params.on_app_message && params.on_app_message(msg))
      continue;
    if (IsWindow(dlg))
    {
      RECT cur_rc{};
      if (GetWindowRect(dlg, &cur_rc))
      {
        last_pos = {cur_rc.left, cur_rc.top};
        has_last_pos = true;
      }
    }
    if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE &&
        (msg.hwnd == dlg || IsChild(dlg, msg.hwnd)))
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
  bool const got_quit = (!st.done && msg.message == WM_QUIT);
  if (IsWindow(dlg))
    DestroyWindow(dlg);
  detail::active_options_dlg = nullptr;
  if (!got_quit && params.owner && IsWindow(params.owner))
    SetForegroundWindow(params.owner);

  if (st.skin_preview_bmp) DeleteObject(st.skin_preview_bmp);
  if (st.dark_bg_brush) DeleteObject(st.dark_bg_brush);
  if (st.dark_edit_brush) DeleteObject(st.dark_edit_brush);
  if (st.title_font) DeleteObject(st.title_font);
  if (st.sub_font) DeleteObject(st.sub_font);
  if (font) DeleteObject(font);
  if (got_quit)
    PostQuitMessage(static_cast<int>(msg.wParam));
  return st.accepted;
}

} // namespace tt::app
