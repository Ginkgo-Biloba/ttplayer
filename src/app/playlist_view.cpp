#include "app/playlist_view.hpp"
#include "core/fonts.hpp"
#include "core/text.hpp"

#include <algorithm>
#include <cstdio>

namespace tt::app {

namespace detail {

D2D1_COLOR_F argbColor(std::uint32_t argb, float alpha_mul = 1.0f)
{
  float const a = static_cast<float>((argb >> 24) & 0xFF) / 255.0f * alpha_mul;
  float const r = static_cast<float>((argb >> 16) & 0xFF) / 255.0f;
  float const g = static_cast<float>((argb >> 8) & 0xFF) / 255.0f;
  float const b = static_cast<float>(argb & 0xFF) / 255.0f;
  return D2D1::ColorF(r, g, b, a);
}

std::wstring formatDurationMmSs(tt::audio::TimeUs us)
{
  if (us <= 0)
    return L"";
  int const total_sec = static_cast<int>(us / 1000000LL);
  int const mins = total_sec / 60;
  int const secs = total_sec % 60;
  wchar_t buf[16]{};
  swprintf_s(buf, L"%02d:%02d", mins, secs);
  return buf;
}

bool isSelectedIndex(tt::playlist::Playlist const& pl, int index)
{
  return std::find(pl.selected_indices.begin(), pl.selected_indices.end(), index) != pl.selected_indices.end();
}

} // namespace detail

void PlaylistView::invalidateLayoutCache()
{
  lru_list.clear();
  lru_map.clear();
  cached_title_fmt.Reset();
  cached_dur_fmt.Reset();
  cached_num_digits = 0;
  cached_num_col_w = 0.0f;
}

void PlaylistView::setFontFamily(std::wstring_view font_family_in)
{
  if (font_family == font_family_in)
    return;
  font_family = std::wstring(font_family_in);
  invalidateLayoutCache();
}

void PlaylistView::setFontSize(int size_px)
{
  int const clamped = std::clamp(size_px, 8, 36);
  if (font_size_px == clamped)
    return;
  font_size_px = clamped;
  row_height = std::max(16, font_size_px + 8);
  invalidateLayoutCache();
}

void PlaylistView::setTitleFormatOptions(tt::playlist::TitleFormatOptions const& opts)
{
  if (title_format_opts.show_number == opts.show_number &&
      title_format_opts.use_tag_format == opts.use_tag_format &&
      title_format_opts.tag_format == opts.tag_format &&
      title_format_opts.default_format == opts.default_format)
  {
    return;
  }
  title_format_opts = opts;
  invalidateLayoutCache();
}

void PlaylistView::setScrollOffset(int offset_y, int total_tracks, int view_height)
{
  int const max_scroll = std::max(0, total_tracks * row_height - std::max(0, view_height));
  scroll_offset_y = std::clamp(offset_y, 0, max_scroll);
}

void PlaylistView::scrollBy(int delta_y, int total_tracks, int view_height)
{
  setScrollOffset(scroll_offset_y + delta_y, total_tracks, view_height);
}

void PlaylistView::ensureVisible(int index, int total_tracks, int view_height)
{
  if (index < 0 || index >= total_tracks || view_height <= 0)
    return;
  int const top = index * row_height;
  int const bottom = top + row_height;
  if (top < scroll_offset_y)
    setScrollOffset(top, total_tracks, view_height);
  else if (bottom > scroll_offset_y + view_height)
    setScrollOffset(bottom - view_height, total_tracks, view_height);
}

void PlaylistView::setLeftPaneWidth(int w, int total_list_width)
{
  int const max_w = std::max(42, total_list_width - 80);
  int const clamped = std::clamp(w, 42, max_w);
  if (clamped != left_pane_width)
  {
    left_pane_width = clamped;
    lru_list.clear();
    lru_map.clear();
  }
}

bool PlaylistView::isOnSplitter(tt::core::PointI pt, tt::core::RectI const& list_bounds) const
{
  if (pt.y < list_bounds.top() || pt.y >= list_bounds.bottom())
    return false;
  int const split_x = list_bounds.left() + left_pane_width;
  return std::abs(pt.x - split_x) <= 4;
}

int PlaylistView::hitTestListIndex(
    tt::core::PointI pt,
    tt::core::RectI const& list_bounds,
    int total_lists) const
{
  tt::core::RectI left_rc{
      list_bounds.left(),
      list_bounds.top(),
      std::min(left_pane_width, list_bounds.width),
      list_bounds.height};
  if (!left_rc.contains(pt) || total_lists <= 0)
    return -1;
  int const row = (pt.y - left_rc.top()) / row_height;
  if (row < 0 || row >= total_lists)
    return -1;
  return row;
}

int PlaylistView::hitTestRow(
    tt::core::PointI pt,
    tt::core::RectI const& list_bounds,
    int total_tracks) const
{
  int const right_x = list_bounds.left() + left_pane_width;
  tt::core::RectI right_rc{
      right_x,
      list_bounds.top(),
      std::max(0, list_bounds.right() - right_x),
      list_bounds.height};
  if (!right_rc.contains(pt) || total_tracks <= 0)
    return -1;
  int const local_y = pt.y - right_rc.top() + scroll_offset_y;
  int const row = local_y / row_height;
  if (row < 0 || row >= total_tracks)
    return -1;
  return row;
}

int PlaylistView::hitTestInsertIndex(
    tt::core::PointI pt,
    tt::core::RectI const& list_bounds,
    int total_tracks) const
{
  if (total_tracks <= 0)
    return 0;
  int const local_y = std::max(0, pt.y - list_bounds.top() + scroll_offset_y);
  int const idx = (local_y + row_height / 2) / row_height;
  return std::clamp(idx, 0, total_tracks);
}

void PlaylistView::handleClick(
    tt::playlist::Playlist& pl,
    int row_index,
    bool ctrl_down,
    bool shift_down)
{
  int const count = static_cast<int>(pl.tracks.size());
  if (row_index < 0 || row_index >= count)
  {
    if (!ctrl_down && !shift_down)
    {
      pl.selected_indices.clear();
      pl.focused_index = -1;
    }
    return;
  }

  if (shift_down && anchor_index >= 0 && anchor_index < count)
  {
    int const lo = std::min(anchor_index, row_index);
    int const hi = std::max(anchor_index, row_index);
    pl.selected_indices.clear();
    for (int i = lo; i <= hi; ++i)
      pl.selected_indices.push_back(i);
    pl.focused_index = row_index;
    return;
  }

  if (ctrl_down)
  {
    auto it = std::find(pl.selected_indices.begin(), pl.selected_indices.end(), row_index);
    if (it != pl.selected_indices.end())
      pl.selected_indices.erase(it);
    else
      pl.selected_indices.push_back(row_index);
    pl.focused_index = row_index;
    anchor_index = row_index;
    return;
  }

  pl.selected_indices.clear();
  pl.selected_indices.push_back(row_index);
  pl.focused_index = row_index;
  anchor_index = row_index;
}

PlaylistView::LayoutCacheEntry* PlaylistView::getOrCreateLayout(
    IDWriteFactory3* dwrite,
    IDWriteTextFormat* title_fmt,
    IDWriteTextFormat* dur_fmt,
    int index,
    tt::playlist::TrackItem const& item,
    float num_w,
    float title_w,
    float dur_w)
{
  if (!dwrite || !title_fmt || !dur_fmt)
    return nullptr;

  tt::playlist::TitleFormatOptions title_opts = title_format_opts;
  title_opts.show_number = false;
  std::wstring const pure_title = tt::playlist::formatPlaylistTitle(item, title_opts, index);
  std::wstring const num_str = title_format_opts.show_number
                                   ? (std::to_wstring(index + 1) + L".")
                                   : std::wstring{};

  std::uint64_t const cache_key = (item.id << 16) ^ static_cast<std::uint64_t>(index);
  auto it = lru_map.find(cache_key);
  if (it != lru_map.end() && it->second->text == pure_title && it->second->num_text == num_str)
  {
    lru_list.splice(lru_list.begin(), lru_list, it->second);
    return &(*it->second);
  }

  LayoutCacheEntry entry;
  entry.track_id = item.id;
  entry.text = pure_title;
  entry.num_text = num_str;

  float const h = static_cast<float>(row_height);
  if (!num_str.empty() && num_w > 1.0f)
  {
    dwrite->CreateTextLayout(
        num_str.c_str(),
        static_cast<UINT32>(num_str.size()),
        dur_fmt,
        std::max(10.0f, num_w),
        h,
        &entry.num_layout);
  }
  dwrite->CreateTextLayout(
      pure_title.c_str(),
      static_cast<UINT32>(pure_title.size()),
      title_fmt,
      std::max(10.0f, title_w),
      h,
      &entry.title_layout);

  std::wstring const dur = detail::formatDurationMmSs(item.duration_us);
  if (!dur.empty())
  {
    dwrite->CreateTextLayout(
        dur.c_str(),
        static_cast<UINT32>(dur.size()),
        dur_fmt,
        std::max(10.0f, dur_w),
        h,
        &entry.dur_layout);
  }

  if (it != lru_map.end())
  {
    lru_list.erase(it->second);
    lru_map.erase(it);
  }
  while (lru_list.size() >= kMaxCacheEntries)
  {
    auto const& back = lru_list.back();
    for (auto map_it = lru_map.begin(); map_it != lru_map.end(); ++map_it)
    {
      if (&(*map_it->second) == &back)
      {
        lru_map.erase(map_it);
        break;
      }
    }
    lru_list.pop_back();
  }

  lru_list.push_front(std::move(entry));
  lru_map[cache_key] = lru_list.begin();
  return &lru_list.front();
}

void PlaylistView::draw(
    ID2D1RenderTarget* rt,
    IDWriteFactory3* dwrite,
    tt::skin::PlaylistColors const& colors,
    tt::playlist::PlaylistManager const& mgr,
    tt::core::RectI const& /*area_bounds*/,
    tt::core::RectI const& list_bounds,
    int /*sb_width*/,
    bool has_focus)
{
  if (!rt || !dwrite || list_bounds.width <= left_pane_width + 10 || list_bounds.height <= 4)
    return;

  tt::core::RectI const right_bounds{
      list_bounds.left() + left_pane_width,
      list_bounds.top(),
      list_bounds.width - left_pane_width,
      list_bounds.height};

  if (cached_list_width != right_bounds.width)
  {
    cached_list_width = right_bounds.width;
    lru_list.clear();
    lru_map.clear();
  }

  std::vector<std::wstring> const families = tt::core::parseFontFamilyList(font_family);
  wchar_t const* primary_font = families.empty() ? L"" : families.front().c_str();
  auto attachFallback = [&](IDWriteTextFormat* fmt) {
    if (!fmt)
      return;
    tt::win::ComPtr<IDWriteFontFallbackBuilder> fb_builder;
    if (SUCCEEDED(dwrite->CreateFontFallbackBuilder(&fb_builder)) && fb_builder)
    {
      static DWRITE_UNICODE_RANGE const kAllRange{0x0000, 0x10FFFF};
      if (families.size() > 1)
      {
        std::vector<wchar_t const*> custom_ptrs;
        custom_ptrs.reserve(families.size());
        for (auto const& f : families)
          custom_ptrs.push_back(f.c_str());
        fb_builder->AddMapping(
            &kAllRange, 1,
            custom_ptrs.data(),
            static_cast<UINT32>(custom_ptrs.size()));
      }
      fb_builder->AddMapping(
          &kAllRange, 1,
          const_cast<wchar_t const**>(tt::core::kDefaultFontChain),
          static_cast<UINT32>(tt::core::kDefaultFontChainCount));
      tt::win::ComPtr<IDWriteFontFallback> sys_fb;
      if (SUCCEEDED(dwrite->GetSystemFontFallback(&sys_fb)) && sys_fb)
        fb_builder->AddMappings(sys_fb.Get());
      tt::win::ComPtr<IDWriteFontFallback> fb;
      tt::win::ComPtr<IDWriteTextFormat1> fmt1;
      if (SUCCEEDED(fb_builder->CreateFontFallback(&fb)) && fb &&
          SUCCEEDED(fmt->QueryInterface(IID_PPV_ARGS(&fmt1))) && fmt1)
      {
        fmt1->SetFontFallback(fb.Get());
      }
    }
  };

  if (!cached_title_fmt)
  {
    dwrite->CreateTextFormat(
        primary_font, nullptr,
        DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        static_cast<float>(font_size_px), L"zh-CN", &cached_title_fmt);
    if (cached_title_fmt)
    {
      cached_title_fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
      cached_title_fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
      tt::win::ComPtr<IDWriteInlineObject> ellipsis;
      dwrite->CreateEllipsisTrimmingSign(cached_title_fmt.Get(), &ellipsis);
      DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
      cached_title_fmt->SetTrimming(&trimming, ellipsis.Get());
      attachFallback(cached_title_fmt.Get());
    }
  }

  if (!cached_dur_fmt)
  {
    dwrite->CreateTextFormat(
        primary_font, nullptr,
        DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        std::max(8.0f, static_cast<float>(font_size_px) - 1.0f), L"zh-CN", &cached_dur_fmt);
    if (cached_dur_fmt)
    {
      cached_dur_fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
      cached_dur_fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
      cached_dur_fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
      attachFallback(cached_dur_fmt.Get());
    }
  }

  tt::win::ComPtr<ID2D1SolidColorBrush> text_brush;
  tt::win::ComPtr<ID2D1SolidColorBrush> dim_brush;
  tt::win::ComPtr<ID2D1SolidColorBrush> hi_brush;
  tt::win::ComPtr<ID2D1SolidColorBrush> bg2_brush;
  tt::win::ComPtr<ID2D1SolidColorBrush> sel_bg_active_brush;
  tt::win::ComPtr<ID2D1SolidColorBrush> sel_bg_inactive_brush;
  tt::win::ComPtr<ID2D1SolidColorBrush> sel_text_brush;
  tt::win::ComPtr<ID2D1SolidColorBrush> dur_brush;
  tt::win::ComPtr<ID2D1SolidColorBrush> sep_brush;

  rt->CreateSolidColorBrush(detail::argbColor(colors.text, 1.0f), &text_brush);
  rt->CreateSolidColorBrush(detail::argbColor(colors.text, 0.45f), &dim_brush);
  rt->CreateSolidColorBrush(detail::argbColor(colors.hilight, 1.0f), &hi_brush);
  rt->CreateSolidColorBrush(detail::argbColor(colors.bkgnd2, 1.0f), &bg2_brush);
  rt->CreateSolidColorBrush(detail::argbColor(colors.select_bg, 1.0f), &sel_bg_active_brush);
  rt->CreateSolidColorBrush(detail::argbColor(colors.select_bg, 0.45f), &sel_bg_inactive_brush);
  rt->CreateSolidColorBrush(detail::argbColor(colors.select_text, 1.0f), &sel_text_brush);
  std::uint32_t const dur_col = colors.duration ? colors.duration : colors.text;
  rt->CreateSolidColorBrush(detail::argbColor(dur_col, colors.duration ? 1.0f : 0.78f), &dur_brush);
  rt->CreateSolidColorBrush(detail::argbColor(colors.text, 0.25f), &sep_brush);

  bool const left_active = has_focus && (focused_pane == FocusedPane::Left);
  bool const right_active = has_focus && (focused_pane == FocusedPane::Right);
  ID2D1SolidColorBrush* left_sel_bg = left_active ? sel_bg_active_brush.Get() : sel_bg_inactive_brush.Get();
  ID2D1SolidColorBrush* right_sel_bg = right_active ? sel_bg_active_brush.Get() : sel_bg_inactive_brush.Get();

  // Draw left playlist-names pane
  auto const& all_lists = mgr.playlists();
  float const left_x = static_cast<float>(list_bounds.left());
  float const div_x = left_x + static_cast<float>(left_pane_width);
  if (sep_brush)
  {
    rt->DrawLine(
        D2D1::Point2F(div_x, static_cast<float>(list_bounds.top())),
        D2D1::Point2F(div_x, static_cast<float>(list_bounds.bottom())),
        sep_brush.Get(), 1.0f);
  }
  if (cached_title_fmt && text_brush)
  {
    for (size_t i = 0; i < all_lists.size(); ++i)
    {
      float const ly = static_cast<float>(list_bounds.top() + static_cast<int>(i) * row_height);
      if (ly + row_height > static_cast<float>(list_bounds.bottom()))
        break;
      bool const is_playing_list = (all_lists[i].id == mgr.playingPlaylistId());
      bool const is_selected = (all_lists[i].id == mgr.activePlaylistId());
      D2D1_RECT_F const row_rc{left_x + 1.0f, ly, div_x - 1.0f, ly + static_cast<float>(row_height)};
      if ((i % 2) == 1 && bg2_brush)
        rt->FillRectangle(row_rc, bg2_brush.Get());
      if (is_selected && left_sel_bg)
        rt->FillRectangle(row_rc, left_sel_bg);
      std::wstring label = (i == 0 && all_lists[i].name == L"默认")
                               ? L"[默认]"
                               : all_lists[i].name;
      ID2D1SolidColorBrush* fg = text_brush.Get();
      if (is_playing_list && hi_brush)
        fg = hi_brush.Get();
      else if (is_selected && left_active && sel_text_brush && colors.select_text != colors.select_bg)
        fg = sel_text_brush.Get();
      D2D1_RECT_F const trc{left_x + 5.0f, ly - 1.0f, div_x - 5.0f, ly + static_cast<float>(row_height) - 1.0f};
      rt->DrawText(label.c_str(), static_cast<UINT32>(label.size()), cached_title_fmt.Get(), trc, fg);
    }
  }

  auto const* pl = mgr.activePlaylist();
  if (!pl || pl->tracks.empty())
  {
    if (cached_title_fmt)
    {
      tt::win::ComPtr<ID2D1SolidColorBrush> empty_brush;
      rt->CreateSolidColorBrush(detail::argbColor(colors.text, 0.55f), &empty_brush);
      std::wstring msg = L"拖入音频文件或右键添加曲目";
      if (empty_brush)
      {
        D2D1_RECT_F const r = D2D1::RectF(
            static_cast<float>(right_bounds.left() + 8),
            static_cast<float>(right_bounds.top() + 8),
            static_cast<float>(right_bounds.right() - 8),
            static_cast<float>(right_bounds.top() + 36));
        rt->DrawText(msg.c_str(), static_cast<UINT32>(msg.size()), cached_title_fmt.Get(), r, empty_brush.Get());
      }
    }
    return;
  }

  int const count = static_cast<int>(pl->tracks.size());
  setScrollOffset(scroll_offset_y, count, right_bounds.height);

  int const first = std::max(0, scroll_offset_y / row_height);
  int const last = std::min(count - 1, (scroll_offset_y + right_bounds.height) / row_height);
  first_visible_row = first;
  last_visible_row = last;

  float const dur_w = std::max(44.0f, static_cast<float>(font_size_px) * 3.8f);
  float const pad_x = 6.0f;
  float const num_gap = title_format_opts.show_number ? 3.0f : 0.0f;
  float num_col_w = 0.0f;
  if (title_format_opts.show_number && cached_dur_fmt)
  {
    int digits = 1;
    for (int n = count; n >= 10; n /= 10)
      ++digits;
    if (digits != cached_num_digits)
    {
      cached_num_digits = digits;
      lru_list.clear();
      lru_map.clear();
      std::wstring const sample(static_cast<size_t>(digits), L'8');
      std::wstring const sample_with_dot = sample + L".";
      tt::win::ComPtr<IDWriteTextLayout> probe;
      dwrite->CreateTextLayout(
          sample_with_dot.c_str(),
          static_cast<UINT32>(sample_with_dot.size()),
          cached_dur_fmt.Get(),
          200.0f,
          static_cast<float>(row_height),
          &probe);
      DWRITE_TEXT_METRICS tm{};
      if (probe && SUCCEEDED(probe->GetMetrics(&tm)))
        cached_num_col_w = std::ceil(tm.widthIncludingTrailingWhitespace) + 2.0f;
      else
        cached_num_col_w = static_cast<float>(digits) * 7.0f + 6.0f;
    }
    num_col_w = cached_num_col_w;
  }
  float const title_x = static_cast<float>(right_bounds.left()) + pad_x + num_col_w + num_gap;
  float const title_w = std::max(20.0f, static_cast<float>(right_bounds.width) - pad_x * 2.0f - num_col_w - num_gap - dur_w - 4.0f);

  D2D1_RECT_F const clip_rect = D2D1::RectF(
      static_cast<float>(right_bounds.left()),
      static_cast<float>(right_bounds.top()),
      static_cast<float>(right_bounds.right()),
      static_cast<float>(right_bounds.bottom()));
  rt->PushAxisAlignedClip(clip_rect, D2D1_ANTIALIAS_MODE_ALIASED);

  for (int i = first; i <= last; ++i)
  {
    float const row_y = static_cast<float>(right_bounds.top() + i * row_height - scroll_offset_y);
    bool const is_playing = (pl->id == mgr.playingPlaylistId() && i == pl->playing_index);
    bool const is_selected = detail::isSelectedIndex(*pl, i);

    D2D1_RECT_F const row_rect = D2D1::RectF(
        static_cast<float>(right_bounds.left() + 1),
        row_y,
        static_cast<float>(right_bounds.right() - 1),
        row_y + static_cast<float>(row_height));
    if ((i % 2) == 1 && bg2_brush)
      rt->FillRectangle(row_rect, bg2_brush.Get());
    if (is_selected && right_sel_bg)
      rt->FillRectangle(row_rect, right_sel_bg);

    auto const& item = pl->tracks[static_cast<size_t>(i)];
    auto* entry = getOrCreateLayout(
        dwrite, cached_title_fmt.Get(), cached_dur_fmt.Get(),
        i, item, num_col_w, title_w, dur_w);

    ID2D1SolidColorBrush* fg = text_brush.Get();
    if (!item.available && dim_brush)
      fg = dim_brush.Get();
    else if (is_playing && hi_brush)
      fg = hi_brush.Get();
    else if (is_selected && right_active && sel_text_brush)
      fg = sel_text_brush.Get();

    if (entry && entry->num_layout && title_format_opts.show_number)
    {
      ID2D1SolidColorBrush* num_fg = (item.available && !is_playing && dur_brush) ? dur_brush.Get() : fg;
      if (num_fg)
      {
        rt->DrawTextLayout(
            D2D1::Point2F(static_cast<float>(right_bounds.left()) + pad_x, row_y - 1.0f),
            entry->num_layout.Get(),
            num_fg);
      }
    }
    if (entry && entry->title_layout && fg)
    {
      rt->DrawTextLayout(
          D2D1::Point2F(title_x, row_y - 1.0f),
          entry->title_layout.Get(),
          fg);
    }
    if (entry && entry->dur_layout && dur_brush)
    {
      rt->DrawTextLayout(
          D2D1::Point2F(static_cast<float>(right_bounds.right()) - pad_x - dur_w, row_y - 1.0f),
          entry->dur_layout.Get(),
          dur_brush.Get());
    }
  }

  if (drag_insert_index >= 0 && drag_insert_index <= count && hi_brush)
  {
    float const line_y = static_cast<float>(right_bounds.top() + drag_insert_index * row_height - scroll_offset_y);
    rt->DrawLine(
        D2D1::Point2F(static_cast<float>(right_bounds.left() + 2), line_y),
        D2D1::Point2F(static_cast<float>(right_bounds.right() - 2), line_y),
        hi_brush.Get(), 2.0f);
  }

  rt->PopAxisAlignedClip();
}

} // namespace tt::app
