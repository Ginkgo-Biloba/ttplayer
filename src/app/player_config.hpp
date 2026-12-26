#pragma once

#include "audio/audio_types.hpp"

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
  int ui_scale_percent = 0; // 0 = follow system DPI, otherwise 100..400
  bool scroll_taskbar_title = true;
  bool title_slide_enabled = true;
  int title_slide_sec = 3;
  bool cmdline_clear_playlist = false;
  std::wstring cmdline_target_list;

  // Playback
  bool auto_play_on_start = false;
  bool fade_on_switch = false;
  int fade_ms = 300;
  int buffer_ms = 500;
  float playback_speed = 1.0f;
  int replay_gain_mode = 0; // 0 = off, 1 = track, 2 = album
  float replay_gain_preamp_db = 0.0f;

  // Hotkeys
  bool global_hotkeys_enabled = false;

  // Visualization
  int spectrum_bars = 24;
  bool spectrum_peak_hold = true;

  // Playlist
  bool dblclick_play = true;
  bool skip_invalid = true;

  // Lyrics (M3)
  std::wstring lyric_font_family;
  int lyric_font_size = 14;
  std::uint32_t lyric_color_text = 0xFF80A6D5;
  std::uint32_t lyric_color_hilight = 0xFFFFFFFF;
  std::uint32_t lyric_color_bg = 0xFF1F314B;
  int lyric_line_space = 6;
  int lyric_align = 1; // 0 = left, 1 = center, 2 = right
  bool lyric_karaoke = true;
  std::wstring lyric_search_dirs;
  int lyric_encoding = 0; // 0 = auto

  std::wstring desklrc_font_family;
  int desklrc_font_size = 28;
  std::uint32_t desklrc_color_text = 0xFF99CCFF;
  std::uint32_t desklrc_color_hilight = 0xFFFFFF66;
  bool desklrc_outline = true;
  bool desklrc_two_lines = true;
  bool desklrc_locked = false;

  // Lyrics Search (WinHTTP skeleton)
  bool lyric_search_auto = false;
  bool lyric_search_save_to_song_dir = true;

  // Fullscreen Starfield (M3.4)
  int starfield_fps = 60;
  bool starfield_show_lyric = true;

  float volume = 0.8f;
  bool muted = false;
  tt::audio::OutputMode output_mode = tt::audio::OutputMode::Shared;
  int output_device_id = -1;
  tt::audio::EqSettings eq;

  WindowPosConfig player_pos;
  WindowPosConfig mini_pos;
  WindowPosConfig playlist_pos;
  WindowPosConfig eq_pos;

  bool loadFromXml(std::filesystem::path const& path);
  bool saveToXml(std::filesystem::path const& path) const;
};

} // namespace tt::app
