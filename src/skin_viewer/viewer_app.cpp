#include "skin_viewer/viewer_app.hpp"
#include "skin_viewer/resource_ids.hpp"
#include "core/logger.hpp"
#include "skin/default_skin.hpp"
#include "win/dpi.hpp"
#include "win/file_dialog.hpp"
#include "win/wic_decoder.hpp"

#include <commctrl.h>
#include <shellapi.h>

#include <algorithm>
#include <cmath>

namespace tt::viewer {

namespace detail {

static wchar_t const* kConsoleClassName = L"TTPlayer.SkinViewerConsole";

enum ControlId {
  IdTab = 1001,
  IdBrowse = 1002,
  IdScaleCombo = 1003,
  IdTextCombo = 1004,
  IdChkHitBoxes = 1005,
  IdChkPlayer = 1010,
  IdChkPlaylist = 1011,
  IdChkLyric = 1012,
  IdChkEq = 1013,
  IdChkMini = 1014,
  IdChkDeskBar = 1015,
  IdDiagEdit = 1030
};

static HFONT createUiFontForDpi(int dpi) {
  LOGFONTW lf{};
  if (SystemParametersInfoForDpi(SPI_GETICONTITLELOGFONT, sizeof(lf), &lf, 0, static_cast<UINT>(dpi)))
    return CreateFontIndirectW(&lf);
  return CreateFontW(
      -MulDiv(9, dpi, 72),
      0,
      0,
      0,
      FW_NORMAL,
      FALSE,
      FALSE,
      FALSE,
      DEFAULT_CHARSET,
      OUT_DEFAULT_PRECIS,
      CLIP_DEFAULT_PRECIS,
      CLEARTYPE_QUALITY,
      DEFAULT_PITCH | FF_DONTCARE,
      L"Microsoft YaHei UI");
}

static int scaleDip(int dip, int dpi) {
  return MulDiv(dip, dpi, 96);
}

} // namespace detail

bool ViewerApp::initialize(HINSTANCE instance_in, std::filesystem::path const& initial_skin, float initial_scale) {
  instance = instance_in;
  user_scale = initial_scale;

  if (!tt::win::initWic()) {
    TT_LOG_ERROR(L"Failed to initialize WIC");
    return false;
  }
  if (!gfx.initialize()) {
    TT_LOG_ERROR(L"Failed to initialize Direct3D/Direct2D");
    return false;
  }

  default_skin_archive = tt::skin::loadEmbeddedDefaultSkin(instance, TT_IDR_DEFAULT_SKIN);
  TT_LOG_INFO(L"Embedded default skin loaded: empty=%d", default_skin_archive.empty() ? 1 : 0);

  SkinHostWindow::registerClass(instance);

  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = consoleWndProc;
  wc.hInstance = instance;
  wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(TT_IDR_APP_ICON));
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
  wc.lpszClassName = detail::kConsoleClassName;
  RegisterClassExW(&wc);

  tt::skin::SkinWindowKind const kinds[] = {
    tt::skin::SkinWindowKind::Player,
    tt::skin::SkinWindowKind::Playlist,
    tt::skin::SkinWindowKind::Lyric,
    tt::skin::SkinWindowKind::Equalizer,
    tt::skin::SkinWindowKind::Mini,
    tt::skin::SkinWindowKind::DesktopLyricBar
  };

  for (auto kind : kinds) {
    auto host = std::make_unique<SkinHostWindow>();
    HostCallbacks cb;
    cb.on_command = [this](tt::core::CommandId cmd, SkinHostWindow* src) {
      handleHostCommand(cmd, src);
    };
    cb.on_open_console = [this]() {
      if (console_hwnd) {
        ShowWindow(console_hwnd, SW_RESTORE);
        SetForegroundWindow(console_hwnd);
      }
    };
    cb.on_open_skin = [this]() {
      if (auto chosen = tt::win::openSkinFileDialog(console_hwnd))
        loadSkin(*chosen);
    };
    cb.on_exit = []() {
      PostQuitMessage(0);
    };
    cb.get_siblings = [this]() -> std::vector<SkinHostWindow*> const& {
      return host_ptrs;
    };

    if (host->create(instance, gfx, kind, std::move(cb))) {
      host_ptrs.push_back(host.get());
      hosts.push_back(std::move(host));
    }
  }

