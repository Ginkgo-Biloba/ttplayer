#include "skin/skin_model.hpp"

#include <pugixml.hpp>

#include <cstdlib>
#include <cwchar>
#include <sstream>

namespace tt::skin {

namespace detail {

static tt::core::RectI parseRectLtrb(std::wstring_view text) {
  int vals[4]{};
  int count = 0;
  size_t i = 0;
  while (i < text.size() && count < 4) {
    while (i < text.size() && (text[i] == L' ' || text[i] == L'\t' || text[i] == L','))
      ++i;
    if (i >= text.size())
      break;
    wchar_t const* start = text.data() + i;
    wchar_t* end = nullptr;
    long const v = std::wcstol(start, &end, 10);
    if (end == start)
      break;
    vals[count++] = static_cast<int>(v);
    i = static_cast<size_t>(end - text.data());
  }
  if (count < 4)
    return {};
  int const w = vals[2] > vals[0] ? vals[2] - vals[0] : 0;
  int const h = vals[3] > vals[1] ? vals[3] - vals[1] : 0;
  return {vals[0], vals[1], w, h};
}

static std::uint32_t parseHexColor(std::wstring_view text, std::uint32_t fallback) {
  if (text.empty())
    return fallback;
  if (text.front() == L'#')
    text.remove_prefix(1);
  if (text.size() != 6)
    return fallback;
  wchar_t buf[8]{};
  for (size_t i = 0; i < 6; ++i)
    buf[i] = text[i];
  wchar_t* end = nullptr;
  unsigned long const rgb = std::wcstoul(buf, &end, 16);
  if (!end || *end != L'\0')
    return fallback;
  return 0xFF000000U | static_cast<std::uint32_t>(rgb);
}

static std::wstring attrWide(pugi::xml_node const& node, char const* name) {
  char const* val = node.attribute(name).as_string("");
  if (!val || !*val)
    return {};
  return tt::core::utf8ToWide(val);
}

static bool attrBool(pugi::xml_node const& node, char const* name, bool fallback = false) {
  pugi::xml_attribute const attr = node.attribute(name);
  if (!attr)
    return fallback;
  std::string_view const val = attr.as_string();
  if (val == "1" || val == "true" || val == "TRUE")
    return true;
  if (val == "0" || val == "false" || val == "FALSE")
    return false;
  return fallback;
}

static void classifyControl(std::wstring_view tag, SkinControlType& type_out, tt::core::CommandId& cmd_out) {
  using tt::core::CommandId;
  if (tag == L"play") {
    type_out = SkinControlType::Button;
    cmd_out = CommandId::Play;
  } else if (tag == L"pause") {
    type_out = SkinControlType::Button;
    cmd_out = CommandId::Pause;
  } else if (tag == L"stop") {
    type_out = SkinControlType::Button;
    cmd_out = CommandId::Stop;
  } else if (tag == L"prev") {
    type_out = SkinControlType::Button;
    cmd_out = CommandId::Previous;
  } else if (tag == L"next") {
    type_out = SkinControlType::Button;
    cmd_out = CommandId::Next;
  } else if (tag == L"mute") {
    type_out = SkinControlType::Button;
    cmd_out = CommandId::Mute;
  } else if (tag == L"open") {
    type_out = SkinControlType::Button;
    cmd_out = CommandId::OpenFile;
  } else if (tag == L"playlist") {
    type_out = SkinControlType::Button;
    cmd_out = CommandId::TogglePlaylist;
  } else if (tag == L"equalizer") {
    type_out = SkinControlType::Button;
    cmd_out = CommandId::ToggleEqualizer;
  } else if (tag == L"lyric") {
    type_out = SkinControlType::Button;
    cmd_out = CommandId::ToggleLyrics;
  } else if (tag == L"minimode") {
    type_out = SkinControlType::Button;
    cmd_out = CommandId::ToggleMiniMode;
  } else if (tag == L"minimize") {
    type_out = SkinControlType::Button;
    cmd_out = CommandId::Minimize;
  } else if (tag == L"exit" || tag == L"close") {
    type_out = SkinControlType::Button;
    cmd_out = CommandId::Close;
  } else if (tag == L"set") {
    type_out = SkinControlType::Button;
    cmd_out = CommandId::Options;
  } else if (tag == L"enabled") {
    type_out = SkinControlType::Button;
    cmd_out = CommandId::EqEnable;
  } else if (tag == L"reset") {
    type_out = SkinControlType::Button;
    cmd_out = CommandId::EqReset;
  } else if (tag == L"profile") {
    type_out = SkinControlType::Button;
    cmd_out = CommandId::EqProfile;
  } else if (tag.rfind(L"mode_", 0) == 0) {
    type_out = SkinControlType::Button;
    cmd_out = CommandId::CyclePlayMode;
  } else if (tag == L"ontop") {
    type_out = SkinControlType::Button;
    cmd_out = CommandId::ToggleAlwaysOnTop;
  } else if (tag == L"desklrc") {
    type_out = SkinControlType::Button;
    cmd_out = CommandId::ToggleDesktopLyrics;
  } else if (tag == L"title" ||
             tag == L"toolbar" || tag == L"list" || tag == L"settings" ||
             tag == L"kalaok" || tag == L"lines" || tag == L"lock" ||
             tag == L"return" || tag == L"zoomin" || tag == L"zoomout") {
    type_out = SkinControlType::Button;
    cmd_out = CommandId::None;
  } else if (tag == L"progress") {
    type_out = SkinControlType::Slider;
    cmd_out = CommandId::Seek;
  } else if (tag == L"volume") {
    type_out = SkinControlType::Slider;
    cmd_out = CommandId::Volume;
  } else if (tag == L"eqfactor" || tag == L"preamp") {
    type_out = SkinControlType::Slider;
    cmd_out = CommandId::EqBand;
  } else if (tag == L"balance" || tag == L"surround") {
    type_out = SkinControlType::Slider;
    cmd_out = CommandId::None;
  } else if (tag == L"info" || tag == L"stereo" || tag == L"status") {
    type_out = SkinControlType::Text;
    cmd_out = CommandId::None;
  } else if (tag == L"led") {
    type_out = SkinControlType::Led;
    cmd_out = CommandId::None;
  } else if (tag == L"visual") {
    type_out = SkinControlType::Visual;
    cmd_out = CommandId::None;
  } else if (tag == L"icon") {
    type_out = SkinControlType::Icon;
    cmd_out = CommandId::None;
  } else if (tag == L"scrollbar") {
    type_out = SkinControlType::Scrollbar;
    cmd_out = CommandId::None;
  } else {
    type_out = SkinControlType::Unknown;
    cmd_out = CommandId::None;
  }
}

static void resolveImageAsset(
    std::wstring const& name,
    SkinArchive const& archive,
    SkinArchive const* fallback_archive,
    SkinModel& model) {
  if (name.empty())
    return;
  if (model.images.find(name) != model.images.end())
    return;

  if (auto const* bytes = archive.find(name)) {
    ImageFormat const fmt = SkinArchive::detectImageFormat(*bytes);
    if (fmt == ImageFormat::Unknown) {
      model.diagnostics.push_back({
          DiagnosticSeverity::Warn,
          L"UNKNOWN_IMAGE_FORMAT",
          L"Image has unrecognized header: " + name});
    }
    model.images.emplace(name, SkinImageAsset{name, fmt, *bytes, false});
    return;
  }

  if (fallback_archive) {
    if (auto const* fb_bytes = fallback_archive->find(name)) {
      ImageFormat const fmt = SkinArchive::detectImageFormat(*fb_bytes);
      model.images.emplace(name, SkinImageAsset{name, fmt, *fb_bytes, true});
      model.diagnostics.push_back({
          DiagnosticSeverity::Warn,
          L"FALLBACK_IMAGE",
          L"Missing image '" + name + L"', using built-in default skin fallback"});
      return;
    }
  }

  model.diagnostics.push_back({
      DiagnosticSeverity::Warn,
      L"MISSING_IMAGE",
      L"Missing referenced image: " + name});
}

static std::wstring xmlEscape(std::wstring_view text) {
  std::wstring out;
  out.reserve(text.size());
  for (wchar_t ch : text) {
    switch (ch) {
      case L'&':
        out.append(L"&amp;");
        break;
      case L'<':
        out.append(L"&lt;");
        break;
      case L'>':
        out.append(L"&gt;");
        break;
      case L'"':
        out.append(L"&quot;");
        break;
      default:
        out.push_back(ch);
        break;
    }
  }
  return out;
}

static wchar_t const* windowKindTag(SkinWindowKind kind) {
  switch (kind) {
    case SkinWindowKind::Player:
      return L"player_window";
    case SkinWindowKind::Mini:
      return L"mini_window";
    case SkinWindowKind::Playlist:
      return L"playlist_window";
    case SkinWindowKind::Lyric:
      return L"lyric_window";
    case SkinWindowKind::Equalizer:
      return L"equalizer_window";
    case SkinWindowKind::DesktopLyricBar:
      return L"desktop_lyric_bar";
  }
  return L"unknown";
}

static std::string repairQuirkyXmlAttributes(std::string_view xml) {
  std::string out;
  out.reserve(xml.size() + 64);
  bool in_tag = false;
  char quote = 0;

  for (size_t i = 0; i < xml.size(); ++i) {
    char const ch = xml[i];
    if (!in_tag) {
      if (ch == '<')
        in_tag = true;
      out.push_back(ch);
      continue;
    }

    if (quote == 0) {
      if (ch == '"' || ch == '\'') {
        quote = ch;
        out.push_back(ch);
      } else if (ch == '=') {
        out.push_back(ch);
        size_t j = i + 1;
        while (j < xml.size() && (xml[j] == ' ' || xml[j] == '\t'))
          ++j;
        if (j < xml.size() && xml[j] != '"' && xml[j] != '\'') {
          out.push_back('"');
          while (j < xml.size() && xml[j] != ' ' && xml[j] != '\t' && xml[j] != '\r' && xml[j] != '\n' && xml[j] != '>' && xml[j] != '/')
            out.push_back(xml[j++]);
          out.push_back('"');
          i = j - 1;
        }
      } else {
        if (ch == '>')
          in_tag = false;
        out.push_back(ch);
      }
    } else {
      out.push_back(ch);
      if (ch == quote) {
        quote = 0;
        if (i + 1 < xml.size()) {
          unsigned char const next = static_cast<unsigned char>(xml[i + 1]);
          if ((next >= 'a' && next <= 'z') || (next >= 'A' && next <= 'Z') || next == '_')
            out.push_back(' ');
        }
      }
    }
  }
  return out;
}

} // namespace detail

SkinWindow const* SkinModel::findWindow(SkinWindowKind kind) const {
  for (auto const& w : windows) {
    if (w.kind == kind)
      return &w;
  }
  return nullptr;
}

SkinImageAsset const* SkinModel::findImage(std::wstring_view name) const {
  auto const it = images.find(std::wstring(name));
  if (it == images.end())
    return nullptr;
  return &it->second;
}

bool SkinModel::hasErrors() const {
  for (auto const& d : diagnostics) {
    if (d.severity == DiagnosticSeverity::Error)
      return true;
  }
  return false;
}

bool SkinModel::hasWarnings() const {
  for (auto const& d : diagnostics) {
    if (d.severity == DiagnosticSeverity::Warn)
      return true;
  }
  return false;
}

SkinModel SkinLoader::loadFromPath(
    std::filesystem::path const& path,
    SkinArchive const* fallback_archive,
    ArchiveLimits const& limits) {
  ArchiveReport report;
  SkinArchive const archive = SkinArchive::openFromPath(path, limits, report);
  if (!report.ok) {
    SkinModel model;
    model.valid = false;
    model.diagnostics.push_back({DiagnosticSeverity::Error, L"ARCHIVE_ERROR", report.error});
    return model;
  }

  SkinModel model = loadFromArchive(archive, fallback_archive);
  for (auto const& warn : report.warnings)
    model.diagnostics.push_back({DiagnosticSeverity::Warn, L"ARCHIVE_WARN", warn});
  return model;
}

SkinModel SkinLoader::loadFromArchive(
    SkinArchive const& archive,
    SkinArchive const* fallback_archive) {
  SkinModel model;
  auto const* xml_bytes = archive.find(L"Skin.xml");
  if (!xml_bytes) {
    model.valid = false;
    model.diagnostics.push_back({
        DiagnosticSeverity::Error,
        L"MISSING_SKIN_XML",
        L"Skin.xml not found in archive"});
    return model;
  }

  std::string_view const raw_view(
      reinterpret_cast<char const*>(xml_bytes->data()),
      xml_bytes->size());
  auto const decoded = tt::core::decodeBytes(raw_view);
  model.metadata.xml_encoding = decoded.detected;
  if (decoded.lossy) {
    model.diagnostics.push_back({
        DiagnosticSeverity::Warn,
        L"ENCODING_LOSSY",
        L"Skin.xml contained invalid byte sequences for detected encoding"});
  }

  std::string const utf8_xml = tt::core::wideToUtf8(decoded.text);
  pugi::xml_document doc;
  pugi::xml_parse_result parse_res = doc.load_buffer(utf8_xml.data(), utf8_xml.size());
  if (!parse_res) {
    std::string const repaired = detail::repairQuirkyXmlAttributes(utf8_xml);
    pugi::xml_parse_result const retry_res = doc.load_buffer(repaired.data(), repaired.size());
    if (retry_res) {
      model.diagnostics.push_back({
          DiagnosticSeverity::Warn,
          L"XML_QUIRK_REPAIRED",
          L"Repaired missing whitespace between XML attributes"});
    } else {
      model.valid = false;
      model.diagnostics.push_back({
          DiagnosticSeverity::Error,
          L"XML_PARSE_ERROR",
          tt::core::utf8ToWide(parse_res.description())});
      return model;
    }
  }

  pugi::xml_node const root = doc.child("skin");
  if (!root) {
    model.valid = false;
    model.diagnostics.push_back({
        DiagnosticSeverity::Error,
        L"MISSING_ROOT_SKIN",
        L"Root <skin> element is missing"});
    return model;
  }

  model.metadata.version = root.attribute("version").as_int(2);
  model.metadata.name = detail::attrWide(root, "name");
  model.metadata.author = detail::attrWide(root, "author");
  model.metadata.url = detail::attrWide(root, "url");
  model.metadata.email = detail::attrWide(root, "email");
  model.metadata.transparent_color = detail::parseHexColor(
      detail::attrWide(root, "transparent_color"),
      0xFFFF00FFU);

  for (pugi::xml_node const wnode : root.children()) {
    std::wstring const wtag = tt::core::utf8ToWide(wnode.name());
    SkinWindowKind kind = SkinWindowKind::Player;
    if (wtag == L"player_window") {
      kind = SkinWindowKind::Player;
    } else if (wtag == L"mini_window") {
      kind = SkinWindowKind::Mini;
    } else if (wtag == L"playlist_window") {
      kind = SkinWindowKind::Playlist;
    } else if (wtag == L"lyric_window") {
      kind = SkinWindowKind::Lyric;
    } else if (wtag == L"equalizer_window") {
      kind = SkinWindowKind::Equalizer;
    } else if (wtag == L"desklrc_bar" || wtag == L"desktop_lyric_bar") {
      kind = SkinWindowKind::DesktopLyricBar;
    } else {
      model.diagnostics.push_back({
          DiagnosticSeverity::Warn,
          L"UNKNOWN_WINDOW",
          L"Unknown window tag: " + wtag});
      continue;
    }

    SkinWindow win;
    win.kind = kind;
    win.name = wtag;
    win.bounds = detail::parseRectLtrb(detail::attrWide(wnode, "position"));
    std::wstring const rrect = detail::attrWide(wnode, "resize_rect");
    if (!rrect.empty()) {
      win.has_resize_rect = true;
      win.resize_rect = detail::parseRectLtrb(rrect);
    }
    win.resize_tile = detail::attrBool(wnode, "resize_tile", false);
    win.image = detail::attrWide(wnode, "image");
    win.eq_interval = wnode.attribute("eq_interval").as_int(0);
    detail::resolveImageAsset(win.image, archive, fallback_archive, model);

    for (pugi::xml_node const cnode : wnode.children()) {
      std::wstring const ctag = tt::core::utf8ToWide(cnode.name());
      if (kind == SkinWindowKind::Lyric && ctag == L"mini_border") {
        model.lyric_colors.mini_border_left_top = detail::parseHexColor(detail::attrWide(cnode, "left_top_color"), 0U);
        model.lyric_colors.mini_border_right_bottom = detail::parseHexColor(detail::attrWide(cnode, "right_bottom_color"), 0U);
        continue;
      }
      SkinControl ctrl;
      ctrl.tag = ctag;
      detail::classifyControl(ctag, ctrl.type, ctrl.command);

      // In <lyric_window>, <lyric> is the lyric display area; in <playlist_window>, <playlist> is the list area
      if (kind == SkinWindowKind::Lyric && ctag == L"lyric") {
        ctrl.type = SkinControlType::LyricArea;
        ctrl.command = tt::core::CommandId::None;
      } else if (kind == SkinWindowKind::Playlist && ctag == L"playlist") {
        ctrl.type = SkinControlType::PlaylistArea;
        ctrl.command = tt::core::CommandId::None;
      } else if (ctrl.type == SkinControlType::Unknown) {
        model.diagnostics.push_back({
            DiagnosticSeverity::Warn,
            L"UNKNOWN_CONTROL",
            L"Unknown control <" + ctag + L"> in <" + wtag + L">"});
      }

      ctrl.bounds = detail::parseRectLtrb(detail::attrWide(cnode, "position"));
      ctrl.image = detail::attrWide(cnode, "image");
      if (ctrl.image.empty() && ctag == L"icon")
        ctrl.image = detail::attrWide(cnode, "icon");
      ctrl.bar_image = detail::attrWide(cnode, "bar_image");
      ctrl.thumb_image = detail::attrWide(cnode, "thumb_image");
      ctrl.fill_image = detail::attrWide(cnode, "fill_image");
      ctrl.buttons_image = detail::attrWide(cnode, "buttons_image");
      ctrl.align = detail::attrWide(cnode, "align");
      bool const default_vertical = (kind == SkinWindowKind::Equalizer && (ctag == L"preamp" || ctag == L"eqfactor"));
      ctrl.vertical = detail::attrBool(cnode, "vertical", default_vertical);
      ctrl.color = detail::parseHexColor(detail::attrWide(cnode, "color"), 0xFFFFFFFFU);
      ctrl.bkgnd = detail::parseHexColor(detail::attrWide(cnode, "bkgnd"), 0xFF000000U);
      ctrl.font = detail::attrWide(cnode, "font");
      ctrl.font_size = cnode.attribute("font_size").as_int(12);
      ctrl.frame_count = cnode.attribute("frame_count").as_int(0);
      ctrl.frame_interval = cnode.attribute("frame_interval").as_int(0);
      ctrl.thumb_resize_center = cnode.attribute("thumb_resize_center").as_int(0);
      ctrl.thumb_resize_tile = detail::attrBool(cnode, "thumb_resize_tile", false);

      detail::resolveImageAsset(ctrl.image, archive, fallback_archive, model);
      detail::resolveImageAsset(ctrl.bar_image, archive, fallback_archive, model);
      detail::resolveImageAsset(ctrl.thumb_image, archive, fallback_archive, model);
      detail::resolveImageAsset(ctrl.fill_image, archive, fallback_archive, model);
      detail::resolveImageAsset(ctrl.buttons_image, archive, fallback_archive, model);

      if (kind == SkinWindowKind::Equalizer && ctag == L"eqfactor") {
        int const stride = ctrl.bounds.width + win.eq_interval;
        for (int band_idx = 0; band_idx < 10; ++band_idx) {
          SkinControl band = ctrl;
          band.tag = L"eqfactor" + std::to_wstring(band_idx);
          band.bounds.x += stride * band_idx;
          win.controls.push_back(std::move(band));
        }
      } else {
        win.controls.push_back(std::move(ctrl));
      }
    }

    model.windows.push_back(std::move(win));
  }

  // Optional Playlist.xml colors
  if (auto const* pl_bytes = archive.find(L"Playlist.xml")) {
    auto const pl_dec = tt::core::decodeBytes({reinterpret_cast<char const*>(pl_bytes->data()), pl_bytes->size()});
    std::string const pl_utf8 = tt::core::wideToUtf8(pl_dec.text);
    pugi::xml_document pl_doc;
    if (pl_doc.load_buffer(pl_utf8.data(), pl_utf8.size())) {
      pugi::xml_node const pl_node = pl_doc.child("ttplayer_playlist").child("PlayList");
      if (pl_node) {
        model.playlist_colors.text = detail::parseHexColor(detail::attrWide(pl_node, "Color_Text"), model.playlist_colors.text);
        model.playlist_colors.hilight = detail::parseHexColor(detail::attrWide(pl_node, "Color_Hilight"), model.playlist_colors.hilight);
        model.playlist_colors.select_bg = detail::parseHexColor(detail::attrWide(pl_node, "Color_Select"), model.playlist_colors.select_bg);
        model.playlist_colors.select_text = detail::parseHexColor(detail::attrWide(pl_node, "Color_SelText"), model.playlist_colors.select_text);
        model.playlist_colors.bkgnd = detail::parseHexColor(detail::attrWide(pl_node, "Color_Bkgnd"), model.playlist_colors.bkgnd);
        model.playlist_colors.bkgnd2 = detail::parseHexColor(detail::attrWide(pl_node, "Color_Bkgnd2"), model.playlist_colors.bkgnd2);
      }
    }
  }

  // Optional Lyric.xml colors
  if (auto const* lr_bytes = archive.find(L"Lyric.xml")) {
    auto const lr_dec = tt::core::decodeBytes({reinterpret_cast<char const*>(lr_bytes->data()), lr_bytes->size()});
    std::string const lr_utf8 = tt::core::wideToUtf8(lr_dec.text);
    pugi::xml_document lr_doc;
    if (lr_doc.load_buffer(lr_utf8.data(), lr_utf8.size())) {
      pugi::xml_node const lr_node = lr_doc.child("ttplayer_lyric").child("Lyric");
      if (lr_node) {
        model.lyric_colors.text = detail::parseHexColor(detail::attrWide(lr_node, "TextColor"), model.lyric_colors.text);
        model.lyric_colors.hilight = detail::parseHexColor(detail::attrWide(lr_node, "HilightColor"), model.lyric_colors.hilight);
        model.lyric_colors.bkgnd = detail::parseHexColor(detail::attrWide(lr_node, "BkgndColor"), model.lyric_colors.bkgnd);
      }
    }
  }

  model.valid = true;
  return model;
}

std::wstring SkinLoader::dumpLayoutXml(SkinModel const& model) {
  std::wostringstream ss;
  ss << L"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
  ss << L"<layout_dump valid=\"" << (model.valid ? L"true" : L"false") << L"\" name=\""
     << detail::xmlEscape(model.metadata.name) << L"\">\n";

  for (auto const& w : model.windows) {
    ss << L"  <window kind=\"" << detail::windowKindTag(w.kind) << L"\" x=\"" << w.bounds.x
       << L"\" y=\"" << w.bounds.y << L"\" w=\"" << w.bounds.width << L"\" h=\"" << w.bounds.height << L"\">\n";
    for (auto const& c : w.controls) {
      ss << L"    <control tag=\"" << detail::xmlEscape(c.tag) << L"\" x=\"" << c.bounds.x
         << L"\" y=\"" << c.bounds.y << L"\" w=\"" << c.bounds.width << L"\" h=\"" << c.bounds.height << L"\" />\n";
    }
    ss << L"  </window>\n";
  }

  ss << L"  <diagnostics>\n";
  for (auto const& d : model.diagnostics) {
    wchar_t const* sev = d.severity == DiagnosticSeverity::Error ? L"error" :
                         d.severity == DiagnosticSeverity::Warn ? L"warn" : L"info";
    ss << L"    <item severity=\"" << sev << L"\" code=\"" << detail::xmlEscape(d.code)
       << L"\" message=\"" << detail::xmlEscape(d.message) << L"\" />\n";
  }
  ss << L"  </diagnostics>\n";
  ss << L"</layout_dump>\n";
  return ss.str();
}

std::wstring SkinLoader::formatDiagnosticsText(SkinModel const& model) {
  std::wostringstream ss;
  ss << L"Skin: " << (model.metadata.name.empty() ? L"(unnamed)" : model.metadata.name) << L"\r\n";
  ss << L"Author: " << model.metadata.author << L"\r\n";
  ss << L"Windows: " << model.windows.size() << L", Images: " << model.images.size() << L"\r\n";
  ss << L"----------------------------------------\r\n";
  for (auto const& d : model.diagnostics) {
    wchar_t const* sev = d.severity == DiagnosticSeverity::Error ? L"[ERROR]" :
                         d.severity == DiagnosticSeverity::Warn ? L"[WARN] " : L"[INFO] ";
    ss << sev << L" " << d.code << L": " << d.message << L"\r\n";
  }
  if (model.diagnostics.empty())
    ss << L"(No warnings or errors)\r\n";
  return ss.str();
}

} // namespace tt::skin
