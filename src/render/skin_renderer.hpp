#pragma once

#include "core/geometry.hpp"
#include "core/input.hpp"
#include "render/d2d_context.hpp"
#include "skin/skin_model.hpp"
#include "visual/scope.hpp"
#include "visual/starfield.hpp"
#include "visual/visual_types.hpp"
#include "win/com_ptr.hpp"
#include "win/wic_decoder.hpp"

#include <d2d1_1.h>
#include <dwrite_3.h>

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace tt::render {

enum class SampleTextMode {
  Normal,
  LongTitle,
  CjkMixed
};

struct WindowRenderState {
  std::unordered_map<std::wstring, tt::core::ControlState> button_states;
  std::unordered_map<std::wstring, float> slider_values;
  SampleTextMode text_mode = SampleTextMode::Normal;
  bool show_hit_boxes = false;
  bool is_playing = false;

  // Live player state (used by TTPlayer app; SkinViewer leaves use_live_data = false)
  bool use_live_data = false;
  bool is_muted = false;
  std::wstring active_play_mode_tag = L"mode_loop";
  std::wstring led_text = L"00:00";
  std::wstring live_info_text;
  std::wstring live_info_next_text;
  std::wstring live_status_text;
  std::wstring live_stereo_text;
  std::wstring ui_font_family;
  tt::visual::VisualMode visual_mode = tt::visual::VisualMode::Spectrum;
  float info_scroll_px = 0.0f;
  float info_vertical_offset_px = 0.0f;
  std::vector<float> spectrum_bins;
  std::vector<float> spectrum_peaks;
  bool spectrum_peak_hold = true;
  std::vector<float> waveform_samples;
  float visual_dt_sec = 0.033f;
  bool is_paused = false;
  float scope_line_width = 1.5f;
  int dream_logical_pixels = tt::visual::dreamLogicalPixelsFor(tt::visual::DreamLogicalPreset::P960x540);
  tt::visual::ScopeRenderer* scope_renderer = nullptr;
  tt::visual::StarfieldRenderer* starfield_renderer = nullptr;
  tt::core::SizeI override_design_size{};
  float playlist_scroll_ratio = 0.0f;
  float playlist_thumb_ratio = 1.0f;
  int playlist_sb_thumb_frame = 0;
  int playlist_sb_up_frame = 0;
  int playlist_sb_down_frame = 0;
  std::function<void(
      ID2D1RenderTarget* rt,
      IDWriteFactory3* dwrite,
      tt::core::RectI const& area_bounds,
      tt::core::RectI const& list_bounds,
      int sb_width)>
      custom_playlist_draw;
  bool hide_skin_chrome = false;
  bool clear_lyric_bg = false;
  bool mini_lyric_mode = false;
  std::function<void(
      ID2D1RenderTarget* rt,
      IDWriteFactory3* dwrite,
      tt::core::RectI const& lyric_bounds)>
      custom_lyric_draw;
};

class SkinBitmapSet {
public:
  void clear();
  void loadFromModel(tt::skin::SkinModel const& model);
  void loadAppIcon(HINSTANCE instance, UINT resource_id);
  void setDynamicBitmap(std::wstring const& name, tt::win::DecodedBitmap decoded);
  void clearDynamicBitmap(std::wstring const& name);
  ID2D1Bitmap* getBitmap(ID2D1RenderTarget* rt, std::wstring const& name);
  tt::core::SizeI getImageSize(std::wstring const& name) const;

private:
  struct Entry {
    tt::win::DecodedBitmap decoded;
    ID2D1RenderTarget* owner_rt = nullptr;
    tt::win::ComPtr<ID2D1Bitmap> d2d_bitmap;
  };
  std::unordered_map<std::wstring, Entry> entries;
};

class SkinRenderer {
public:
  static tt::core::SizeI resolveDesignSize(
      tt::skin::SkinWindow const& win,
      SkinBitmapSet const& bitmaps);

  static void drawSkinWindow(
      ID2D1RenderTarget* rt,
      IDWriteFactory3* dwrite,
      tt::skin::SkinModel const& model,
      tt::skin::SkinWindow const& win,
      SkinBitmapSet& bitmaps,
      WindowRenderState const& state,
      float total_scale);
};

} // namespace tt::render