  createConsoleWindow();

  if (!initial_skin.empty()) {
    loadSkin(initial_skin);
  } else {
    wchar_t exe_dir[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe_dir, MAX_PATH);
    std::filesystem::path const base = std::filesystem::path(exe_dir).parent_path();
    std::filesystem::path const def_classic = base / L"Skin" / L"Classic.skn";
    bool loaded_any = false;
    if (std::filesystem::exists(def_classic)) {
      loaded_any = loadSkin(def_classic);
    } else if (std::filesystem::exists(base / L"Skin")) {
      std::error_code ec;
      for (auto const& it : std::filesystem::directory_iterator(base / L"Skin", ec)) {
        if (it.is_regular_file(ec) && it.path().extension() == L".skn") {
          loaded_any = loadSkin(it.path());
          break;
        }
      }
    }
    if (!loaded_any && !default_skin_archive.empty())
      loadSkin(L"<DEFAULT_SKIN>");
  }

  positionDefaultHostWindows(false);
  ShowWindow(console_hwnd, SW_SHOW);
  UpdateWindow(console_hwnd);
  return true;
}

int ViewerApp::run() {
  MSG msg{};
  while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
  return static_cast<int>(msg.wParam);
}

void ViewerApp::shutdown() {
  for (auto& h : hosts)
    h->destroy();
  hosts.clear();
  host_ptrs.clear();

  if (console_hwnd) {
    DestroyWindow(console_hwnd);
    console_hwnd = nullptr;
  }
  if (ui_font) {
    DeleteObject(ui_font);
    ui_font = nullptr;
  }
  host_bitmaps.clear();
  gfx.shutdown();
  tt::win::shutdownWic();
}

bool ViewerApp::loadSkin(std::filesystem::path const& path) {
  TT_LOG_INFO(L"Loading skin: %s", path.c_str());
  tt::skin::SkinArchive const* fb = default_skin_archive.empty() ? nullptr : &default_skin_archive;
  tt::skin::SkinModel loaded = (path == L"<DEFAULT_SKIN>" && fb)
      ? tt::skin::SkinLoader::loadFromArchive(*fb, nullptr)
      : tt::skin::SkinLoader::loadFromPath(path, fb);
  if ((!loaded.valid || loaded.hasErrors()) && fb && path != L"<DEFAULT_SKIN>") {
    TT_LOG_WARN(L"Falling back to embedded default skin");
    loaded = tt::skin::SkinLoader::loadFromArchive(*fb, nullptr);
  }
  TT_LOG_INFO(
      L"Skin parsed: valid=%d windows=%zu images=%zu warnings=%d errors=%d",
      loaded.valid ? 1 : 0,
      loaded.windows.size(),
      loaded.images.size(),
      loaded.hasWarnings() ? 1 : 0,
      loaded.hasErrors() ? 1 : 0);

  for (auto& h : hosts)
    h->setModel(nullptr, nullptr);

  current_skin_path = path;
  model = std::move(loaded);

  host_bitmaps.loadFromModel(model);

  for (auto& h : hosts) {
    h->setModel(&model, &host_bitmaps);
    h->setUserScale(user_scale);
    h->setTextMode(text_mode);
    h->setShowHitBoxes(show_hit_boxes);
    h->setPlaying(is_playing);
  }

  for (auto& h : hosts) {
    auto const k = h->kind();
    bool const def_vis = (k == tt::skin::SkinWindowKind::Player ||
                          k == tt::skin::SkinWindowKind::Playlist ||
                          k == tt::skin::SkinWindowKind::Lyric ||
                          k == tt::skin::SkinWindowKind::Equalizer);
    h->setVisible(def_vis && model.findWindow(k) != nullptr);
  }

  positionDefaultHostWindows(true);
  for (auto& h : hosts)
    h->redraw();

  updateConsoleControls();
  TT_LOG_INFO(L"Skin applied successfully");
  return model.valid;
}

