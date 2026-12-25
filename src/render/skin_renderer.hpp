#pragma once

#include "core/geometry.hpp"
#include "core/input.hpp"
#include "render/d2d_context.hpp"
#include "skin/skin_model.hpp"
#include "win/com_ptr.hpp"
#include "win/wic_decoder.hpp"

#include <d2d1_1.h>
#include <dwrite_3.h>

#include <cstdint>
#include <string>
#include <unordered_map>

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
};

class SkinBitmapSet {
public:
  void clear();
  void loadFromModel(tt::skin::SkinModel const& model);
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
