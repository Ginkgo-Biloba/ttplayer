#pragma once

#include "core/geometry.hpp"
#include "playlist/playlist_model.hpp"
#include "skin/skin_model.hpp"
#include "win/com_ptr.hpp"

#include <d2d1_1.h>
#include <dwrite_3.h>

#include <cstdint>
#include <list>
#include <string>
#include <unordered_map>

namespace tt::app {

class PlaylistView {
public:
  PlaylistView() = default;

  void invalidateLayoutCache();
  void setFontFamily(std::wstring_view font_family_in);
  void setFontSize(int size_px);
  void setTitleFormatOptions(tt::playlist::TitleFormatOptions const& opts);
  void setScrollOffset(int offset_y, int total_tracks, int view_height);
  void scrollBy(int delta_y, int total_tracks, int view_height);
  void ensureVisible(int index, int total_tracks, int view_height);
  int scrollOffset() const { return scroll_offset_y; }
  int rowHeight() const { return row_height; }

  void setLeftPaneWidth(int w, int total_list_width);
  int leftPaneWidth() const { return left_pane_width; }
  bool isOnSplitter(tt::core::PointI pt, tt::core::RectI const& list_bounds) const;

  enum class FocusedPane {
    Right,
    Left,
  };
  void setFocusedPane(FocusedPane pane) { focused_pane = pane; }
  FocusedPane focusedPane() const { return focused_pane; }

  // Hit-tests a logical point inside list_bounds; returns left-pane list index or -1.
  int hitTestListIndex(
      tt::core::PointI pt,
      tt::core::RectI const& list_bounds,
      int total_lists) const;

  // Hit-tests a logical point inside right tracks pane; returns track index or -1.
  int hitTestRow(
      tt::core::PointI pt,
      tt::core::RectI const& list_bounds,
      int total_tracks) const;
  int hitTestInsertIndex(
      tt::core::PointI pt,
      tt::core::RectI const& list_bounds,
      int total_tracks) const;
  void setDragDropIndicator(int insert_index) { drag_insert_index = insert_index; }

  void handleClick(
      tt::playlist::Playlist& pl,
      int row_index,
      bool ctrl_down,
      bool shift_down);

  void draw(
      ID2D1RenderTarget* rt,
      IDWriteFactory3* dwrite,
      tt::skin::PlaylistColors const& colors,
      tt::playlist::PlaylistManager const& mgr,
      tt::core::RectI const& area_bounds,
      tt::core::RectI const& list_bounds,
      int sb_width,
      bool has_focus = true);

  static constexpr int kDefaultLeftPaneWidth = 72;
  std::pair<int, int> visibleTrackRange() const { return {first_visible_row, last_visible_row}; }

private:
  struct LayoutCacheEntry {
    std::uint64_t track_id = 0;
    std::wstring text;
    std::wstring num_text;
    tt::win::ComPtr<IDWriteTextLayout> num_layout;
    tt::win::ComPtr<IDWriteTextLayout> title_layout;
    tt::win::ComPtr<IDWriteTextLayout> dur_layout;
  };

  LayoutCacheEntry* getOrCreateLayout(
      IDWriteFactory3* dwrite,
      IDWriteTextFormat* title_fmt,
      IDWriteTextFormat* dur_fmt,
      int index,
      tt::playlist::TrackItem const& item,
      float num_w,
      float title_w,
      float dur_w);

  int scroll_offset_y = 0;
  int font_size_px = 12;
  int row_height = 20;
  int left_pane_width = kDefaultLeftPaneWidth;
  int cached_list_width = 0;
  int cached_num_digits = 0;
  float cached_num_col_w = 0.0f;
  int anchor_index = -1;
  int drag_insert_index = -1;
  FocusedPane focused_pane = FocusedPane::Right;
  mutable int first_visible_row = 0;
  mutable int last_visible_row = -1;

  tt::win::ComPtr<IDWriteTextFormat> cached_title_fmt;
  tt::win::ComPtr<IDWriteTextFormat> cached_dur_fmt;
  std::wstring font_family;
  tt::playlist::TitleFormatOptions title_format_opts;

  std::list<LayoutCacheEntry> lru_list;
  std::unordered_map<std::uint64_t, std::list<LayoutCacheEntry>::iterator> lru_map;
  static constexpr size_t kMaxCacheEntries = 128;
};

} // namespace tt::app
