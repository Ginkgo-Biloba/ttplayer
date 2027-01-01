#pragma once

#include "app/desktop_lyrics_window.hpp"
#include "app/dialogs.hpp"
#include "app/fullscreen_window.hpp"
#include "app/lyric_editor.hpp"
#include "app/lyric_view.hpp"
#include "app/menu_icons.hpp"
#include "app/player_config.hpp"
#include "app/playlist_view.hpp"
#include "app/skin_host.hpp"
#include "audio/bass_engine.hpp"
#include "lyrics/lrc_parser.hpp"
#include "playlist/playlist_model.hpp"
#include "render/d2d_context.hpp"
#include "render/skin_renderer.hpp"
#include "skin/skin_model.hpp"
#include "visual/fullscreen_layout.hpp"
#include "visual/spectrum_analyzer.hpp"

#include <windows.h>

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

namespace tt::app {

class PlayerApp final : public ISkinHostDelegate, public IFullscreenDelegate {
public:
  PlayerApp() = default;
  ~PlayerApp() override;

  int run(HINSTANCE instance_in, std::vector<std::filesystem::path> const& startup_files);

private:
  // ISkinHostDelegate
  void onSkinCommand(
      tt::core::CommandId cmd,
      std::wstring const& tag,
      float value,
      bool is_preview,
      SkinHost* sender) override;
  void onSkinContextMenu(POINT screen_pt, SkinHost* sender) override;
  void onSkinDropFiles(std::vector<std::filesystem::path> const& paths, SkinHost* sender, bool is_external_open = false) override;
  void onLedClick() override;
  void onMainInfoDoubleClick() override;
  void onMainBlankDoubleClick() override;
  void onPowerSuspend() override;
  void onPowerResume() override;
  void onMainWindowActivated() override;
  void onVisualClick() override { cycleVisualMode(); }
  void onMainWindowClose() override;
  void onAuxiliaryWindowClose(tt::skin::SkinWindowKind kind) override;
  void onTimer(UINT_PTR timer_id) override;
  void onTrayIconEvent(LPARAM lparam) override { handleTrayNotification(lparam); }
  void onPlaylistToolbarClick(int button_index, RECT button_screen_rect) override;
  std::wstring getSkinTooltipText(std::wstring_view tag) override;
  std::wstring getPlaylistRowTooltipText(int index) override;
  std::vector<SkinHost*> const& getSkinSiblings() override;
  bool isInPlaylistLeftPane(tt::core::PointI pt, tt::core::RectI const& list_bounds) override;
  void onPlaylistPaneFocus(bool left_pane) override;
  int hitTestPlaylistList(tt::core::PointI pt, tt::core::RectI const& list_bounds) override;
  void onPlaylistListClick(int list_index) override;
  int hitTestPlaylistRow(tt::core::PointI pt, tt::core::RectI const& list_bounds) override;
  void onPlaylistRowClick(int index, bool ctrl, bool shift) override;
  void onPlaylistRowDoubleClick(int index) override;
  void onPlaylistWheel(int delta_y, int view_height) override;
  void onPlaylistScrollToRatio(float ratio_0_to_1, int view_height) override;
  bool isPlaylistRowSelected(int index) override;
  bool isOnPlaylistSplitter(tt::core::PointI pt, tt::core::RectI const& list_bounds) override;
  void onPlaylistSplitterDrag(int new_left_width, int total_list_width) override;
  void onPlaylistTrackDragMove(tt::core::PointI pt, tt::core::RectI const& list_bounds) override;
  void onPlaylistTrackDragDrop(tt::core::PointI pt, tt::core::RectI const& list_bounds) override;
  void onPlaylistTypeChar(wchar_t ch, int view_height) override;
  void onPlaylistKeyDown(UINT vk, bool ctrl, bool shift, int view_height) override;
  bool onLyricDragBegin(int logical_x, int logical_y) override;
  void onLyricDragMove(int logical_x, int logical_y) override;
  void onLyricDragEnd() override;
  void onLyricDragCancel() override;
  bool loadSkin(std::filesystem::path const& path);
  bool loadDefaultSkin();
  void applySkinModel(tt::skin::SkinModel model_in, std::wstring const& skin_label);
  void layoutDefaultWindowPositions();
  void syncConfigFromWindows();