bool ViewerApp::runSwapStressTest(int iterations) {
  wchar_t exe_dir[MAX_PATH]{};
  GetModuleFileNameW(nullptr, exe_dir, MAX_PATH);
  std::filesystem::path const skin_dir = std::filesystem::path(exe_dir).parent_path() / L"Skin";
  std::vector<std::filesystem::path> skins;
  std::error_code ec;
  for (auto const& it : std::filesystem::directory_iterator(skin_dir, ec)) {
    if (it.is_regular_file(ec) && it.path().extension() == L".skn")
      skins.push_back(it.path());
  }
  if (skins.empty()) {
    TT_LOG_ERROR(L"No .skn files found for swap stress test");
    return false;
  }

  HANDLE const proc = GetCurrentProcess();
  DWORD const start_gdi = GetGuiResources(proc, GR_GDIOBJECTS);
  DWORD const start_user = GetGuiResources(proc, GR_USEROBJECTS);
  TT_LOG_INFO(L"Swap stress test start: iterations=%d skins=%zu gdi=%lu user=%lu", iterations, skins.size(), start_gdi, start_user);

  for (int i = 0; i < iterations; ++i) {
    if (!loadSkin(skins[static_cast<size_t>(i) % skins.size()])) {
      TT_LOG_ERROR(L"Swap stress test failed at iteration %d", i);
      return false;
    }
    MSG msg{};
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
  }

  DWORD const end_gdi = GetGuiResources(proc, GR_GDIOBJECTS);
  DWORD const end_user = GetGuiResources(proc, GR_USEROBJECTS);
  TT_LOG_INFO(L"Swap stress test done: gdi=%lu (delta=%ld) user=%lu (delta=%ld)",
      end_gdi,
      static_cast<long>(end_gdi) - static_cast<long>(start_gdi),
      end_user,
      static_cast<long>(end_user) - static_cast<long>(start_user));
  return true;
}

bool ViewerApp::saveAllScreenshots(std::filesystem::path const& out_dir) {
  std::error_code ec;
  std::filesystem::create_directories(out_dir, ec);
  bool any = false;
  for (auto& h : hosts) {
    if (!h->isVisible())
      continue;
    wchar_t const* name = L"window";
    switch (h->kind()) {
      case tt::skin::SkinWindowKind::Player:
        name = L"player";
        break;
      case tt::skin::SkinWindowKind::Mini:
        name = L"mini";
        break;
      case tt::skin::SkinWindowKind::Playlist:
        name = L"playlist";
        break;
      case tt::skin::SkinWindowKind::Lyric:
        name = L"lyric";
        break;
      case tt::skin::SkinWindowKind::Equalizer:
        name = L"equalizer";
        break;
      case tt::skin::SkinWindowKind::DesktopLyricBar:
        name = L"desklrc_bar";
        break;
    }
    h->redraw();
    if (h->saveScreenshot(out_dir / (std::wstring(name) + L".png")))
      any = true;
  }
  return any;
}

