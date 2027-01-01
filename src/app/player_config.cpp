#include "app/player_config.hpp"
#include "core/fonts.hpp"
#include "core/text.hpp"

#include <pugixml.hpp>
#include <windows.h>

#include <algorithm>
#include <fstream>

namespace tt::app {

namespace detail {

void saveWindowPos(pugi::xml_node parent, char const* name, WindowPosConfig const& pos)
{
  auto node = parent.append_child(name);
  node.append_attribute("valid") = pos.valid;
  node.append_attribute("x") = pos.x;
  node.append_attribute("y") = pos.y;
  if (pos.width > 0)
    node.append_attribute("width") = pos.width;
  if (pos.height > 0)
    node.append_attribute("height") = pos.height;
}

void loadWindowPos(pugi::xml_node parent, char const* name, WindowPosConfig& pos)
{
  if (auto node = parent.child(name))
  {
    pos.valid = node.attribute("valid").as_bool(false);
    pos.x = node.attribute("x").as_int(100);
    pos.y = node.attribute("y").as_int(100);
    pos.width = node.attribute("width").as_int(0);
    pos.height = node.attribute("height").as_int(0);
  }
}

} // namespace detail

bool PlayerConfig::loadFromXml(std::filesystem::path const& path)
{
  std::error_code ec;
  if (!std::filesystem::exists(path, ec))
    return false;

  std::ifstream ifs(path, std::ios::binary);
  if (!ifs.is_open())
    return false;

  pugi::xml_document doc;
  if (!doc.load(ifs))
    return false;

  auto root = doc.child("ttplayer_config");
  if (!root)
  {
    // Compatible fallback: import shared keys from original TTPlayer 5.x <ttplayer> XML
    if (auto legacy = doc.child("ttplayer"))
    {
      if (auto p = legacy.child("Player"))
      {
        mini_mode = p.attribute("MiniMode").as_int(0) != 0;
        show_playlist = p.attribute("PlayListVisible").as_int(1) != 0;
        show_equalizer = p.attribute("EqualizerVisible").as_int(0) != 0;
        always_on_top = p.attribute("TopMost").as_int(0) != 0;
        mini_always_on_top = p.attribute("TopMost2").as_int(1) != 0;
        follow_cursor = p.attribute("PlayFollowCursor").as_int(0) != 0;
        auto_switch_list = p.attribute("AutoSwitchList").as_int(0) != 0;
        muted = p.attribute("Mute").as_int(0) != 0;
        volume = std::clamp(p.attribute("Volume").as_float(80.0f) / 100.0f, 0.0f, 1.0f);
        countdown_time = p.attribute("ShowElapsedTime").as_int(1) == 0;
        active_playlist_index = std::max(0, p.attribute("ActiveList").as_int(0));
        play_mode = std::clamp(p.attribute("PlayMode").as_int(3), 0, 4);
      }
      if (auto g = legacy.child("General"))
      {
        start_minimized = g.attribute("StartupMinimize").as_int(0) != 0;
        minimize_to_tray = g.attribute("TrayIcon").as_int(0) != 0;
        show_hotkey_in_tips = g.attribute("ShowHotKeyInTips").as_int(0) != 0;
        tips_on_open = g.attribute("TipsOnOpen").as_int(0) != 0;
        menu_tips = g.attribute("MenuTips").as_int(1) != 0;
        scroll_taskbar_title = g.attribute("ScrollTitle").as_int(1) != 0;
        int const snap_raw = g.attribute("Snap_Windows").as_int(65546);
        snap_windows = (snap_raw & 0x10000) != 0;
        snap_px = std::clamp(snap_raw & 0xFFFF, 0, 50);
        int const slide_raw = g.attribute("TitleSlideInterval").as_int(65541);
        title_slide_enabled = (slide_raw & 0x10000) != 0;
        title_slide_sec = std::clamp(slide_raw & 0xFFFF, 1, 60);
      }
      if (auto pl = legacy.child("Playlist"))
      {
        enable_drag_drop = pl.attribute("EnableDragDrop").as_int(1) != 0;
        disable_delete_file = pl.attribute("DisableDelFile").as_int(0) != 0;
        skip_invalid = pl.attribute("IgnoreBadFiles").as_int(1) != 0;
        item_tips = pl.attribute("ItemTips").as_int(1) != 0;
        read_info_mode = std::clamp(pl.attribute("ReadInfoMode").as_int(0), 0, 2);
        save_tags = pl.attribute("SaveTags").as_int(1) != 0;
        title_number = pl.attribute("TitleNumber").as_int(1) != 0;
        tag_format = pl.attribute("TagFormat").as_int(1) != 0;
        std::wstring const tf = tt::core::utf8ToWide(pl.attribute("TagTitleFormat").as_string());
        if (!tf.empty())
          tag_title_format = tf;
        std::wstring const df = tt::core::utf8ToWide(pl.attribute("DefTitleFormat").as_string());
        if (!df.empty())
          default_title_format = df;
      }
      return true;
    }
    return false;
  }

  if (auto ui = root.child("ui"))
  {
    skin_path = tt::core::utf8ToWide(ui.attribute("skin_path").as_string());
    mini_mode = ui.attribute("mini_mode").as_bool(false);
    show_playlist = ui.attribute("show_playlist").as_bool(true);
    show_equalizer = ui.attribute("show_equalizer").as_bool(true);
    always_on_top = ui.attribute("always_on_top").as_bool(false);
    mini_always_on_top = ui.attribute("mini_always_on_top").as_bool(true);
    countdown_time = ui.attribute("countdown_time").as_bool(false);
    follow_cursor = ui.attribute("follow_cursor").as_bool(false);
    auto_switch_list = ui.attribute("auto_switch_list").as_bool(false);
    alpha_percent = std::clamp(ui.attribute("alpha_percent").as_int(100), 30, 100);
    playlist_left_width = std::max(42, ui.attribute("playlist_left_width").as_int(72));
    last_playlist_id = ui.attribute("last_playlist_id").as_ullong(0);
    last_track_index = ui.attribute("last_track_index").as_int(-1);
    font_family = tt::core::normalizeFontFamilyList(tt::core::utf8ToWide(ui.attribute("font_family").as_string()));
    start_minimized = ui.attribute("start_minimized").as_bool(false);
    minimize_to_tray = ui.attribute("minimize_to_tray").as_bool(false);
    close_to_tray = ui.attribute("close_to_tray").as_bool(false);
    tips_on_open = ui.attribute("tips_on_open").as_bool(false);
    show_hotkey_in_tips = ui.attribute("show_hotkey_in_tips").as_bool(false);
    menu_tips = ui.attribute("menu_tips").as_bool(true);
    menu_bar_playlist = ui.attribute("menu_bar_playlist").as_bool(false);
    snap_windows = ui.attribute("snap_windows").as_bool(true);
    snap_px = std::clamp(ui.attribute("snap_px").as_int(10), 0, 50);
    ui_theme = std::clamp(ui.attribute("ui_theme").as_int(0), 0, 2);
    ui_scale_percent = std::clamp(ui.attribute("ui_scale_percent").as_int(0), 0, 400);
    scroll_taskbar_title = ui.attribute("scroll_taskbar_title").as_bool(true);
    title_slide_enabled = ui.attribute("title_slide_enabled").as_bool(true);
    title_slide_sec = std::clamp(ui.attribute("title_slide_sec").as_int(3), 1, 60);
    cmdline_clear_playlist = ui.attribute("cmdline_clear_playlist").as_bool(false);
    cmdline_target_list = tt::core::utf8ToWide(ui.attribute("cmdline_target_list").as_string());
    dblclick_play = ui.attribute("dblclick_play").as_bool(true);
    enable_drag_drop = ui.attribute("enable_drag_drop").as_bool(true);
    disable_delete_file = ui.attribute("disable_delete_file").as_bool(false);
    skip_invalid = ui.attribute("skip_invalid").as_bool(true);
    item_tips = ui.attribute("item_tips").as_bool(true);
    read_info_mode = std::clamp(ui.attribute("read_info_mode").as_int(0), 0, 2);
    save_tags = true;
    title_number = ui.attribute("title_number").as_bool(true);
    tag_format = ui.attribute("tag_format").as_bool(true);
    if (auto a = ui.attribute("tag_title_format"))
      tag_title_format = tt::core::utf8ToWide(a.as_string("%A - %T"));
    if (auto a = ui.attribute("default_title_format"))
      default_title_format = tt::core::utf8ToWide(a.as_string("%F"));
    playlist_font_family = tt::core::normalizeFontFamilyList(tt::core::utf8ToWide(ui.attribute("playlist_font_family").as_string()));
    playlist_font_size = std::clamp(ui.attribute("playlist_font_size").as_int(12), 8, 36);
    active_playlist_index = std::max(0, ui.attribute("active_playlist_index").as_int(0));
    play_mode = std::clamp(ui.attribute("play_mode").as_int(3), 0, 4);
    if (auto attr = root.child("hotkeys").attribute("global"))
      global_hotkeys_enabled = attr.as_bool(false);
    else
      global_hotkeys_enabled = ui.attribute("global_hotkeys_enabled").as_bool(false);
    detail::loadWindowPos(ui, "player_pos", player_pos);
    detail::loadWindowPos(ui, "mini_pos", mini_pos);
    detail::loadWindowPos(ui, "playlist_pos", playlist_pos);
    detail::loadWindowPos(ui, "eq_pos", eq_pos);
  }

  if (auto audio = root.child("audio"))
  {
    volume = std::clamp(audio.attribute("volume").as_float(0.8f), 0.0f, 1.0f);
    muted = audio.attribute("muted").as_bool(false);
    int const m = audio.attribute("output_mode").as_int(0);
    output_mode = (m == 1) ? tt::audio::OutputMode::WasapiExclusive : tt::audio::OutputMode::Shared;
    int const oc = std::clamp(audio.attribute("output_channels").as_int(0), 0, 2);
    mix_opts.channels = static_cast<tt::audio::OutputChannels>(oc);
    mix_opts.normalize_matrix = audio.attribute("normalize_matrix").as_bool(false);
    mix_opts.resample_rate = std::max(0, audio.attribute("resample_rate").as_int(0));
    mix_opts.resample_quality = std::clamp(audio.attribute("resample_quality").as_int(2), 0, 4);
    output_device_uid = tt::core::utf8ToWide(audio.attribute("output_device_uid").as_string(""));
    mp3_read_priority = std::clamp(audio.attribute("mp3_read_priority").as_int(0), 0, 1);
    auto_play_on_start = audio.attribute("auto_play_on_start").as_bool(false);
    resume_playback = audio.attribute("resume_playback").as_bool(false);
    stop_on_error = audio.attribute("stop_on_error").as_bool(false);
    last_position_us = static_cast<tt::audio::TimeUs>(std::max<long long>(0LL, audio.attribute("last_position_us").as_llong(0LL)));
    track_interval_sec = std::clamp(audio.attribute("track_interval_sec").as_int(0), 0, 60);
    thread_priority = std::clamp(audio.attribute("thread_priority").as_int(2), 0, 5);
    buffer_ms = std::clamp(audio.attribute("buffer_ms").as_int(500), 100, 5000);
    playback_speed = std::clamp(audio.attribute("playback_speed").as_float(1.0f), 0.25f, 4.0f);
    replay_gain_mode = std::clamp(audio.attribute("replay_gain_mode").as_int(0), 0, 2);
    replay_gain_preamp_db = std::clamp(audio.attribute("replay_gain_preamp_db").as_float(0.0f), -96.0f, 96.0f);
  }

  if (auto vis = root.child("visual"))
  {
    visual_mode = static_cast<tt::visual::VisualMode>(std::clamp(vis.attribute("visual_mode").as_int(2), 0, 4));
    visual_fps = std::clamp(vis.attribute("visual_fps").as_int(30), 10, 60);
    spectrum_bars = std::clamp(vis.attribute("spectrum_bars").as_int(256), 128, 512);
    spectrum_peak_hold = vis.attribute("spectrum_peak_hold").as_bool(true);
    scope_samples = std::clamp(vis.attribute("scope_samples").as_int(512), 384, 1024);
    scope_line_width = std::clamp(vis.attribute("scope_line_width").as_float(4.0f), 0.5f, 16.0f);
    dream_logical_preset = static_cast<tt::visual::DreamLogicalPreset>(
        std::clamp(vis.attribute("dream_logical_preset").as_int(static_cast<int>(dream_logical_preset)),
                   0, static_cast<int>(tt::visual::DreamLogicalPresetLen) - 1));
    if (auto attr = vis.attribute("render_scale_percent"))
      fs_render_scale_percent = std::clamp(attr.as_int(100), 5, 100);
  }

  if (auto fs = root.child("fullscreen"))
  {
    fs_unified = fs.attribute("unified").as_bool(true);
    fs_edit_visual_type = std::clamp(fs.attribute("edit_visual_type").as_int(1), 1, 4);
    constexpr std::array<char const*, 5> kRelAttrs = {"rel_all", "rel_star", "rel_spec", "rel_wave", "rel_album"};
    constexpr std::array<char const*, 5> kPctAttrs = {"pct_all", "pct_star", "pct_spec", "pct_wave", "pct_album"};
    for (size_t i = 0; i < 5; ++i)
    {
      fs_pos_relation[i] = std::clamp(fs.attribute(kRelAttrs[i]).as_int(0), 0, 4);
      fs_lyric_percent[i] = std::clamp(fs.attribute(kPctAttrs[i]).as_int(100), 10, 100);
    }
    fs_lyric_scroll_mode = 0;
    fs_lyric_font_size = std::clamp(fs.attribute("lyric_font_size").as_int(28), 12, 96);
    fs_lyric_align = std::clamp(fs.attribute("lyric_align").as_int(1), 0, 2);
    fs_lyric_fade_mode = std::clamp(fs.attribute("lyric_fade_mode").as_int(1), 0, 3);
    fs_lyric_line_space = std::clamp(fs.attribute("lyric_line_space").as_int(6), 0, 64);
    fs_lyric_fade_current = fs.attribute("lyric_fade_current").as_bool(true);
    fs_lyric_karaoke = fs.attribute("lyric_karaoke").as_bool(true);
    fs_lyric_transparent = fs.attribute("lyric_transparent").as_bool(false);
    fs_lyric_auto_font = fs.attribute("lyric_auto_font").as_bool(true);
    fs_lyric_color_text = static_cast<std::uint32_t>(fs.attribute("lyric_color_text").as_uint(0xFF80A6D5U));
    fs_lyric_color_hilight = static_cast<std::uint32_t>(fs.attribute("lyric_color_hilight").as_uint(0xFFFFFFFFU));
    fs_lyric_color_bg = static_cast<std::uint32_t>(fs.attribute("lyric_color_bg").as_uint(0xFF000000U));
    fs_lyric_font_family = tt::core::normalizeFontFamilyList(tt::core::utf8ToWide(fs.attribute("lyric_font_family").as_string()));
    if (!root.child("visual").attribute("render_scale_percent"))
      fs_render_scale_percent = std::clamp(fs.attribute("render_scale_percent").as_int(100), 5, 100);
    fs_display_mode = std::clamp(fs.attribute("display_mode").as_int(0), 0, 1);
  }

  if (auto lrc = root.child("lyrics"))
  {
    lyric_font_family = tt::core::normalizeFontFamilyList(tt::core::utf8ToWide(lrc.attribute("font_family").as_string()));
    lyric_font_size = std::clamp(lrc.attribute("font_size").as_int(14), 8, 48);
    lyric_font_weight = std::clamp(lrc.attribute("font_weight").as_int(400), 100, 900);
    lyric_font_italic = lrc.attribute("font_italic").as_bool(false);
    lyric_color_text = lrc.attribute("color_text").as_uint(0xFF80A6D5);
    lyric_color_hilight = lrc.attribute("color_hilight").as_uint(0xFFFFFFFF);
    lyric_color_bg = lrc.attribute("color_bg").as_uint(0xFF1F314B);
    lyric_line_space = std::clamp(lrc.attribute("line_space").as_int(6), 0, 32);
    lyric_align = std::clamp(lrc.attribute("align").as_int(1), 0, 2);
    lyric_fade_mode = std::clamp(lrc.attribute("fade_mode").as_int(1), 0, 3);
    lyric_fade_current = lrc.attribute("fade_current").as_bool(true);
    lyric_karaoke = lrc.attribute("karaoke").as_bool(true);
    lyric_transparent = lrc.attribute("transparent").as_bool(false);
    lyric_trans_skin = lrc.attribute("trans_skin").as_bool(false);
    lyric_auto_width = lrc.attribute("auto_width").as_bool(false);
    lyric_drag_seek = lrc.attribute("drag_seek").as_bool(true);
    lyric_save_compress = lrc.attribute("save_compress").as_bool(false);
    lyric_save_modified = std::clamp(lrc.attribute("save_modified").as_int(0), 0, 2);
    show_lyrics = lrc.attribute("show_lyrics").as_bool(true);
    lyric_topmost = lrc.attribute("topmost").as_bool(false);
    detail::loadWindowPos(lrc, "win_pos", lyric_pos);
    lyric_search_dirs = tt::core::utf8ToWide(lrc.attribute("search_dirs").as_string());
    lyric_encoding = std::clamp(lrc.attribute("encoding").as_int(0), 0, 5);
    lyric_auto_load = lrc.attribute("auto_load").as_bool(true);
    lyric_trim_spaces = lrc.attribute("trim_spaces").as_bool(true);
    lyric_dont_load_tag = lrc.attribute("dont_load_tag").as_bool(false);
    lyric_auto_visible = lrc.attribute("auto_visible").as_bool(false);

    desklrc_font_family = tt::core::normalizeFontFamilyList(tt::core::utf8ToWide(lrc.attribute("desk_font_family").as_string()));
    desklrc_font_size = std::clamp(lrc.attribute("desk_font_size").as_int(28), 12, 72);
    desklrc_font_weight = std::clamp(lrc.attribute("desk_font_weight").as_int(700), 100, 900);
    desklrc_font_italic = lrc.attribute("desk_font_italic").as_bool(false);
    desklrc_color_text = lrc.attribute("desk_color_text").as_uint(0xFF99CCFF);
    desklrc_color_hilight = lrc.attribute("desk_color_hilight").as_uint(0xFFFFFF66);
    desklrc_color_outline = lrc.attribute("desk_color_outline").as_uint(0xFF000000);
    desklrc_color_bg = lrc.attribute("desk_color_bg").as_uint(0xFF000000);
    desklrc_align = std::clamp(lrc.attribute("desk_align").as_int(3), 0, 3);
    desklrc_text_alpha = std::clamp(lrc.attribute("desk_text_alpha").as_int(255), 0, 255);
    desklrc_bg_alpha = std::clamp(lrc.attribute("desk_bg_alpha").as_int(50), 0, 255);
    desklrc_karaoke = lrc.attribute("desk_karaoke").as_bool(true);
    desklrc_auto_width = lrc.attribute("desk_auto_width").as_bool(false);
    desklrc_unlock_on_close = lrc.attribute("desk_unlock_on_close").as_bool(true);
    desklrc_outline = lrc.attribute("desk_outline").as_bool(true);
    desklrc_shadow = lrc.attribute("desk_shadow").as_bool(true);
    desklrc_smooth = lrc.attribute("desk_smooth").as_bool(true);
    desklrc_show_bg = lrc.attribute("desk_show_bg").as_bool(false);
    desklrc_two_lines = lrc.attribute("desk_two_lines").as_bool(true);
    desklrc_mode = lrc.attribute("desk_mode").as_bool(false);
    desklrc_locked = lrc.attribute("desk_locked").as_bool(false);
    desklrc_topmost = lrc.attribute("desk_topmost").as_bool(true);
    desklrc_bg_passthrough = lrc.attribute("desk_bg_passthrough").as_bool(false);
    for (auto pn : lrc.children("desk_profile"))
    {
      int const idx = pn.attribute("idx").as_int(-1);
      if (idx >= 0 && idx < 3)
      {
        desklrc_profiles[static_cast<size_t>(idx)].text = pn.attribute("text").as_uint(desklrc_profiles[static_cast<size_t>(idx)].text);
        desklrc_profiles[static_cast<size_t>(idx)].hilight = pn.attribute("hilight").as_uint(desklrc_profiles[static_cast<size_t>(idx)].hilight);
        desklrc_profiles[static_cast<size_t>(idx)].outline = pn.attribute("outline").as_uint(desklrc_profiles[static_cast<size_t>(idx)].outline);
      }
    }
    detail::loadWindowPos(lrc, "desk_pos", desklrc_pos);

    lyric_search_auto = lrc.attribute("search_auto").as_bool(false);
    lyric_search_save_to_song_dir = lrc.attribute("search_save_to_song_dir").as_bool(true);
  }

  if (auto eq_node = root.child("eq"))
  {
    eq.enabled = eq_node.attribute("enabled").as_bool(false);
    eq_profile = eq_node.attribute("profile").as_int(-1);
    eq.preamp_db = std::clamp(eq_node.attribute("preamp_db").as_float(0.0f), -12.0f, 12.0f);
    int idx = 0;
    for (auto b : eq_node.children("band"))
    {
      if (idx >= tt::audio::kEqBandCount)
        break;
      eq.bands_db[idx++] = std::clamp(b.attribute("gain").as_float(0.0f), -12.0f, 12.0f);
    }
  }

  hotkeys = defaultHotKeyBindings();
  if (auto hk_node = root.child("hotkeys"))
  {
    if (auto attr = hk_node.attribute("global"))
      global_hotkeys_enabled = attr.as_bool(global_hotkeys_enabled);
    for (auto key_node : hk_node.children("key"))
    {
      HotKeyBinding parsed{};
      if (!parseHotKeyBinding(tt::core::utf8ToWide(key_node.attribute("spec").as_string()), parsed))
        continue;
      for (auto& existing : hotkeys)
      {
        if (existing.command == parsed.command)
        {
          existing.local = parsed.local;
          existing.global = parsed.global;
          break;
        }
      }
    }
  }

  return true;
}

bool PlayerConfig::saveToXml(std::filesystem::path const& path) const
{
  std::error_code ec;
  if (path.has_parent_path())
    std::filesystem::create_directories(path.parent_path(), ec);

  pugi::xml_document doc;
  auto decl = doc.prepend_child(pugi::node_declaration);
  decl.append_attribute("version") = "1.0";
  decl.append_attribute("encoding") = "UTF-8";

  auto root = doc.append_child("ttplayer_config");
  root.append_attribute("schema") = 1;

  auto ui = root.append_child("ui");
  ui.append_attribute("skin_path") = tt::core::wideToUtf8(skin_path).c_str();
  ui.append_attribute("mini_mode") = mini_mode;
  ui.append_attribute("show_playlist") = show_playlist;
  ui.append_attribute("show_equalizer") = show_equalizer;
  ui.append_attribute("always_on_top") = always_on_top;
  ui.append_attribute("mini_always_on_top") = mini_always_on_top;
  ui.append_attribute("countdown_time") = countdown_time;
  ui.append_attribute("follow_cursor") = follow_cursor;
  ui.append_attribute("auto_switch_list") = auto_switch_list;
  ui.append_attribute("alpha_percent") = alpha_percent;
  ui.append_attribute("playlist_left_width") = playlist_left_width;
  if (last_playlist_id > 0)
    ui.append_attribute("last_playlist_id") = static_cast<unsigned long long>(last_playlist_id);
  ui.append_attribute("last_track_index") = last_track_index;
  if (!font_family.empty())
    ui.append_attribute("font_family") = tt::core::wideToUtf8(font_family).c_str();
  ui.append_attribute("start_minimized") = start_minimized;
  ui.append_attribute("minimize_to_tray") = minimize_to_tray;
  ui.append_attribute("close_to_tray") = close_to_tray;
  ui.append_attribute("tips_on_open") = tips_on_open;
  ui.append_attribute("show_hotkey_in_tips") = show_hotkey_in_tips;
  ui.append_attribute("menu_tips") = menu_tips;
  ui.append_attribute("menu_bar_playlist") = menu_bar_playlist;
  ui.append_attribute("snap_windows") = snap_windows;
  ui.append_attribute("snap_px") = snap_px;
  ui.append_attribute("ui_theme") = ui_theme;
  ui.append_attribute("ui_scale_percent") = ui_scale_percent;
  ui.append_attribute("scroll_taskbar_title") = scroll_taskbar_title;
  ui.append_attribute("title_slide_enabled") = title_slide_enabled;
  ui.append_attribute("title_slide_sec") = title_slide_sec;
  ui.append_attribute("cmdline_clear_playlist") = cmdline_clear_playlist;
  if (!cmdline_target_list.empty())
    ui.append_attribute("cmdline_target_list") = tt::core::wideToUtf8(cmdline_target_list).c_str();
  ui.append_attribute("dblclick_play") = dblclick_play;
  ui.append_attribute("enable_drag_drop") = enable_drag_drop;
  ui.append_attribute("disable_delete_file") = disable_delete_file;
  ui.append_attribute("skip_invalid") = skip_invalid;
  ui.append_attribute("item_tips") = item_tips;
  ui.append_attribute("read_info_mode") = read_info_mode;
  ui.append_attribute("save_tags") = save_tags;
  ui.append_attribute("title_number") = title_number;
  ui.append_attribute("tag_format") = tag_format;
  ui.append_attribute("tag_title_format") = tt::core::wideToUtf8(tag_title_format).c_str();
  ui.append_attribute("default_title_format") = tt::core::wideToUtf8(default_title_format).c_str();
  if (!playlist_font_family.empty())
    ui.append_attribute("playlist_font_family") = tt::core::wideToUtf8(playlist_font_family).c_str();
  ui.append_attribute("playlist_font_size") = playlist_font_size;
  ui.append_attribute("active_playlist_index") = active_playlist_index;
  ui.append_attribute("play_mode") = play_mode;
  ui.append_attribute("global_hotkeys_enabled") = global_hotkeys_enabled;
  detail::saveWindowPos(ui, "player_pos", player_pos);
  detail::saveWindowPos(ui, "mini_pos", mini_pos);
  detail::saveWindowPos(ui, "playlist_pos", playlist_pos);
  detail::saveWindowPos(ui, "eq_pos", eq_pos);

  auto audio = root.append_child("audio");
  audio.append_attribute("volume") = volume;
  audio.append_attribute("muted") = muted;
  audio.append_attribute("output_mode") = (output_mode == tt::audio::OutputMode::WasapiExclusive) ? 1 : 0;
  audio.append_attribute("output_channels") = static_cast<int>(mix_opts.channels);
  audio.append_attribute("normalize_matrix") = mix_opts.normalize_matrix;
  audio.append_attribute("resample_rate") = mix_opts.resample_rate;
  audio.append_attribute("resample_quality") = mix_opts.resample_quality;
  if (!output_device_uid.empty())
    audio.append_attribute("output_device_uid") = tt::core::wideToUtf8(output_device_uid).c_str();
  audio.append_attribute("mp3_read_priority") = mp3_read_priority;
  audio.append_attribute("auto_play_on_start") = auto_play_on_start;
  audio.append_attribute("resume_playback") = resume_playback;
  audio.append_attribute("stop_on_error") = stop_on_error;
  audio.append_attribute("last_position_us") = static_cast<long long>(std::max<tt::audio::TimeUs>(0, last_position_us));
  audio.append_attribute("track_interval_sec") = track_interval_sec;
  audio.append_attribute("thread_priority") = thread_priority;
  audio.append_attribute("buffer_ms") = buffer_ms;
  audio.append_attribute("playback_speed") = playback_speed;
  audio.append_attribute("replay_gain_mode") = replay_gain_mode;
  audio.append_attribute("replay_gain_preamp_db") = replay_gain_preamp_db;

  auto vis = root.append_child("visual");
  vis.append_attribute("visual_mode") = static_cast<int>(visual_mode);
  vis.append_attribute("visual_fps") = visual_fps;
  vis.append_attribute("spectrum_bars") = spectrum_bars;
  vis.append_attribute("spectrum_peak_hold") = spectrum_peak_hold;
  vis.append_attribute("scope_samples") = scope_samples;
  vis.append_attribute("scope_line_width") = scope_line_width;
  vis.append_attribute("dream_logical_preset") = static_cast<int>(dream_logical_preset);
  vis.append_attribute("render_scale_percent") = fs_render_scale_percent;

  auto fs = root.append_child("fullscreen");
  fs.append_attribute("unified") = fs_unified;
  fs.append_attribute("edit_visual_type") = fs_edit_visual_type;
  constexpr std::array<char const*, 5> kRelAttrs = {"rel_all", "rel_star", "rel_spec", "rel_wave", "rel_album"};
  constexpr std::array<char const*, 5> kPctAttrs = {"pct_all", "pct_star", "pct_spec", "pct_wave", "pct_album"};
  for (size_t i = 0; i < 5; ++i)
  {
    fs.append_attribute(kRelAttrs[i]) = fs_pos_relation[i];
    fs.append_attribute(kPctAttrs[i]) = fs_lyric_percent[i];
  }
  fs.append_attribute("lyric_scroll_mode") = fs_lyric_scroll_mode;
  fs.append_attribute("lyric_font_size") = fs_lyric_font_size;
  fs.append_attribute("lyric_align") = fs_lyric_align;
  fs.append_attribute("lyric_fade_mode") = fs_lyric_fade_mode;
  fs.append_attribute("lyric_line_space") = fs_lyric_line_space;
  fs.append_attribute("lyric_fade_current") = fs_lyric_fade_current;
  fs.append_attribute("lyric_karaoke") = fs_lyric_karaoke;
  fs.append_attribute("lyric_transparent") = fs_lyric_transparent;
  fs.append_attribute("lyric_auto_font") = fs_lyric_auto_font;
  fs.append_attribute("lyric_color_text") = fs_lyric_color_text;
  fs.append_attribute("lyric_color_hilight") = fs_lyric_color_hilight;
  fs.append_attribute("lyric_color_bg") = fs_lyric_color_bg;
  if (!fs_lyric_font_family.empty())
    fs.append_attribute("lyric_font_family") = tt::core::wideToUtf8(fs_lyric_font_family).c_str();
  fs.append_attribute("display_mode") = fs_display_mode;

  auto lrc = root.append_child("lyrics");
  if (!lyric_font_family.empty())
    lrc.append_attribute("font_family") = tt::core::wideToUtf8(lyric_font_family).c_str();
  lrc.append_attribute("font_size") = lyric_font_size;
  lrc.append_attribute("font_weight") = lyric_font_weight;
  lrc.append_attribute("font_italic") = lyric_font_italic;
  lrc.append_attribute("color_text") = lyric_color_text;
  lrc.append_attribute("color_hilight") = lyric_color_hilight;
  lrc.append_attribute("color_bg") = lyric_color_bg;
  lrc.append_attribute("line_space") = lyric_line_space;
  lrc.append_attribute("align") = lyric_align;
  lrc.append_attribute("fade_mode") = lyric_fade_mode;
  lrc.append_attribute("fade_current") = lyric_fade_current;
  lrc.append_attribute("karaoke") = lyric_karaoke;
  lrc.append_attribute("transparent") = lyric_transparent;
  lrc.append_attribute("trans_skin") = lyric_trans_skin;
  lrc.append_attribute("auto_width") = lyric_auto_width;
  lrc.append_attribute("drag_seek") = lyric_drag_seek;
  lrc.append_attribute("save_compress") = lyric_save_compress;
  lrc.append_attribute("save_modified") = lyric_save_modified;
  lrc.append_attribute("show_lyrics") = show_lyrics;
  lrc.append_attribute("topmost") = lyric_topmost;
  detail::saveWindowPos(lrc, "win_pos", lyric_pos);
  if (!lyric_search_dirs.empty())
    lrc.append_attribute("search_dirs") = tt::core::wideToUtf8(lyric_search_dirs).c_str();
  lrc.append_attribute("encoding") = lyric_encoding;
  lrc.append_attribute("auto_load") = lyric_auto_load;
  lrc.append_attribute("trim_spaces") = lyric_trim_spaces;
  lrc.append_attribute("dont_load_tag") = lyric_dont_load_tag;
  lrc.append_attribute("auto_visible") = lyric_auto_visible;

  if (!desklrc_font_family.empty())
    lrc.append_attribute("desk_font_family") = tt::core::wideToUtf8(desklrc_font_family).c_str();
  lrc.append_attribute("desk_font_size") = desklrc_font_size;
  lrc.append_attribute("desk_font_weight") = desklrc_font_weight;
  lrc.append_attribute("desk_font_italic") = desklrc_font_italic;
  lrc.append_attribute("desk_color_text") = desklrc_color_text;
  lrc.append_attribute("desk_color_hilight") = desklrc_color_hilight;
  lrc.append_attribute("desk_color_outline") = desklrc_color_outline;
  lrc.append_attribute("desk_color_bg") = desklrc_color_bg;
  lrc.append_attribute("desk_align") = desklrc_align;
  lrc.append_attribute("desk_text_alpha") = desklrc_text_alpha;
  lrc.append_attribute("desk_bg_alpha") = desklrc_bg_alpha;
  lrc.append_attribute("desk_karaoke") = desklrc_karaoke;
  lrc.append_attribute("desk_auto_width") = desklrc_auto_width;
  lrc.append_attribute("desk_unlock_on_close") = desklrc_unlock_on_close;
  lrc.append_attribute("desk_outline") = desklrc_outline;
  lrc.append_attribute("desk_shadow") = desklrc_shadow;
  lrc.append_attribute("desk_smooth") = desklrc_smooth;
  lrc.append_attribute("desk_show_bg") = desklrc_show_bg;
  lrc.append_attribute("desk_two_lines") = desklrc_two_lines;
  lrc.append_attribute("desk_mode") = desklrc_mode;
  lrc.append_attribute("desk_locked") = desklrc_locked;
  lrc.append_attribute("desk_topmost") = desklrc_topmost;
  lrc.append_attribute("desk_bg_passthrough") = desklrc_bg_passthrough;
  for (size_t i = 0; i < desklrc_profiles.size(); ++i)
  {
    auto pn = lrc.append_child("desk_profile");
    pn.append_attribute("idx") = static_cast<int>(i);
    pn.append_attribute("text") = desklrc_profiles[i].text;
    pn.append_attribute("hilight") = desklrc_profiles[i].hilight;
    pn.append_attribute("outline") = desklrc_profiles[i].outline;
  }
  detail::saveWindowPos(lrc, "desk_pos", desklrc_pos);

  lrc.append_attribute("search_auto") = lyric_search_auto;
  lrc.append_attribute("search_save_to_song_dir") = lyric_search_save_to_song_dir;

  auto eq_node = root.append_child("eq");
  eq_node.append_attribute("enabled") = eq.enabled;
  eq_node.append_attribute("profile") = eq_profile;
  eq_node.append_attribute("preamp_db") = eq.preamp_db;
  for (int i = 0; i < tt::audio::kEqBandCount; ++i)
  {
    auto b = eq_node.append_child("band");
    b.append_attribute("freq") = static_cast<int>(tt::audio::kEqCenterFreqs[i]);
    b.append_attribute("gain") = eq.bands_db[i];
  }

  auto hk_node = root.append_child("hotkeys");
  hk_node.append_attribute("global") = global_hotkeys_enabled;
  for (auto const& b : hotkeys)
  {
    auto kn = hk_node.append_child("key");
    kn.append_attribute("spec") = tt::core::wideToUtf8(serializeHotKeyBinding(b)).c_str();
  }

  std::filesystem::path tmp = path;
  tmp += L".tmp";
  std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
  if (!ofs.is_open())
    return false;
  doc.save(ofs, "  ", pugi::format_default, pugi::encoding_utf8);
  ofs.close();
  if (!ofs)
    return false;

  return MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
}

} // namespace tt::app