  void playTrackAt(std::uint64_t playlist_id, int index, bool is_auto_switch = false);
  int resolveConfiguredDeviceId() const;
  void reopenAudioOutputAndResume(bool reselect_device);
  void playPauseToggle();
  void stopPlayback();
  void playNext(bool auto_advance);
  void playPrev();
  void openFilesDialog(bool replace_playlist);
  void openFolderDialog();
  void handleDroppedPaths(std::vector<std::filesystem::path> const& paths, bool auto_play = false);
  void handleCmdlineFiles(std::vector<std::filesystem::path> const& paths);

  void handleControlCommand(
      tt::core::CommandId cmd,
      std::wstring const& tag,
      float value,
      bool is_preview,
      SkinHost* sender);

  bool dispatchAppMessage(MSG const& msg);
  void updateLiveState();
  void enterFullscreen(tt::visual::FullscreenMode mode);
  void exitFullscreen();
  void syncFullscreenPanels(bool hide_panels, bool restore_focus = false);
  void toggleFullscreenLyricOption(UINT cmd);
  void onSkinEscapeKey() override;
  void onGlobalHotKey(int hotkey_id) override;
  void onSkinWindowMovedOrSized(SkinHost* sender) override;
  void onSystemThemeChanged() override;
  std::wstring getMenuCommandTip(UINT cmd_id) override;
  std::wstring formatLabelWithHotKey(wchar_t const* label, int hotkey_command) const;
  void enterLyricEditor();
  void syncLyricEditorBounds();
  void registerGlobalHotKeys(bool report_failures = false);
  void unregisterGlobalHotKeys();
  bool executeHotKeyCommand(int command);
  bool tryDispatchLocalHotKey(MSG const& msg);
  void renderFullscreen();
  void showFullscreenContextMenu(POINT screen_pt);
  void onFullscreenExitRequest() override { exitFullscreen(); }
  void onFullscreenContextMenu(POINT screen_pt) override { showFullscreenContextMenu(screen_pt); }
  void onFullscreenPaintRequest() override { renderFullscreen(); }
  void onFullscreenCycleVisual() override { cycleVisualMode(); }
  void onFullscreenTimerTick() override { updateLiveState(); }
  void onFullscreenLyricSeek(std::int64_t target_pos_us) override;
  void cycleVisualMode();
  void showContextMenu(POINT screen_pt, SkinHost* sender, HWND owner_override = nullptr);
  void startProbeWorker();
  void stopProbeWorker();
  void queueVisibleTrackProbes();
  void applyProbedResults();
  void addTrayIcon();
  void removeTrayIcon();
  void handleTrayNotification(LPARAM lparam);

  std::filesystem::path exeDirectory() const;
  std::vector<std::filesystem::path> discoverSkinFiles() const;
  void updateEqSlidersFromConfig();
  void applyEqPreset(int profile_idx);
  void applyAlphaPercent(int percent);
  void applyTopmostForCurrentMode();
  void scrollToActivePlaylistLastTrack();
  void applyFontSettings();
  void syncPlaylistTitleFormat();
  void deleteSelectedFilesPhysically(HWND owner);
  void openOptionsDialog(HWND owner, int initial_page = 1);
  void applyDesktopLyricsConfig();
  void applyWindowLyricsState();
  void reloadCurrentLyrics();
  void showLyricContextMenu(POINT screen_pt);
  void adjustLyricsTiming(LyricAdjustScope scope, std::int64_t delta_us);
  bool executePlaylistFind(PlaylistFindQuery const& q, bool select_all);
  void executePlaylistSort(UINT sort_cmd);
  void importPlaylistFiles(HWND owner);
  void promptAdjustAllLyrics(HWND owner);
  void raiseVisibleSiblings();
  void syncPlaylistScrollState();
  void switchActivePlaylist(std::uint64_t new_id);
  void setPlayMode(tt::playlist::PlayMode mode);

  static std::wstring playModeToTag(tt::playlist::PlayMode mode);