void ViewerApp::createConsoleWindow() {
  console_hwnd = CreateWindowExW(
      WS_EX_ACCEPTFILES,
      detail::kConsoleClassName,
      L"SkinViewer \u63A7\u5236\u53F0 - \u5343\u5343\u9759\u542C",
      WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
      CW_USEDEFAULT,
      CW_USEDEFAULT,
      640,
      460,
      nullptr,
      nullptr,
      instance,
      this);
  if (!console_hwnd)
    return;

  int const actual_dpi = tt::win::windowDpi(console_hwnd);
  SetWindowPos(
      console_hwnd,
      nullptr,
      0,
      0,
      detail::scaleDip(600, actual_dpi),
      detail::scaleDip(420, actual_dpi),
      SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);

  ui_font = detail::createUiFontForDpi(actual_dpi);

  tab_ctrl = CreateWindowExW(
      0,
      WC_TABCONTROLW,
      L"",
      WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
      0, 0, 100, 30,
      console_hwnd,
      reinterpret_cast<HMENU>(static_cast<UINT_PTR>(detail::IdTab)),
      instance,
      nullptr);

  TCITEMW tci{};
  tci.mask = TCIF_TEXT;
  tci.pszText = const_cast<LPWSTR>(L"\u76AE\u80A4\u4E0E\u9884\u89C8\u8BBE\u7F6E");
  TabCtrl_InsertItem(tab_ctrl, 0, &tci);
  tci.pszText = const_cast<LPWSTR>(L"\u5BFC\u5165\u8BCA\u65AD");
  TabCtrl_InsertItem(tab_ctrl, 1, &tci);

  auto mkLabel = [&](wchar_t const* text) {
    return CreateWindowExW(0, L"STATIC", text, WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, console_hwnd, nullptr, instance, nullptr);
  };
  auto mkCheck = [&](wchar_t const* text, int id) {
    return CreateWindowExW(0, L"BUTTON", text, WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP, 0, 0, 10, 10, console_hwnd, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(id)), instance, nullptr);
  };

  label_skin = mkLabel(L"\u5F53\u524D\u76AE\u80A4:");
  skin_path_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_READONLY | ES_AUTOHSCROLL, 0, 0, 10, 10, console_hwnd, nullptr, instance, nullptr);
  browse_btn = CreateWindowExW(0, L"BUTTON", L"\u6D4F\u89C8...", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 10, 10, console_hwnd, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(detail::IdBrowse)), instance, nullptr);

  label_scale = mkLabel(L"\u6A21\u62DF\u7F29\u653E:");
  scale_combo = CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_TABSTOP, 0, 0, 10, 10, console_hwnd, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(detail::IdScaleCombo)), instance, nullptr);
  SendMessageW(scale_combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"\u81EA\u52A8 (\u8DDF\u968F\u7CFB\u7EDF DPI)"));
  SendMessageW(scale_combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"100% (1.0x)"));
  SendMessageW(scale_combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"125% (1.25x)"));
  SendMessageW(scale_combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"150% (1.5x)"));
  SendMessageW(scale_combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"200% (2.0x)"));
  SendMessageW(scale_combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"300% (3.0x)"));
  SendMessageW(scale_combo, CB_SETCURSEL, 0, 0);

  label_text = mkLabel(L"\u5360\u4F4D\u6587\u672C:");
  text_combo = CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_TABSTOP, 0, 0, 10, 10, console_hwnd, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(detail::IdTextCombo)), instance, nullptr);
  SendMessageW(text_combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"\u5E38\u89C4\u4E2D\u6587 (\u7B2C\u4E00\u9996 - \u6B4C\u624B)"));
  SendMessageW(text_combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"\u8D85\u957F\u6807\u9898\u7701\u7565\u53F7\u622A\u65AD\u6D4B\u8BD5"));
  SendMessageW(text_combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"\u4E2D\u65E5\u97E9\u82F1\u6DF7\u6392\u56DE\u9000\u6D4B\u8BD5"));
  SendMessageW(text_combo, CB_SETCURSEL, 0, 0);

  chk_hitboxes = mkCheck(L"\u663E\u793A\u63A7\u4EF6\u547D\u4E2D\u7EBF\u6846 (Hit-Test)", detail::IdChkHitBoxes);

  label_windows = mkLabel(L"\u663E\u793A\u771F\u7A97\u53E3:");
  chk_player = mkCheck(L"\u4E3B\u9762\u677F", detail::IdChkPlayer);
  chk_playlist = mkCheck(L"\u64AD\u653E\u5217\u8868", detail::IdChkPlaylist);
  chk_lyric = mkCheck(L"\u6B4C\u8BCD\u79C0", detail::IdChkLyric);
  chk_eq = mkCheck(L"\u5747\u8861\u5668", detail::IdChkEq);
  chk_mini = mkCheck(L"\u8FF7\u4F60\u6A21\u5F0F", detail::IdChkMini);
  chk_deskbar = mkCheck(L"\u684C\u9762\u6B4C\u8BCD\u64CD\u4F5C\u680F", detail::IdChkDeskBar);

  // Tab 1 control: Diagnostics
  diag_edit = CreateWindowExW(
      WS_EX_CLIENTEDGE,
      L"EDIT",
      L"",
      WS_CHILD | ES_MULTILINE | ES_READONLY | WS_VSCROLL | WS_HSCROLL | ES_AUTOVSCROLL | ES_AUTOHSCROLL,
      0, 0, 100, 100,
      console_hwnd,
      reinterpret_cast<HMENU>(static_cast<UINT_PTR>(detail::IdDiagEdit)),
      instance,
      nullptr);

  HWND const all_ctrls[] = {
    tab_ctrl, label_skin, skin_path_edit, browse_btn, label_scale, scale_combo,
    label_text, text_combo, chk_hitboxes, label_windows, chk_player, chk_playlist,
    chk_lyric, chk_eq, chk_mini, chk_deskbar, diag_edit
  };
  for (HWND h : all_ctrls) {
    if (h)
      SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(ui_font), TRUE);
  }

  layoutConsoleChildren();
  switchConsoleTab(0);
}

