#include "audio/tag_reader.hpp"
#include "core/logger.hpp"
#include "core/text.hpp"

#include <taglib/apefile.h>
#include <taglib/apetag.h>
#include <taglib/attachedpictureframe.h>
#include <taglib/fileref.h>
#include <taglib/flacfile.h>
#include <taglib/id3v1tag.h>
#include <taglib/id3v2tag.h>
#include <taglib/mp4file.h>
#include <taglib/mpcfile.h>
#include <taglib/mpegfile.h>
#include <taglib/oggflacfile.h>
#include <taglib/opusfile.h>
#include <taglib/synchronizedlyricsframe.h>
#include <taglib/tpropertymap.h>
#include <taglib/unsynchronizedlyricsframe.h>
#include <taglib/vorbisfile.h>
#include <taglib/wavpackfile.h>
#include <taglib/xiphcomment.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdlib>

namespace tt::audio {

namespace detail {

std::atomic<int> g_mp3_read_priority{0};

std::wstring decodeTagLibString(TagLib::String const& str)
{
  if (str.isEmpty())
    return {};

  if (str.isLatin1())
  {
    std::string raw;
    raw.reserve(str.size());
    bool has_high = false;
    for (unsigned int i = 0; i < str.size(); ++i)
    {
      char const ch = static_cast<char>(str[i] & 0xFF);
      if (static_cast<unsigned char>(ch) >= 0x80)
        has_high = true;
      raw.push_back(ch);
    }
    if (has_high)
      return tt::core::decodeBytes(raw, tt::core::TextEncoding::Auto).text;
  }

  return str.toWString();
}

std::wstring trimSpaces(std::wstring_view s)
{
  size_t start = 0;
  while (start < s.size() && (s[start] == L' ' || s[start] == L'\t' || s[start] == L'\r' || s[start] == L'\n'))
    ++start;
  size_t end = s.size();
  while (end > start && (s[end - 1] == L' ' || s[end - 1] == L'\t' || s[end - 1] == L'\r' || s[end - 1] == L'\n'))
    --end;
  return std::wstring(s.substr(start, end - start));
}

std::optional<EmbeddedCover> extractFromId3v2(TagLib::ID3v2::Tag* tag)
{
  if (!tag)
    return std::nullopt;
  auto const& frames = tag->frameListMap()["APIC"];
  if (frames.isEmpty())
    return std::nullopt;

  TagLib::ID3v2::AttachedPictureFrame* best = nullptr;
  for (auto* frame : frames)
  {
    auto* pic = dynamic_cast<TagLib::ID3v2::AttachedPictureFrame*>(frame);
    if (!pic || pic->picture().isEmpty())
      continue;
    if (!best || pic->type() == TagLib::ID3v2::AttachedPictureFrame::FrontCover)
    {
      best = pic;
      if (pic->type() == TagLib::ID3v2::AttachedPictureFrame::FrontCover)
        break;
    }
  }
  if (!best)
    return std::nullopt;

  EmbeddedCover cover;
  auto const& bytes = best->picture();
  cover.data.assign(
      reinterpret_cast<std::uint8_t const*>(bytes.data()),
      reinterpret_cast<std::uint8_t const*>(bytes.data()) + bytes.size());
  cover.mime_type = best->mimeType().toWString();
  return cover;
}

std::optional<EmbeddedCover> extractFromPictureList(TagLib::List<TagLib::FLAC::Picture*> const& pics)
{
  if (pics.isEmpty())
    return std::nullopt;

  TagLib::FLAC::Picture* best = nullptr;
  for (auto* pic : pics)
  {
    if (!pic || pic->data().isEmpty())
      continue;
    if (!best || pic->type() == TagLib::FLAC::Picture::FrontCover)
    {
      best = pic;
      if (pic->type() == TagLib::FLAC::Picture::FrontCover)
        break;
    }
  }
  if (!best)
    return std::nullopt;

  EmbeddedCover cover;
  auto const& bytes = best->data();
  cover.data.assign(
      reinterpret_cast<std::uint8_t const*>(bytes.data()),
      reinterpret_cast<std::uint8_t const*>(bytes.data()) + bytes.size());
  cover.mime_type = best->mimeType().toWString();
  return cover;
}

std::optional<EmbeddedCover> extractFromApe(TagLib::APE::Tag* tag)
{
  if (!tag)
    return std::nullopt;
  auto const& items = tag->itemListMap();
  auto it = items.find("COVER ART (FRONT)");
  if (it == items.end())
    it = items.find("COVER ART (OTHER)");
  if (it == items.end())
    return std::nullopt;

  TagLib::ByteVector raw = it->second.binaryData();
  int const nul = raw.find('\0');
  if (nul < 0 || static_cast<unsigned int>(nul + 1) >= raw.size())
    return std::nullopt;

  EmbeddedCover cover;
  cover.data.assign(
      reinterpret_cast<std::uint8_t const*>(raw.data() + nul + 1),
      reinterpret_cast<std::uint8_t const*>(raw.data() + raw.size()));
  return cover;
}

std::wstring formatSynchedLyrics(TagLib::ID3v2::SynchronizedLyricsFrame* frame)
{
  if (!frame)
    return {};
  std::wstring out;
  for (auto const& synch : frame->synchedText())
  {
    unsigned int ms = synch.time;
    unsigned int const mins = ms / 60000;
    ms %= 60000;
    unsigned int const secs = ms / 1000;
    unsigned int const millis = ms % 1000;
    out += tt::core::formatString(L"[%02u:%02u.%03u]%ls\n", mins, secs, millis, decodeTagLibString(synch.text).c_str());
  }
  return out;
}

} // namespace detail

void setMp3TagReadPriority(int priority)
{
  detail::g_mp3_read_priority.store(std::clamp(priority, 0, 1), std::memory_order_relaxed);
}

int mp3TagReadPriority()
{
  return detail::g_mp3_read_priority.load(std::memory_order_relaxed);
}

bool readTrackMetadata(
    std::filesystem::path const& path,
    TrackMetadata& out_meta,
    bool check_cover)
{
  out_meta = {};
  std::error_code ec;
  if (!std::filesystem::exists(path, ec))
    return false;

  TagLib::FileRef ref(path.c_str(), true, TagLib::AudioProperties::Fast);
  if (ref.isNull())
    return false;

  auto fillFromTag = [&](TagLib::Tag const* tag) {
    if (!tag)
      return;
    if (out_meta.title.empty()) out_meta.title = detail::trimSpaces(detail::decodeTagLibString(tag->title()));
    if (out_meta.artist.empty()) out_meta.artist = detail::trimSpaces(detail::decodeTagLibString(tag->artist()));
    if (out_meta.album.empty()) out_meta.album = detail::trimSpaces(detail::decodeTagLibString(tag->album()));
    if (out_meta.genre.empty()) out_meta.genre = detail::trimSpaces(detail::decodeTagLibString(tag->genre()));
    if (out_meta.comment.empty()) out_meta.comment = detail::trimSpaces(detail::decodeTagLibString(tag->comment()));
    if (out_meta.year == 0) out_meta.year = tag->year();
    if (out_meta.track_number == 0) out_meta.track_number = tag->track();
  };

  if (auto* mpeg = dynamic_cast<TagLib::MPEG::File*>(ref.file()))
  {
    int const prio = mp3TagReadPriority();
    if (prio == 0)
    {
      fillFromTag(mpeg->APETag(false));
      fillFromTag(mpeg->ID3v2Tag(false));
      fillFromTag(mpeg->ID3v1Tag(false));
    }
    else
    {
      fillFromTag(mpeg->ID3v2Tag(false));
      fillFromTag(mpeg->APETag(false));
      fillFromTag(mpeg->ID3v1Tag(false));
    }
  }
  else
  {
    fillFromTag(ref.tag());
  }

  if (auto* props = ref.audioProperties())
  {
    out_meta.duration_us = static_cast<TimeUs>(props->lengthInMilliseconds()) * 1000;
    out_meta.sample_rate = props->sampleRate();
    out_meta.channels = props->channels();
    out_meta.bitrate_kbps = props->bitrate();
  }

  if (ref.file())
  {
    TagLib::PropertyMap const pm = ref.file()->properties();
    for (auto const& kv : pm)
    {
      if (kv.second.isEmpty())
        continue;
      std::wstring key = detail::trimSpaces(detail::decodeTagLibString(kv.first));
      std::wstring val = detail::trimSpaces(detail::decodeTagLibString(kv.second.toString(L" / ")));
      if (!key.empty() && !val.empty())
        out_meta.extra_tags.emplace_back(std::move(key), std::move(val));
    }
  }

  if (check_cover)
    out_meta.has_embedded_cover = readEmbeddedCover(path).has_value();

  return true;
}

bool writeTrackMetadata(
    std::filesystem::path const& path,
    TrackMetadata const& meta)
{
  std::error_code ec;
  if (!std::filesystem::exists(path, ec))
    return false;

  TagLib::FileRef ref(path.c_str(), false);
  if (ref.isNull() || !ref.tag())
    return false;

  auto* tag = ref.tag();
  tag->setTitle(TagLib::String(meta.title));
  tag->setArtist(TagLib::String(meta.artist));
  tag->setAlbum(TagLib::String(meta.album));
  tag->setGenre(TagLib::String(meta.genre));
  tag->setComment(TagLib::String(meta.comment));
  tag->setYear(meta.year);
  tag->setTrack(meta.track_number);
  return ref.save();
}

std::optional<EmbeddedCover> readEmbeddedCover(std::filesystem::path const& path)
{
  TagLib::FileRef ref(path.c_str(), false);
  if (ref.isNull() || !ref.file())
    return std::nullopt;

  if (auto* mpeg = dynamic_cast<TagLib::MPEG::File*>(ref.file()))
  {
    if (auto cover = detail::extractFromId3v2(mpeg->ID3v2Tag()))
      return cover;
    return detail::extractFromApe(mpeg->APETag());
  }
  if (auto* flac = dynamic_cast<TagLib::FLAC::File*>(ref.file()))
  {
    if (auto cover = detail::extractFromPictureList(flac->pictureList()))
      return cover;
    return detail::extractFromId3v2(flac->ID3v2Tag());
  }
  if (auto* mp4 = dynamic_cast<TagLib::MP4::File*>(ref.file()))
  {
    if (auto* tag = mp4->tag())
    {
      auto const& items = tag->itemMap();
      auto it = items.find("covr");
      if (it != items.end())
      {
        auto cover_list = it->second.toCoverArtList();
        if (!cover_list.isEmpty())
        {
          auto const& art = cover_list.front();
          TagLib::ByteVector const bytes = art.data();
          if (!bytes.isEmpty())
          {
            EmbeddedCover cover;
            cover.data.assign(
                reinterpret_cast<std::uint8_t const*>(bytes.data()),
                reinterpret_cast<std::uint8_t const*>(bytes.data()) + bytes.size());
            return cover;
          }
        }
      }
    }
    return std::nullopt;
  }
  if (auto* ape = dynamic_cast<TagLib::APE::File*>(ref.file()))
    return detail::extractFromApe(ape->APETag());
  if (auto* wv = dynamic_cast<TagLib::WavPack::File*>(ref.file()))
    return detail::extractFromApe(wv->APETag());
  if (auto* mpc = dynamic_cast<TagLib::MPC::File*>(ref.file()))
    return detail::extractFromApe(mpc->APETag());
  if (auto* vorbis = dynamic_cast<TagLib::Ogg::Vorbis::File*>(ref.file()))
  {
    if (auto* xc = vorbis->tag())
      return detail::extractFromPictureList(xc->pictureList());
  }
  if (auto* opus = dynamic_cast<TagLib::Ogg::Opus::File*>(ref.file()))
  {
    if (auto* xc = opus->tag())
      return detail::extractFromPictureList(xc->pictureList());
  }
  if (auto* ogg_flac = dynamic_cast<TagLib::Ogg::FLAC::File*>(ref.file()))
  {
    if (auto* xc = ogg_flac->tag())
      return detail::extractFromPictureList(xc->pictureList());
  }

  return std::nullopt;
}

std::optional<std::wstring> readEmbeddedLyrics(std::filesystem::path const& path)
{
  TagLib::FileRef ref(path.c_str(), false);
  if (ref.isNull() || !ref.file())
    return std::nullopt;

  if (auto* mpeg = dynamic_cast<TagLib::MPEG::File*>(ref.file()))
  {
    if (auto* id3 = mpeg->ID3v2Tag())
    {
      auto const& sylt = id3->frameListMap()["SYLT"];
      for (auto* f : sylt)
      {
        if (auto* sf = dynamic_cast<TagLib::ID3v2::SynchronizedLyricsFrame*>(f))
        {
          std::wstring text = detail::formatSynchedLyrics(sf);
          if (!text.empty())
            return text;
        }
      }
      auto const& uslt = id3->frameListMap()["USLT"];
      for (auto* f : uslt)
      {
        if (auto* uf = dynamic_cast<TagLib::ID3v2::UnsynchronizedLyricsFrame*>(f))
        {
          std::wstring text = detail::decodeTagLibString(uf->text());
          if (!text.empty())
            return text;
        }
      }
    }
  }

  if (auto* mp4 = dynamic_cast<TagLib::MP4::File*>(ref.file()))
  {
    if (auto* tag = mp4->tag())
    {
      auto const& items = tag->itemMap();
      auto it = items.find("\251lyr");
      if (it != items.end())
      {
        auto list = it->second.toStringList();
        if (!list.isEmpty())
        {
          std::wstring text = detail::decodeTagLibString(list.front());
          if (!text.empty())
            return text;
        }
      }
    }
  }

  auto props = ref.file()->properties();
  for (char const* key : {"LYRICS", "UNSYNCEDLYRICS", "SYNCEDLYRICS"})
  {
    auto it = props.find(key);
    if (it != props.end() && !it->second.isEmpty())
    {
      std::wstring text = detail::decodeTagLibString(it->second.front());
      if (!text.empty())
        return text;
    }
  }

  return std::nullopt;
}

ReplayGainInfo readReplayGain(std::filesystem::path const& path)
{
  ReplayGainInfo info;
  TagLib::FileRef ref(path.c_str(), false);
  if (ref.isNull() || !ref.file())
    return info;

  auto parseDb = [](std::string const& s) -> std::optional<float> {
    char const* start = s.c_str();
    while (*start == ' ' || *start == '\t')
      ++start;
    if (*start == '\0')
      return std::nullopt;
    char* end = nullptr;
    float const val = std::strtof(start, &end);
    if (end == start)
      return std::nullopt;
    return val;
  };

  auto props = ref.file()->properties();
  for (auto const& kv : props)
  {
    if (kv.second.isEmpty())
      continue;
    std::string key = kv.first.to8Bit(true);
    for (char& ch : key)
      ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));

    std::string const val_str = kv.second.front().to8Bit(true);
    if (key == "REPLAYGAIN_TRACK_GAIN")
      info.track_gain_db = parseDb(val_str);
    else if (key == "REPLAYGAIN_TRACK_PEAK")
      info.track_peak = parseDb(val_str);
    else if (key == "REPLAYGAIN_ALBUM_GAIN")
      info.album_gain_db = parseDb(val_str);
    else if (key == "REPLAYGAIN_ALBUM_PEAK")
      info.album_peak = parseDb(val_str);
  }
  return info;
}

std::wstring formatDisplayTitle(
    std::filesystem::path const& path,
    TrackMetadata const& meta)
{
  if (!meta.artist.empty() && !meta.title.empty())
    return meta.artist + L" - " + meta.title;
  if (!meta.title.empty())
    return meta.title;
  return path.stem().wstring();
}

} // namespace tt::audio