  HINSTANCE instance = nullptr;
  tt::render::GraphicsContext gfx;
  tt::audio::BassEngine audio;
  tt::playlist::PlaylistManager playlists;
  PlaylistView playlist_view;
  PlayerConfig config;
  MenuIconCache menu_icons;

  tt::skin::SkinArchive default_skin_archive;
  tt::skin::SkinModel current_skin;
  tt::render::SkinBitmapSet skin_bitmaps;
  std::wstring current_skin_label;

  SkinHost player_win;
  SkinHost mini_win;
  SkinHost playlist_win;
  SkinHost eq_win;
  SkinHost lyric_win;
  std::vector<SkinHost*> all_windows;
  LyricView lyric_view;

  std::uint64_t active_audio_gen = 0;
  std::optional<std::chrono::steady_clock::time_point> pending_next_at;
  std::wstring current_track_title;
  std::wstring current_taskbar_title;
  std::wstring current_track_status;
  int current_track_channels = 0;
  tt::visual::VisualMode visual_mode = tt::visual::VisualMode::Spectrum;
  std::vector<std::wstring> info_items;
  size_t info_item_index = 0;
  int info_hold_ticks = 0;
  float info_vertical_offset = 0.0f;
  tt::audio::TimeUs current_duration_us = 0;
  tt::audio::TimeUs pending_resume_pos_us = 0;
  int consecutive_audio_errors = 0;
  std::vector<float> spectrum_bins;
  std::vector<float> waveform_samples;
  tt::visual::SpectrumAnalyzer spectrum_analyzer;
  ULONGLONG last_visual_tick_ms = 0;
  float last_visual_dt_sec = 0.033f;
  bool last_is_playing = false;
  bool last_is_paused = false;
  FullscreenWindow fullscreen_win;
  DesktopLyricsWindow desktop_lyrics_win;
  LyricEditorOverlay lyric_editor;
  tt::lyrics::Lyrics current_lyrics;
  std::filesystem::path current_lyric_file_path;
  bool current_lyrics_modified = false;
  std::int64_t current_lyric_advance_us = 0;
  tt::visual::FullscreenMode fullscreen_mode = tt::visual::FullscreenMode::None;
  bool fs_panels_hidden = false;
  bool fs_saved_mini = false;
  bool fs_saved_player_vis = false;
  bool fs_saved_playlist_vis = false;
  bool fs_saved_eq_vis = false;
  bool fs_saved_lyric_vis = false;
  bool fs_saved_desklrc_vis = false;
  bool applying_lyric_state = false;
  std::wstring type_ahead_buf;
  ULONGLONG type_ahead_tick = 0;
  PlaylistFindQuery playlist_find_query;
  UINT playlist_last_sort_cmd = 0;
  bool playlist_sort_ascending = true;
  bool playlist_list_sort_ascending = true;
  int taskbar_scroll_ticks = 0;
  size_t taskbar_scroll_offset = 0;
  std::wstring last_taskbar_title;
  bool tray_added = false;
  UINT taskbar_created_msg = 0;
  std::vector<int> registered_hotkey_ids;

  struct ProbeTask {
    std::uint64_t playlist_id = 0;
    std::uint64_t track_id = 0;
    std::filesystem::path file;
  };
  struct ProbeResult {
    std::uint64_t playlist_id = 0;
    std::uint64_t track_id = 0;
    bool ok = false;
    std::uint64_t file_mtime = 0;
    tt::audio::TrackMetadata meta;
  };
  std::mutex probe_mutex;
  std::condition_variable probe_cv;
  std::deque<ProbeTask> probe_queue;
  std::deque<ProbeResult> probe_results;
  std::unordered_set<std::uint64_t> probe_inflight_ids;
  bool probe_stop = false;
  std::thread probe_thread;

  static constexpr UINT kMsgTrackEnded = WM_APP + 201;
  static constexpr UINT kMsgAudioError = WM_APP + 202;
  static constexpr UINT kMsgTrackProbed = WM_APP + 203;
  static constexpr UINT_PTR kTimerId = 1;
};

} // namespace tt::app