void ViewerApp::layoutConsoleChildren() {
  if (!console_hwnd || !tab_ctrl)
    return;

  int const dpi = tt::win::windowDpi(console_hwnd);
  RECT rc{};
  GetClientRect(console_hwnd, &rc);
  int const pad = detail::scaleDip(10, dpi);
  SetWindowPos(
      tab_ctrl,
      HWND_BOTTOM,
      pad,
      pad,
      std::max(10, static_cast<int>(rc.right - pad * 2)),
      std::max(10, static_cast<int>(rc.bottom - pad * 2)),
      SWP_NOACTIVATE);

  RECT body{};
  GetClientRect(tab_ctrl, &body);
  TabCtrl_AdjustRect(tab_ctrl, FALSE, &body);
  MapWindowPoints(tab_ctrl, console_hwnd, reinterpret_cast<POINT*>(&body), 2);

  int const inner_x = body.left + pad;
  int const inner_y = body.top + pad;
  int const inner_w = std::max(40, static_cast<int>(body.right - body.left - pad * 2));
  int const inner_h = std::max(40, static_cast<int>(body.bottom - body.top - pad * 2));
  int const row_h = detail::scaleDip(26, dpi);
  int const lbl_w = detail::scaleDip(86, dpi);
  int const btn_w = detail::scaleDip(80, dpi);
  int const gap = detail::scaleDip(10, dpi);

  int y = inner_y;
  MoveWindow(label_skin, inner_x, y + detail::scaleDip(4, dpi), lbl_w, row_h, TRUE);
  MoveWindow(skin_path_edit, inner_x + lbl_w, y, std::max(40, inner_w - lbl_w - btn_w - gap), row_h, TRUE);
  MoveWindow(browse_btn, inner_x + inner_w - btn_w, y, btn_w, row_h, TRUE);

  y += row_h + gap;
  MoveWindow(label_scale, inner_x, y + detail::scaleDip(4, dpi), lbl_w, row_h, TRUE);
  MoveWindow(scale_combo, inner_x + lbl_w, y, std::max(120, inner_w - lbl_w), detail::scaleDip(160, dpi), TRUE);

  y += row_h + gap;
  MoveWindow(label_text, inner_x, y + detail::scaleDip(4, dpi), lbl_w, row_h, TRUE);
  MoveWindow(text_combo, inner_x + lbl_w, y, std::max(120, inner_w - lbl_w), detail::scaleDip(160, dpi), TRUE);

  y += row_h + gap;
  MoveWindow(chk_hitboxes, inner_x + lbl_w, y, std::max(160, inner_w - lbl_w), row_h, TRUE);

  y += row_h + gap;
  MoveWindow(label_windows, inner_x, y + detail::scaleDip(4, dpi), lbl_w, row_h, TRUE);
  int const chk_w = detail::scaleDip(130, dpi);
  MoveWindow(chk_player, inner_x + lbl_w, y, chk_w, row_h, TRUE);
  MoveWindow(chk_playlist, inner_x + lbl_w + chk_w, y, chk_w, row_h, TRUE);
  MoveWindow(chk_lyric, inner_x + lbl_w + chk_w * 2, y, chk_w, row_h, TRUE);

  y += row_h + detail::scaleDip(4, dpi);
  MoveWindow(chk_eq, inner_x + lbl_w, y, chk_w, row_h, TRUE);
  MoveWindow(chk_mini, inner_x + lbl_w + chk_w, y, chk_w, row_h, TRUE);
  MoveWindow(chk_deskbar, inner_x + lbl_w + chk_w * 2, y, detail::scaleDip(160, dpi), row_h, TRUE);

  // Tab 1
  MoveWindow(diag_edit, inner_x, inner_y, inner_w, inner_h, TRUE);
}

