#pragma once

#include "app/hotkeys.hpp"
#include "audio/audio_types.hpp"
#include "visual/visual_types.hpp"

#include <array>
#include <filesystem>
#include <string>

namespace tt::app {

struct WindowPosConfig {
  bool valid = false;
  int x = 100;
  int y = 100;
  int width = 0;
  int height = 0;
};

struct DeskLrcProfile {
  std::uint32_t text = 0xFF0080FFU;
  std::uint32_t hilight = 0xFFFF8080U;
  std::uint32_t outline = 0xFF000000U;
};

struct PlayerConfig {
  std::wstring skin_path; // Empty or "<DEFAULT_SKIN>" uses built-in default skin
  bool mini_mode = false;
  bool show_playlist = true;
  bool show_equalizer = true;
  bool always_on_top = false;
  bool mini_always_on_top = true;
  bool countdown_time = false;
  bool follow_cursor = false;
  bool auto_switch_list = false;
  int alpha_percent = 100;
  int eq_profile = -1; // -1 = custom, 0 = default, 1..12 = builtin presets
  int balance = 0;     // -100..100, step 10 (independent of EQ enable)
  int surround = 0;    // 0..16, step 1 (independent of EQ enable)
  int playlist_left_width = 72;
  std::uint64_t last_playlist_id = 0;
  int last_track_index = -1;
  std::wstring font_family;  // Empty = use system default

  // General
  bool start_minimized = false;
  bool minimize_to_tray = false;
  bool close_to_tray = false;
  bool tips_on_open = false;
  bool show_hotkey_in_tips = false;
  bool menu_tips = true;
  bool menu_bar_playlist = false;
  bool snap_windows = true;
  int snap_px = 10;
  int ui_theme = 0;         // 0 = auto (follow system), 1 = light, 2 = dark
  int ui_scale_percent = 0; // 0 = follow system DPI, otherwise 100..400
  bool scroll_taskbar_title = true;
  bool title_slide_enabled = true;
  int title_slide_sec = 3;
  bool cmdline_clear_playlist = false;
  std::wstring cmdline_target_list;

  // Playback
  bool auto_play_on_start = false;
  bool resume_playback = false;
  bool stop_on_error = false;
  tt::audio::TimeUs last_position_us = 0;
  int track_interval_sec = 0; // 0..60 seconds between tracks on auto-advance
  int thread_priority = 2;    // 0=空闲, 1=低于普通, 2=普通, 3=高于普通, 4=最高, 5=实时
  int buffer_ms = 500;
  float playback_speed = 1.0f;
  int replay_gain_mode = 0; // 0 = off, 1 = track, 2 = album
  float replay_gain_preamp_db = 0.0f; // -96.0 .. +96.0 dB

  // Hotkeys
  bool global_hotkeys_enabled = false;
  std::vector<HotKeyBinding> hotkeys = defaultHotKeyBindings();

  // Visualization
  tt::visual::VisualMode visual_mode = tt::visual::VisualMode::Spectrum;
  int visual_fps = 30; // 10..60
  int spectrum_bars = 256;
  bool spectrum_peak_hold = true;
  int scope_samples = 512;
  float scope_line_width = 6.f;
  tt::visual::DreamLogicalPreset dream_logical_preset = tt::visual::DreamLogicalPreset::P960x540;

  // Playlist
  bool dblclick_play = true;
  bool enable_drag_drop = true;
  bool disable_delete_file = false;
  bool skip_invalid = true;
  bool item_tips = true;
  int read_info_mode = 0; // 0 = 显示, 1 = 添加, 2 = 从不
  bool save_tags = true;
  bool title_number = true;
  bool tag_format = true;
  std::wstring tag_title_format = L"%T - %A";
  std::wstring default_title_format = L"%F";
  std::wstring playlist_font_family;
  int playlist_font_size = 12; // 8..36
  int active_playlist_index = 0;
  int play_mode = 3; // 3 = Loop

  // Lyrics (M3)
  std::wstring lyric_font_family;
  int lyric_font_size = 14;
  int lyric_font_weight = 400;
  bool lyric_font_italic = false;
  std::uint32_t lyric_color_text = 0xFF80A6D5;
  std::uint32_t lyric_color_hilight = 0xFFFFFFFF;
  std::uint32_t lyric_color_bg = 0xFF1F314B;
  int lyric_line_space = 6;
  int lyric_align = 1; // 0 = left, 1 = center, 2 = right
  int lyric_fade_mode = 1; // 0 = none, 1 = 1/16, 2 = 1/8, 3 = 1/4
  bool lyric_fade_current = true;
  bool lyric_karaoke = true;
  bool lyric_transparent = false;
  bool lyric_trans_skin = false;
  bool lyric_auto_width = false;
  bool lyric_drag_seek = true;
  bool lyric_save_compress = false;
  int lyric_save_modified = 0; // 0 = 提示, 1 = 总是, 2 = 从不
  bool show_lyrics = true;
  bool lyric_topmost = false;
  WindowPosConfig lyric_pos;
  bool mini_show_lyrics = false;
  WindowPosConfig mini_lyric_pos;
  std::wstring lyric_search_dirs;
  int lyric_encoding = 0; // 0 = auto
  bool lyric_auto_load = true;
  bool lyric_trim_spaces = true;
  bool lyric_dont_load_tag = false;
  bool lyric_auto_visible = false;

