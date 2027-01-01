#pragma once

#include "app/player_config.hpp"
#include "audio/audio_types.hpp"
#include "render/d2d_context.hpp"
#include "skin/skin_model.hpp"

#include <windows.h>

#include <filesystem>
#include <functional>
#include <vector>

namespace tt::app {

struct OptionsDialogParams {
  HINSTANCE instance = nullptr;
  HWND owner = nullptr;
  PlayerConfig* config = nullptr;
  tt::render::GraphicsContext* gfx = nullptr;
  std::vector<tt::audio::AudioDeviceInfo> const* shared_devices = nullptr;
  std::vector<tt::audio::AudioDeviceInfo> const* wasapi_devices = nullptr;
  std::vector<std::filesystem::path> skin_files;
  tt::skin::PlaylistColors* playlist_colors = nullptr;
  tt::skin::VisualColors* visual_colors = nullptr;
  tt::skin::LyricColors* lyric_colors = nullptr;
  std::function<void(std::wstring const& skin_path)> on_apply_skin;
  std::function<void(tt::audio::ChannelMixOptions const& opts)> on_live_mix_opts;
  std::function<void(PlayerConfig const& cfg)> on_live_desklrc;
  std::function<void(PlayerConfig const& cfg, tt::skin::LyricColors const& lrc_colors)> on_live_winlrc;
  std::function<void(PlayerConfig const& cfg)> on_live_fullscreen;
  std::function<void(PlayerConfig const& cfg, tt::skin::PlaylistColors const& pl_colors)> on_live_playlist;
  std::function<bool(MSG const& msg)> on_app_message;
  std::function<void()> on_save;
  int initial_page = 1; // Default to "常规"
};

// Shows 11-page TTPlayer Options dialog (1:1 layout); returns true if user clicked 全部保存.
bool showOptionsDialog(OptionsDialogParams const& params);

// Syncs skin-scoped draft state (skin_path, playlist/visual/lyric colors, fonts)
// when the active skin changes while the modeless Options dialog is open.
void notifyOptionsDialogSkinChanged();

} // namespace tt::app