void ViewerApp::switchConsoleTab(int tab_idx) {
  current_tab = tab_idx;
  int const s0 = tab_idx == 0 ? SW_SHOW : SW_HIDE;
  int const s1 = tab_idx == 1 ? SW_SHOW : SW_HIDE;

  HWND const t0[] = {
    label_skin, skin_path_edit, browse_btn, label_scale, scale_combo,
    label_text, text_combo, chk_hitboxes, label_windows, chk_player, chk_playlist,
    chk_lyric, chk_eq, chk_mini, chk_deskbar
  };
  for (HWND h : t0)
    ShowWindow(h, s0);

  ShowWindow(diag_edit, s1);
}

void ViewerApp::updateConsoleControls() {
  if (!console_hwnd)
    return;
  SetWindowTextW(skin_path_edit, current_skin_path.c_str());
  SetWindowTextW(diag_edit, tt::skin::SkinLoader::formatDiagnosticsText(model).c_str());

  struct Pair {
    HWND chk;
    tt::skin::SkinWindowKind kind;
  } const pairs[] = {
    {chk_player, tt::skin::SkinWindowKind::Player},
    {chk_playlist, tt::skin::SkinWindowKind::Playlist},
    {chk_lyric, tt::skin::SkinWindowKind::Lyric},
    {chk_eq, tt::skin::SkinWindowKind::Equalizer},
    {chk_mini, tt::skin::SkinWindowKind::Mini},
    {chk_deskbar, tt::skin::SkinWindowKind::DesktopLyricBar}
  };
  for (auto const& p : pairs) {
    bool const exists = model.findWindow(p.kind) != nullptr;
    EnableWindow(p.chk, exists ? TRUE : FALSE);
    bool visible = false;
    for (auto const& h : hosts) {
      if (h->kind() == p.kind) {
        visible = h->isVisible();
        break;
      }
    }
    SendMessageW(p.chk, BM_SETCHECK, visible ? BST_CHECKED : BST_UNCHECKED, 0);
  }
}

void ViewerApp::applyScaleToHosts(float scale_in) {
  user_scale = scale_in;
  for (auto& h : hosts)
    h->setUserScale(scale_in);
  positionDefaultHostWindows(true);
  for (auto& h : hosts)
    h->redraw();
}

void ViewerApp::applyTextModeToHosts(tt::render::SampleTextMode mode_in) {
  text_mode = mode_in;
  for (auto& h : hosts)
    h->setTextMode(mode_in);
}

void ViewerApp::applyHitBoxesToHosts(bool show_in) {
  show_hit_boxes = show_in;
  for (auto& h : hosts)
    h->setShowHitBoxes(show_in);
}