  std::wstring desklrc_font_family;
  int desklrc_font_size = 28;
  int desklrc_font_weight = 700;
  bool desklrc_font_italic = false;
  std::uint32_t desklrc_color_text = 0xFF99CCFF;
  std::uint32_t desklrc_color_hilight = 0xFFFFFF66;
  std::uint32_t desklrc_color_outline = 0xFF000000;
  std::uint32_t desklrc_color_bg = 0xFF000000;
  int desklrc_align = 3; // 0 = center, 1 = left, 2 = right, 3 = split two-line
  int desklrc_text_alpha = 255; // 0..255 (255 = opaque)
  int desklrc_bg_alpha = 50;    // 0..255 (0 = transparent)
  bool desklrc_karaoke = true;
  bool desklrc_auto_width = false;
  bool desklrc_unlock_on_close = true;
  bool desklrc_outline = true;
  bool desklrc_shadow = true;
  bool desklrc_smooth = true;
  bool desklrc_show_bg = false;
  bool desklrc_two_lines = true;
  bool desklrc_mode = false;
  bool desklrc_locked = false;
  bool desklrc_topmost = true;
  bool desklrc_bg_passthrough = false;
  std::array<DeskLrcProfile, 3> desklrc_profiles = {{
      {0xFF0080FFU, 0xFFFF8080U, 0xFF000000U}, // 千千物语
      {0xFF25980AU, 0xFFFDE800U, 0xFF000000U}, // 盛夏果实
      {0xFF5E10DFU, 0xFFFFCEDFU, 0xFF000000U}, // 桃之夭夭
  }};
  WindowPosConfig desklrc_pos;

  // Lyrics Search (WinHTTP skeleton)
  bool lyric_search_auto = false;
  bool lyric_search_save_to_song_dir = true;

  // Fullscreen Display (M3.4)
  bool fs_unified = false;
  int fs_edit_visual_type = 1; // 1 = 梦幻星空, 2 = 频谱分析, 3 = 示波显示, 4 = 专辑封面
  // Index 0 = 统一, 1 = 梦幻星空, 2 = 频谱分析, 3 = 示波显示, 4 = 专辑封面
  std::array<int, 5> fs_pos_relation = {0, 4, 1, 1, 4}; // 0=重叠, 1=上, 2=下, 3=左, 4=右
  std::array<int, 5> fs_lyric_percent = {100, 30, 70, 70, 30};
  int fs_lyric_scroll_mode = 0; // 0=垂直滚动 (fixed)
  int fs_lyric_font_size = 26;
  int fs_lyric_align = 1; // 0=左, 1=居中, 2=右
  int fs_lyric_fade_mode = 1; // 0=无, 1=1/16, 2=1/8, 3=1/4
  int fs_lyric_line_space = 6;
  bool fs_lyric_fade_current = true;
  bool fs_lyric_karaoke = true;
  bool fs_lyric_transparent = false;
  bool fs_lyric_auto_font = true;
  std::uint32_t fs_lyric_color_text = 0xFF80A6D5U;
  std::uint32_t fs_lyric_color_hilight = 0xFFFFFFFFU;
  std::uint32_t fs_lyric_color_bg = 0xFF000000U;
  std::wstring fs_lyric_font_family;
  int fs_render_scale_percent = 100; // 20..100
  int fs_display_mode = 1; // 0 = 全屏, 1 = 窗口

  float volume = 0.8f;
  bool muted = false;
  tt::audio::OutputMode output_mode = tt::audio::OutputMode::Shared;
  tt::audio::ChannelMixOptions mix_opts;
  std::wstring output_device_uid;
  int mp3_read_priority = 0; // 0 = APEv2 > ID3v2, 1 = ID3v2 > APEv2
  tt::audio::EqSettings eq;

  WindowPosConfig player_pos;
  WindowPosConfig mini_pos;
  WindowPosConfig playlist_pos;
  WindowPosConfig eq_pos;

  bool loadFromXml(std::filesystem::path const& path);
  bool saveToXml(std::filesystem::path const& path) const;
};

} // namespace tt::app