void ViewerApp::positionDefaultHostWindows(bool keep_player_anchor) {
  int base_x = 60;
  int base_y = 60;

  SkinHostWindow* player = nullptr;
  SkinHostWindow* playlist = nullptr;
  SkinHostWindow* lyric = nullptr;
  SkinHostWindow* eq = nullptr;
  for (auto& h : hosts) {
    if (h->kind() == tt::skin::SkinWindowKind::Player)
      player = h.get();
    else if (h->kind() == tt::skin::SkinWindowKind::Playlist)
      playlist = h.get();
    else if (h->kind() == tt::skin::SkinWindowKind::Lyric)
      lyric = h.get();
    else if (h->kind() == tt::skin::SkinWindowKind::Equalizer)
      eq = h.get();
  }

  RECT pr{};
  if (player && player->hwnd()) {
    if (keep_player_anchor) {
      GetWindowRect(player->hwnd(), &pr);
      base_x = pr.left;
      base_y = pr.top;
    } else {
      SetWindowPos(player->hwnd(), nullptr, base_x, base_y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
      GetWindowRect(player->hwnd(), &pr);
    }
  }
  if (eq && eq->hwnd()) {
    SetWindowPos(eq->hwnd(), nullptr, base_x, pr.bottom, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
  }
  if (playlist && playlist->hwnd()) {
    SetWindowPos(playlist->hwnd(), nullptr, pr.right, base_y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
  }
  if (lyric && lyric->hwnd()) {
    RECT plr{};
    if (playlist && playlist->hwnd() && playlist->isVisible())
      GetWindowRect(playlist->hwnd(), &plr);
    else
      plr = {pr.right, base_y, pr.right, base_y};
    SetWindowPos(lyric->hwnd(), nullptr, pr.right, plr.bottom, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
  }

  if (!keep_player_anchor && console_hwnd) {
    int const dpi = tt::win::windowDpi(console_hwnd);
    SetWindowPos(
        console_hwnd,
        nullptr,
        base_x + detail::scaleDip(720, dpi),
        base_y,
        0,
        0,
        SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    tt::win::clampWindowToVisibleWorkArea(console_hwnd);
  }
}

void ViewerApp::handleHostCommand(tt::core::CommandId cmd, SkinHostWindow* source) {
  switch (cmd) {
    case tt::core::CommandId::Play:
      is_playing = true;
      for (auto& h : hosts)
        h->setPlaying(true);
      break;
    case tt::core::CommandId::Pause:
    case tt::core::CommandId::Stop:
      is_playing = false;
      for (auto& h : hosts)
        h->setPlaying(false);
      break;
    case tt::core::CommandId::OpenFile:
      if (auto chosen = tt::win::openSkinFileDialog(console_hwnd))
        loadSkin(*chosen);
      break;
    case tt::core::CommandId::Options:
      if (console_hwnd) {
        ShowWindow(console_hwnd, SW_RESTORE);
        SetForegroundWindow(console_hwnd);
      }
      break;
    case tt::core::CommandId::Minimize:
      if (source && source->hwnd())
        ShowWindow(source->hwnd(), SW_MINIMIZE);
      break;
    case tt::core::CommandId::Close:
      if (source && source->kind() == tt::skin::SkinWindowKind::Player) {
        PostQuitMessage(0);
      } else if (source) {
        source->setVisible(false);
        updateConsoleControls();
      }
      break;
    case tt::core::CommandId::TogglePlaylist:
    case tt::core::CommandId::ToggleEqualizer:
    case tt::core::CommandId::ToggleLyrics:
    case tt::core::CommandId::ToggleMiniMode: {
      tt::skin::SkinWindowKind target = tt::skin::SkinWindowKind::Playlist;
      if (cmd == tt::core::CommandId::ToggleEqualizer)
        target = tt::skin::SkinWindowKind::Equalizer;
      else if (cmd == tt::core::CommandId::ToggleLyrics)
        target = tt::skin::SkinWindowKind::Lyric;
      else if (cmd == tt::core::CommandId::ToggleMiniMode)
        target = tt::skin::SkinWindowKind::Mini;

      for (auto& h : hosts) {
        if (h->kind() == target) {
          h->setVisible(!h->isVisible());
          break;
        }
      }
      updateConsoleControls();
      break;
    }
    default:
      break;
  }
}

LRESULT CALLBACK ViewerApp::consoleWndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
  ViewerApp* self = nullptr;
  if (msg == WM_NCCREATE) {
    auto const* cs = reinterpret_cast<CREATESTRUCTW const*>(lparam);
    self = static_cast<ViewerApp*>(cs->lpCreateParams);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    self->console_hwnd = hwnd;
  } else {
    self = reinterpret_cast<ViewerApp*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  }
  if (self)
    return self->handleConsoleMessage(msg, wparam, lparam);
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

LRESULT ViewerApp::handleConsoleMessage(UINT msg, WPARAM wparam, LPARAM lparam) {
  switch (msg) {
    case WM_SIZE:
      if (wparam != SIZE_MINIMIZED)
        layoutConsoleChildren();
      return 0;

    case WM_NOTIFY: {
      auto const* nm = reinterpret_cast<NMHDR const*>(lparam);
      if (nm && nm->hwndFrom == tab_ctrl && nm->code == TCN_SELCHANGE)
        switchConsoleTab(TabCtrl_GetCurSel(tab_ctrl));
      return 0;
    }

    case WM_COMMAND: {
      int const id = LOWORD(wparam);
      int const code = HIWORD(wparam);
      if (id == detail::IdBrowse && code == BN_CLICKED) {
        if (auto chosen = tt::win::openSkinFileDialog(console_hwnd))
          loadSkin(*chosen);
      } else if (id == detail::IdScaleCombo && code == CBN_SELCHANGE) {
        int const sel = static_cast<int>(SendMessageW(scale_combo, CB_GETCURSEL, 0, 0));
        float const scales[] = {0.0f, 1.0f, 1.25f, 1.5f, 2.0f, 3.0f};
        if (sel >= 0 && sel < 6)
          applyScaleToHosts(scales[sel]);
      } else if (id == detail::IdTextCombo && code == CBN_SELCHANGE) {
        int const sel = static_cast<int>(SendMessageW(text_combo, CB_GETCURSEL, 0, 0));
        if (sel == 0)
          applyTextModeToHosts(tt::render::SampleTextMode::Normal);
        else if (sel == 1)
          applyTextModeToHosts(tt::render::SampleTextMode::LongTitle);
        else if (sel == 2)
          applyTextModeToHosts(tt::render::SampleTextMode::CjkMixed);
      } else if (id == detail::IdChkHitBoxes && code == BN_CLICKED) {
        bool const checked = SendMessageW(chk_hitboxes, BM_GETCHECK, 0, 0) == BST_CHECKED;
        applyHitBoxesToHosts(checked);
      } else if (id >= detail::IdChkPlayer && id <= detail::IdChkDeskBar && code == BN_CLICKED) {
        tt::skin::SkinWindowKind const kmap[] = {
          tt::skin::SkinWindowKind::Player,
          tt::skin::SkinWindowKind::Playlist,
          tt::skin::SkinWindowKind::Lyric,
          tt::skin::SkinWindowKind::Equalizer,
          tt::skin::SkinWindowKind::Mini,
          tt::skin::SkinWindowKind::DesktopLyricBar
        };
        int const idx = id - detail::IdChkPlayer;
        bool const checked = SendMessageW(reinterpret_cast<HWND>(lparam), BM_GETCHECK, 0, 0) == BST_CHECKED;
        for (auto& h : hosts) {
          if (h->kind() == kmap[idx]) {
            h->setVisible(checked);
            break;
          }
        }
      }
      return 0;
    }

    case WM_DROPFILES: {
      HDROP const drop = reinterpret_cast<HDROP>(wparam);
      wchar_t path_buf[MAX_PATH]{};
      if (DragQueryFileW(drop, 0, path_buf, MAX_PATH) > 0)
        loadSkin(path_buf);
      DragFinish(drop);
      return 0;
    }

    case WM_DPICHANGED: {
      auto const* suggested = reinterpret_cast<RECT const*>(lparam);
      SetWindowPos(
          console_hwnd,
          nullptr,
          suggested->left,
          suggested->top,
          suggested->right - suggested->left,
          suggested->bottom - suggested->top,
          SWP_NOZORDER | SWP_NOACTIVATE);
      int const new_dpi = HIWORD(wparam);
      HFONT const next_font = detail::createUiFontForDpi(new_dpi);
      if (next_font) {
        HWND const all_ctrls[] = {
          tab_ctrl, label_skin, skin_path_edit, browse_btn, label_scale, scale_combo,
          label_text, text_combo, chk_hitboxes, label_windows, chk_player, chk_playlist,
          chk_lyric, chk_eq, chk_mini, chk_deskbar, diag_edit
        };
        for (HWND h : all_ctrls) {
          if (h)
            SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(next_font), TRUE);
        }
        if (ui_font)
          DeleteObject(ui_font);
        ui_font = next_font;
      }
      layoutConsoleChildren();
      return 0;
    }

    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN: {
      HDC const hdc = reinterpret_cast<HDC>(wparam);
      SetBkMode(hdc, TRANSPARENT);
      return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_WINDOW));
    }

    case WM_CLOSE:
      PostQuitMessage(0);
      return 0;
  }
  return DefWindowProcW(console_hwnd, msg, wparam, lparam);
}

} // namespace tt::viewer
