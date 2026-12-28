#include "visual/dream_hd.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>

namespace tt::visual::dream {
namespace detail {

constexpr float kPi = 3.14159265358979323846f;
constexpr int kTimeBtwChg = 300;
constexpr float kSwitchMult = 19.0f / 20.0f;

constexpr int kGmlCircle = 0;
constexpr int kGmlHline = 1;
constexpr int kGmlVline = 2;

constexpr int kGmlBleuBlanc = 0;
constexpr int kGmlRed = 1;
constexpr int kGmlOrangeV = 2;
constexpr int kGmlOrangeJ = 3;
constexpr int kGmlVert = 4;
constexpr int kGmlBleu = 5;
constexpr int kGmlBlack = 6;

constexpr int kNormalMode = 0;
constexpr int kWaveMode = 1;
constexpr int kCrystalBallMode = 2;
constexpr int kScrunchMode = 3;
constexpr int kWaterMode = 5;
constexpr int kHypercos1Mode = 6;
constexpr int kHypercos2Mode = 7;

constexpr int kModMer = 0;
constexpr int kModFeu = 1;

constexpr int kChBleu = 0;
constexpr int kChVert = 1;
constexpr int kChRouge = 2;
constexpr int kChAlpha = 3;

constexpr int kMaxDepth2 = 10;
constexpr int kMaxDepth3 = 6;
constexpr int kMaxDepth4 = 4;
constexpr int kMaxDepth5 = 2;

constexpr Color kBlack = {0, 0, 0};
constexpr Color kWhite = {0xff, 0xff, 0xff};
constexpr Color kYellow = {0xff, 0xff, 0x33};
constexpr Color kOrange = {0xff, 0xcc, 0x00};
constexpr Color kViolet = {0x55, 0x00, 0xff};

bool chance(int draw, int n, float step) {
  if (step == 1.0f)
    return draw % n == 0;
  return static_cast<float>(draw) < 32768.0f * (1.0f - std::pow(1.0f - 1.0f / static_cast<float>(n), step));
}

unsigned scaleRGB(unsigned rgb, float gain) {
  if (gain >= 1.0f)
    return rgb;
  unsigned result = 0;
  for (int k = 0; k < 24; k += 8)
    result |= static_cast<unsigned>(static_cast<float>((rgb >> k) & 255u) * gain + 0.5f) << k;
  return result;
}

std::pair<float, float> wavePoint(GMUnitPointer const& pt, float pcm) {
  float const v = 32.768f * pcm;
  return {pt.x + std::cos(pt.angle) * v, pt.y + std::sin(pt.angle) * v};
}

void genline(int id, float param, GMUnitPointer* l, int rx, int ry) {
  switch (id) {
    case kGmlHline:
      for (int i = 0; i < 512; ++i) {
        l[i].x = static_cast<float>(i * rx) / 512.0f;
        l[i].y = param;
        l[i].angle = kPi / 2.0f;
      }
      return;
    case kGmlVline:
      for (int i = 0; i < 512; ++i) {
        l[i].y = static_cast<float>(i * ry) / 512.0f;
        l[i].x = param;
        l[i].angle = 0.0f;
      }
      return;
    case kGmlCircle:
      for (int i = 0; i < 512; ++i) {
        float const angle = static_cast<float>(i) * (2.0f * kPi / 512.0f);
        l[i].angle = angle;
        l[i].x = static_cast<float>(rx) * 0.5f + param * std::cos(angle);
        l[i].y = static_cast<float>(ry) * 0.5f + param * std::sin(angle);
      }
      return;
    default:
      return;
  }
}

std::uint32_t getcouleur(int mode) {
  switch (mode) {
    case kGmlRed:
      return (230u << (kChRouge * 8)) | (120u << (kChVert * 8));
    case kGmlOrangeJ:
      return (120u << (kChVert * 8)) | (252u << (kChRouge * 8));
    case kGmlOrangeV:
      return (160u << (kChVert * 8)) | (236u << (kChRouge * 8)) | (40u << (kChBleu * 8));
    case kGmlBleuBlanc:
      return (40u << (kChBleu * 8)) | (220u << (kChRouge * 8)) | (140u << (kChVert * 8));
    case kGmlVert:
      return (200u << (kChVert * 8)) | (80u << (kChRouge * 8));
    case kGmlBleu:
      return (250u << (kChBleu * 8)) | (30u << (kChVert * 8)) | (80u << (kChRouge * 8));
    case kGmlBlack:
      return 0x10u << (kChBleu * 8);
    default:
      return 0;
  }
}

void goomLinesMove(GMLine* l, Random& rng, float step) {
  float const move = 1.0f - std::pow(0.975f, step);
  for (int i = 0; i < 512; ++i) {
    auto& p = l->points[i];
    auto const& target = l->points2[i];
    if (step == 1.0f) {
      p.x = (target.x + 39.0f * p.x) * 0.025f;
      p.y = (target.y + 39.0f * p.y) * 0.025f;
      p.angle = (target.angle + 39.0f * p.angle) * 0.025f;
    } else {
      p.x += (target.x - p.x) * move;
      p.y += (target.y - p.y) * move;
      p.angle += (target.angle - p.angle) * move;
    }
  }
  float const fade = 1.0f - std::pow(63.0f / 64.0f, step);
  l->color = 0;
  for (int i = 0; i < 4; ++i) {
    float& c = l->channels[i];
    c += (static_cast<float>((l->color2 >> (8 * i)) & 255u) - c) * fade;
    if (step == 1.0f)
      c = std::floor(c);
    l->color |= static_cast<unsigned>(c) << (8 * i);
  }
  l->power += l->powinc * step;
  if (l->power < -2.6f) {
    l->power = -2.6f;
    l->powinc = static_cast<float>(rng.bounded(20) + 10) * (1.0f / 600.0f);
  }
  if (l->power > 0.6f) {
    l->power = 0.6f;
    l->powinc = -static_cast<float>(rng.bounded(20) + 10) * (1.0f / 600.0f);
  }
}

void goomLinesSwitchTo(GMLine* gml, int id_dest, float param, int col) {
  genline(id_dest, param, gml->points2, gml->screenX, gml->screenY);
  gml->IDdest = id_dest;
  gml->param = param;
  gml->color2 = getcouleur(col);
}

unsigned char lighten(unsigned char value, float power) {
  float const t = std::exp(static_cast<float>(value) / 32.0f) + power;
  if (t > 0.0f) {
    int val = static_cast<int>(32.0f * std::log(t));
    if (val > 255)
      val = 255;
    if (val < 0)
      val = 0;
    return static_cast<unsigned char>(val);
  }
  return 0;
}

void lightencolor(unsigned* col, float power) {
  unsigned char* color = reinterpret_cast<unsigned char*>(col);
  color[0] = lighten(color[0], power);
  color[1] = lighten(color[1], power);
  color[2] = lighten(color[2], power);
  color[3] = lighten(color[3], power);
}

void goomLinesInit(GMLine* l, int rx, int ry, int id_src, float param_s, int coul_s,
                   int id_dest, float param_d, int coul_d) {
  l->nbPoints = 512;
  l->IDdest = id_dest;
  l->param = param_d;
  genline(id_src, param_s, l->points, rx, ry);
  genline(id_dest, param_d, l->points2, rx, ry);
  l->color = getcouleur(coul_s);
  for (int i = 0; i < 4; ++i)
    l->channels[i] = static_cast<float>((l->color >> (8 * i)) & 255u);
  l->color2 = getcouleur(coul_d);
  l->screenX = rx;
  l->screenY = ry;
  l->power = 0.0f;
  l->powinc = 0.01f;
  goomLinesSwitchTo(l, id_dest, param_d, coul_d);
}

} // namespace detail

LogicalSize dreamHDSize(int width, int height, int max_logical_pixels) {
  int const w = std::clamp(width, kMinLogicalDim, kMaxCanvasDim);
  int const h = std::clamp(height, kMinLogicalDim, kMaxCanvasDim);
  int const max_px = std::clamp(max_logical_pixels, kMinLogicalPixels, kMaxLogicalPixels);
  if (w * h <= max_px)
    return {w, h};

  float const scale = std::sqrt(static_cast<float>(max_px) / static_cast<float>(w * h));
  float const x = static_cast<float>(std::max(w, h)) * scale;
  float const y = static_cast<float>(std::min(w, h)) * scale;
  int longer = static_cast<int>(std::lround(x));
  int shorter = std::max(kMinLogicalDim, static_cast<int>(std::lround(y)));
  if (longer * shorter > max_px) {
    shorter = std::max(kMinLogicalDim, static_cast<int>(y));
    longer = std::min(static_cast<int>(x), max_px / shorter);
  }
  return w >= h ? LogicalSize{longer, shorter} : LogicalSize{shorter, longer};
}

Random::Random(std::uint32_t seed) : state(seed) {
  for (; position < 0x3fff; ++position)
    table[position] = static_cast<short>(next());
}

int Random::next() {
  state = state * 214013u + 2531011u;
  return static_cast<int>((state >> 16) & 32767u);
}

int Random::sample() { return table[position++ & 0x3fff]; }
int Random::bounded(int n) { return sample() % n; }
int Random::skipPair() {
  position = static_cast<std::uint16_t>(position + 2);
  return 0;
}

DreamIfs::DreamIfs(Random& r) : rng(r) {}
long DreamIfs::lrand() { return static_cast<long>(rng.next() & 0x7fffffff); }
int DreamIfs::nrand(int n) { return static_cast<int>(lrand() % n); }

float DreamIfs::gaussianOffset(float amplitude, float shape) {
  float const y = static_cast<float>(lrand()) * (1.0f / 32767.0f);
  float const numerator = amplitude * (1.0f - std::exp(-y * y * shape));
  return numerator / (1.0f - std::exp(-shape));
}

float DreamIfs::gaussRand(float center, float amplitude, float shape) {
  float const offset = gaussianOffset(amplitude, shape);
  return nrand(2) ? center + offset : center - offset;
}

void DreamIfs::randomSimis(Fractal* f, Similitude* cur, int i) {
  while (i--) {
    cur->c_x = gaussRand(0.0f, 0.8f, 4.0f);
    cur->c_y = gaussRand(0.0f, 0.8f, 4.0f);
    cur->r = gaussRand(f->r_mean, f->dr_mean, 3.0f);
    cur->r2 = gaussianOffset(f->dr2_mean, 2.0f);
    cur->A = gaussRand(0.0f, 360.0f, 4.0f) * (detail::kPi / 180.0f);
    cur->A2 = gaussRand(0.0f, 360.0f, 4.0f) * (detail::kPi / 180.0f);
    ++cur;
  }
}

void DreamIfs::initIfs(int width, int height) {
  Fractal* f = &fractal;
  int i = nrand(4) + 2;
  switch (i) {
    case 3:
      f->Depth = detail::kMaxDepth3;
      f->r_mean = 0.6f;
      f->dr_mean = 0.4f;
      f->dr2_mean = 0.3f;
      break;
    case 4:
      f->Depth = detail::kMaxDepth4;
      f->r_mean = 0.5f;
      f->dr_mean = 0.4f;
      f->dr2_mean = 0.3f;
      break;
    case 5:
      f->Depth = detail::kMaxDepth5;
      f->r_mean = 0.5f;
      f->dr_mean = 0.4f;
      f->dr2_mean = 0.3f;
      break;
    default:
    case 2:
      f->Depth = detail::kMaxDepth2;
      f->r_mean = 0.7f;
      f->dr_mean = 0.3f;
      f->dr2_mean = 0.4f;
      break;
  }
  f->Nb_Simi = i;
  f->Max_Pt = f->Nb_Simi - 1;
  for (int k = 0; k <= f->Depth + 2; ++k)
    f->Max_Pt *= f->Nb_Simi;
  f->points.resize(static_cast<size_t>(f->Max_Pt));
  f->Speed = 6;
  f->Width = width;
  f->Height = height;
  f->Cur_Pt = 0;
  f->Count = 0.0;
  f->Lx = (f->Width - 1) / 2;
  f->Ly = (f->Height - 1) / 2;
  f->Col = rng.next() % (width * height);
  randomSimis(f, f->Components, 5 * kMaxSimi);
}

void DreamIfs::transform(Similitude const* s, float xo, float yo, float& x, float& y) {
  xo = (xo - s->c_x) * s->r;
  yo = (yo - s->c_y) * s->r;
  float const xx = (xo - s->c_x) * s->r2;
  float const yy = (-yo - s->c_y) * s->r2;
  x = xo * s->Ct - yo * s->St + xx * s->Ct2 - yy * s->St2 + s->c_x;
  y = xo * s->St + yo * s->Ct + xx * s->St2 + yy * s->Ct2 + s->c_y;
}

void DreamIfs::trace(Fractal* f, float xo, float yo) {
  for (int i = 0; i < f->Nb_Simi; ++i) {
    float x = 0.0f;
    float y = 0.0f;
    transform(&f->Components[i], xo, yo, x, y);
    buf->x = static_cast<std::int32_t>(std::floor(static_cast<float>(f->Lx) * (1.0f + 0.5f * x)));
    buf->y = static_cast<std::int32_t>(std::floor(static_cast<float>(f->Ly) * (1.0f - 0.5f * y)));
    ++buf;
    ++cur_pt;
    constexpr float kThreshold = 1.0f / 256.0f;
    if (f->Depth && std::abs(x - xo) >= kThreshold && std::abs(y - yo) >= kThreshold) {
      --f->Depth;
      trace(f, x, y);
      ++f->Depth;
    }
  }
}

void DreamIfs::drawFractal() {
  Fractal* f = &fractal;
  for (int i = 0; i < f->Nb_Simi; ++i) {
    Similitude* cur = &f->Components[i];
    cur->Ct = std::cos(cur->A);
    cur->St = std::sin(cur->A);
    cur->Ct2 = std::cos(cur->A2);
    cur->St2 = std::sin(cur->A2);
  }
  cur_pt = 0;
  buf = f->points.data();
  for (int i = 0; i < f->Nb_Simi; ++i) {
    float const xo = f->Components[i].c_x;
    float const yo = f->Components[i].c_y;
    for (int j = 0; j < f->Nb_Simi; ++j) {
      if (i == j)
        continue;
      float x = 0.0f;
      float y = 0.0f;
      transform(&f->Components[j], xo, yo, x, y);
      trace(f, x, y);
    }
  }
  f->Cur_Pt = cur_pt;
}

IFSPoint* DreamIfs::drawIfs(int* nbpt) {
  Fractal* f = &fractal;
  int const last = 1000 / f->Speed;
  if (f->Count >= last && !has_pending) {
    randomSimis(f, pending, 2 * f->Nb_Simi);
    has_pending = true;
  }
  if (f->Count >= last + 1) {
    f->Count -= static_cast<double>(last + 1);
    Similitude* s = f->Components;
    Similitude* s1 = s + f->Nb_Simi;
    Similitude* s2 = s1 + f->Nb_Simi;
    Similitude* s3 = s2 + f->Nb_Simi;
    Similitude* s4 = s3 + f->Nb_Simi;
    for (int i = f->Nb_Simi; i; --i, ++s, ++s1, ++s2, ++s3, ++s4) {
      s2->c_x = 2.0f * s4->c_x - s3->c_x;
      s2->c_y = 2.0f * s4->c_y - s3->c_y;
      s2->r = 2.0f * s4->r - s3->r;
      s2->r2 = 2.0f * s4->r2 - s3->r2;
      s2->A = 2.0f * s4->A - s3->A;
      s2->A2 = 2.0f * s4->A2 - s3->A2;
      *s1 = *s4;
    }
    std::copy_n(pending, 2 * f->Nb_Simi, f->Components + 3 * f->Nb_Simi);
    has_pending = false;
  }
  float const t = static_cast<float>(f->Count);
  float const end = static_cast<float>(last * f->Speed) * 0.001f;
  float const u = t <= static_cast<float>(last)
                      ? (t * static_cast<float>(f->Speed)) * 0.001f
                      : end + (t - static_cast<float>(last)) * (1.0f - end);
  float const v_ = 1.0f - u;
  float const uu = u * u;
  float const vv = v_ * v_;
  float const u0 = vv * v_;
  float const u1 = 3.0f * vv * u;
  float const u2 = 3.0f * v_ * uu;
  float const u3 = u * uu;
  Similitude* s = f->Components;
  Similitude* s1 = s + f->Nb_Simi;
  Similitude* s2 = s1 + f->Nb_Simi;
  Similitude* s3 = s2 + f->Nb_Simi;
  Similitude* s4 = s3 + f->Nb_Simi;
  for (int i = f->Nb_Simi; i; --i, ++s, ++s1, ++s2, ++s3, ++s4) {
    s->c_x = u0 * s1->c_x + u1 * s2->c_x + u2 * s3->c_x + u3 * s4->c_x;
    s->c_y = u0 * s1->c_y + u1 * s2->c_y + u2 * s3->c_y + u3 * s4->c_y;
    s->r = u0 * s1->r + u1 * s2->r + u2 * s3->r + u3 * s4->r;
    s->r2 = u0 * s1->r2 + u1 * s2->r2 + u2 * s3->r2 + u3 * s4->r2;
    s->A = u0 * s1->A + u1 * s2->A + u2 * s3->A + u3 * s4->A;
    s->A2 = u0 * s1->A2 + u1 * s2->A2 + u2 * s3->A2 + u3 * s4->A2;
  }
  drawFractal();
  ++f->Col;
  *nbpt = cur_pt;
  return f->points.data();
}

void DreamIfs::ifsUpdate(LightLayer& layer, int increment, float step) {
  if (!initialized) {
    for (int i = 0; i < 4; ++i)
      col[i] = static_cast<float>((couleur >> (8 * i)) & 255u);
    initialized = true;
  } else {
    fractal.Count += static_cast<double>(step);
  }
  cycle += static_cast<double>(step);
  if (cycle >= 80.0)
    cycle -= 80.0;
  int shift = static_cast<int>(cycle / 10.0);
  if (shift >= 4)
    shift = 7 - shift;
  unsigned const light = layer.fractalLight(couleur, shift);
  int nbpt = 0;
  IFSPoint* points = drawIfs(&nbpt);
  for (int i = 0; i < nbpt; i += increment) {
    int const x = points[i].x;
    int const y = points[i].y;
    if (x > 0 && y > 0 && x < layer.canvas_width && y < layer.canvas_height)
      layer.overlay[static_cast<size_t>(x + y * layer.canvas_width)] = light;
  }

  if (just_changed >= 0.0)
    just_changed -= static_cast<double>(step);
  if (mode == detail::kModMer) {
    col[detail::kChBleu] += v[detail::kChBleu] * step;
    if (col[detail::kChBleu] > 255.0f) { col[detail::kChBleu] = 255.0f; v[detail::kChBleu] = -(rng.next() % 4) - 1; }
    if (col[detail::kChBleu] < 32.0f) { col[detail::kChBleu] = 32.0f; v[detail::kChBleu] = (rng.next() % 4) + 1; }
    col[detail::kChVert] += v[detail::kChVert] * step;
    if (col[detail::kChVert] > 200.0f) { col[detail::kChVert] = 200.0f; v[detail::kChVert] = -(rng.next() % 3) - 2; }
    if (col[detail::kChVert] > col[detail::kChBleu]) { col[detail::kChVert] = col[detail::kChBleu]; v[detail::kChVert] = v[detail::kChBleu]; }
    if (col[detail::kChVert] < 32.0f) { col[detail::kChVert] = 32.0f; v[detail::kChVert] = (rng.next() % 3) + 2; }
    col[detail::kChRouge] += v[detail::kChRouge] * step;
    if (col[detail::kChRouge] > 64.0f) { col[detail::kChRouge] = 64.0f; v[detail::kChRouge] = -(rng.next() % 4) - 1; }
    if (col[detail::kChRouge] < 0.0f) { col[detail::kChRouge] = 0.0f; v[detail::kChRouge] = (rng.next() % 4) + 1; }
    col[detail::kChAlpha] += v[detail::kChAlpha] * step;
    if (col[detail::kChAlpha] > 0.0f) { col[detail::kChAlpha] = 0.0f; v[detail::kChAlpha] = -(rng.next() % 4) - 1; }
    if (col[detail::kChAlpha] < 0.0f) { col[detail::kChAlpha] = 0.0f; v[detail::kChAlpha] = (rng.next() % 4) + 1; }
    if (col[detail::kChVert] > 32.0f && col[detail::kChRouge] < col[detail::kChVert] + 40.0f &&
        col[detail::kChVert] < col[detail::kChRouge] + 20.0f && col[detail::kChBleu] < 64.0f &&
        detail::chance(rng.next(), 20, step) && just_changed < 0.0) {
      mode = rng.next() % 3 ? detail::kModFeu : kModMerVer;
      just_changed = 250.0;
    }
  } else if (mode == kModMerVer) {
    col[detail::kChBleu] += v[detail::kChBleu] * step;
    if (col[detail::kChBleu] > 128.0f) { col[detail::kChBleu] = 128.0f; v[detail::kChBleu] = -(rng.next() % 4) - 1; }
    if (col[detail::kChBleu] < 16.0f) { col[detail::kChBleu] = 16.0f; v[detail::kChBleu] = (rng.next() % 4) + 1; }
    col[detail::kChVert] += v[detail::kChVert] * step;
    if (col[detail::kChVert] > 200.0f) { col[detail::kChVert] = 200.0f; v[detail::kChVert] = -(rng.next() % 3) - 2; }
    if (col[detail::kChVert] > col[detail::kChAlpha]) { col[detail::kChVert] = col[detail::kChAlpha]; v[detail::kChVert] = v[detail::kChAlpha]; }
    if (col[detail::kChVert] < 32.0f) { col[detail::kChVert] = 32.0f; v[detail::kChVert] = (rng.next() % 3) + 2; }
    col[detail::kChRouge] += v[detail::kChRouge] * step;
    if (col[detail::kChRouge] > 128.0f) { col[detail::kChRouge] = 128.0f; v[detail::kChRouge] = -(rng.next() % 4) - 1; }
    if (col[detail::kChRouge] < 0.0f) { col[detail::kChRouge] = 0.0f; v[detail::kChRouge] = (rng.next() % 4) + 1; }
    col[detail::kChAlpha] += v[detail::kChAlpha] * step;
    if (col[detail::kChAlpha] > 255.0f) { col[detail::kChAlpha] = 255.0f; v[detail::kChAlpha] = -(rng.next() % 4) - 1; }
    if (col[detail::kChAlpha] < 0.0f) { col[detail::kChAlpha] = 0.0f; v[detail::kChAlpha] = (rng.next() % 4) + 1; }
    if (col[detail::kChVert] > 32.0f && col[detail::kChRouge] < col[detail::kChVert] + 40.0f &&
        col[detail::kChVert] < col[detail::kChRouge] + 20.0f && col[detail::kChBleu] < 64.0f &&
        detail::chance(rng.next(), 20, step) && just_changed < 0.0) {
      mode = rng.next() % 3 ? detail::kModFeu : detail::kModMer;
      just_changed = 250.0;
    }
  } else if (mode == detail::kModFeu) {
    col[detail::kChBleu] += v[detail::kChBleu] * step;
    if (col[detail::kChBleu] > 64.0f) { col[detail::kChBleu] = 64.0f; v[detail::kChBleu] = -(rng.next() % 4) - 1; }
    if (col[detail::kChBleu] < 0.0f) { col[detail::kChBleu] = 0.0f; v[detail::kChBleu] = (rng.next() % 4) + 1; }
    col[detail::kChVert] += v[detail::kChVert] * step;
    if (col[detail::kChVert] > 200.0f) { col[detail::kChVert] = 200.0f; v[detail::kChVert] = -(rng.next() % 3) - 2; }
    if (col[detail::kChVert] > col[detail::kChRouge] + 20.0f) {
      col[detail::kChVert] = col[detail::kChRouge] + 20.0f;
      v[detail::kChVert] = -(rng.next() % 3) - 2;
      v[detail::kChRouge] = (rng.next() % 4) + 1;
      v[detail::kChBleu] = (rng.next() % 4) + 1;
    }
    if (col[detail::kChVert] < 0.0f) { col[detail::kChVert] = 0.0f; v[detail::kChVert] = (rng.next() % 3) + 2; }
    col[detail::kChRouge] += v[detail::kChRouge] * step;
    if (col[detail::kChRouge] > 255.0f) { col[detail::kChRouge] = 255.0f; v[detail::kChRouge] = -(rng.next() % 4) - 1; }
    if (col[detail::kChRouge] > col[detail::kChVert] + 40.0f) { col[detail::kChRouge] = col[detail::kChVert] + 40.0f; v[detail::kChRouge] = -(rng.next() % 4) - 1; }
    if (col[detail::kChRouge] < 0.0f) { col[detail::kChRouge] = 0.0f; v[detail::kChRouge] = (rng.next() % 4) + 1; }
    col[detail::kChAlpha] += v[detail::kChAlpha] * step;
    if (col[detail::kChAlpha] > 0.0f) { col[detail::kChAlpha] = 0.0f; v[detail::kChAlpha] = -(rng.next() % 4) - 1; }
    if (col[detail::kChAlpha] < 0.0f) { col[detail::kChAlpha] = 0.0f; v[detail::kChAlpha] = (rng.next() % 4) + 1; }
    if (col[detail::kChRouge] < 64.0f && col[detail::kChVert] > 32.0f && col[detail::kChVert] < col[detail::kChBleu] &&
        col[detail::kChBleu] > 32.0f && detail::chance(rng.next(), 20, step) && just_changed < 0.0) {
      mode = rng.next() % 2 ? detail::kModMer : kModMerVer;
      just_changed = 250.0;
    }
  }
  couleur = (static_cast<unsigned>(col[detail::kChAlpha]) << (detail::kChAlpha * 8)) |
            (static_cast<unsigned>(col[detail::kChBleu]) << (detail::kChBleu * 8)) |
            (static_cast<unsigned>(col[detail::kChVert]) << (detail::kChVert * 8)) |
            (static_cast<unsigned>(col[detail::kChRouge]) << (detail::kChRouge * 8));
}

FilterBase::FilterBase(Random& r, int w, int h)
    : rng(r), canvas_width(w), canvas_height(h) {
  p.width = w;
  p.height = h;
  p.cx = w / 2;
  p.cy = h - 1;
  p.speed = 127;
  p.mode = kAmuletteMode;
}

void FilterBase::initSine(int* table) {
  for (int i = 0; i < 65535; ++i)
    table[i] = static_cast<int>(1024.0 * std::sin(static_cast<double>(i) * 360.0 / 65534.0 * 3.141592 / 180.0) + 0.5);
  table[65535] = 0;
}

void FilterBase::configure(ZoomFilterData const* z, int incr, float mult, float step) {
  if (first || z) {
    if (z) {
      p.cx = z->middleX;
      p.cy = z->middleY;
      p.speed = z->reverse ? 256 - z->vitesse : z->vitesse;
      p.mode = z->mode;
      p.shear_x = z->hPlaneEffect;
      p.shear_y = z->vPlaneEffect;
      p.hyper_effect = z->hypercosEffect;
    }
    if (first)
      rng.position = static_cast<std::uint16_t>(rng.position + 4u * static_cast<unsigned>(canvas_height));
    if (p.mode == detail::kWaterMode)
      rng.position = static_cast<std::uint16_t>(rng.position + 6u * static_cast<unsigned>(canvas_width * canvas_height));
    else if (!z || z->noisify)
      rng.position = static_cast<std::uint16_t>(rng.position + 4u * static_cast<unsigned>(canvas_width * canvas_height));
    if (!p.rebuild) {
      p.old_blend = p.blend;
      p.rebuild = first ? 2 : 1;
    }
    first = false;
    p.blend = 0.0f;
  }
  p.blend = std::min(1.0f, p.blend + step * static_cast<float>(incr) / 65535.0f);
  if (mult != 1.0f)
    p.blend = 1.0f - (1.0f - p.blend) * std::pow(mult, step);
}

unsigned FilterBase::fractalLightBase(unsigned rgb, int shift) const {
  if (p.step < 1.0f)
    return detail::scaleRGB(rgb, p.step / static_cast<float>(1 << shift));
  return (rgb >> shift) & (0x01010101u * (255u >> shift));
}

LightLayer::LightLayer(Random& r, int w, int h)
    : FilterBase(r, w, h), cells(static_cast<size_t>(w * h), 0u) {
  overlay = cells.data();
}

void LightLayer::pointFilter(unsigned*, Color c, float rx, float ry, float tx, float ty, float phase) {
  float const x = static_cast<float>(p.cx) + rx * std::cos(phase / tx) + 1.0f;
  float const y = static_cast<float>(p.cy) + ry * std::sin(phase / ty) + 1.0f;
  if (x < 2.0f || y < 2.0f || x >= static_cast<float>(canvas_width - 1) || y >= static_cast<float>(canvas_height - 1))
    return;
  unsigned const rgb = (static_cast<unsigned>(c.r) << 16) | (static_cast<unsigned>(c.v) << 8) | static_cast<unsigned>(c.b);
  float const gain = std::min(1.0f, p.step);
  if (rgb)
    strokes.push_back({x, y, x, y, rgb, 0.82f, 0.90f * gain, 0.10f});
  strokes.push_back({x, y, x, y, 0xffffffu, 0.34f, 1.15f * gain, 0.035f});
}

unsigned LightLayer::fractalLight(unsigned rgb, int shift) {
  fractal_gain = p.step < 1.0f ? p.step / static_cast<float>(1 << shift) : 1.0f;
  return p.step < 1.0f ? rgb : fractalLightBase(rgb, shift);
}

void LightLayer::fractal(DreamIfs& ifs, int stride) {
  if (stride <= 0)
    return;
  auto& f = ifs.fractal;
  constexpr int kPrecision = 256;
  f.Lx *= kPrecision;
  f.Ly *= kPrecision;
  ifs.drawFractal();
  f.Lx /= kPrecision;
  f.Ly /= kPrecision;
  for (int i = 0; i < f.Cur_Pt; i += stride) {
    auto const& pt = f.points[static_cast<size_t>(i)];
    int const x = pt.x / kPrecision;
    int const y = pt.y / kPrecision;
    if (x <= 0 || x >= canvas_width || y <= 0 || y >= canvas_height)
      continue;
    unsigned const rgb = std::exchange(cells[static_cast<size_t>(y * canvas_width + x)], 0u) & 0xffffffu;
    if (!rgb)
      continue;
    float const a = static_cast<float>(pt.x) / static_cast<float>(kPrecision);
    float const b = static_cast<float>(pt.y) / static_cast<float>(kPrecision);
    strokes.push_back({a, b, a, b, rgb, 0.32f, 1.24f * fractal_gain, 0.085f});
  }
}

void LightLayer::wave(GMLine const& line, float const* pcm_interleaved) {
  unsigned color = line.color;
  detail::lightencolor(&color, line.power);
  float const gain = std::min(1.0f, p.step);
  float x = 0.0f;
  float y = 0.0f;
  for (int i = 0; i < 512; ++i) {
    float const raw = pcm_interleaved[2 * i];
    float const s = std::isfinite(raw) ? std::clamp(raw, -1.0f, 1.0f) : 0.0f;
    auto const [a, b] = detail::wavePoint(line.points[i], s);
    if (i > 0)
      strokes.push_back({x, y, a, b, color, 0.285f, gain, 0.065f});
    x = a;
    y = b;
  }
}

void initHDOpening(DreamIfs& ifs, Params& p, std::uint32_t seed) {
  std::mt19937 random(seed);
  auto pick = [&](int n) { return static_cast<int>(random() % static_cast<unsigned>(n)); };
  auto& f = ifs.fractal;
  f.Count = static_cast<double>(pick(1000 / f.Speed));

  ifs.mode = pick(3);
  int r = 0;
  int g = 0;
  int b = 0;
  if (ifs.mode == detail::kModMer) {
    r = pick(65);
    g = 32 + pick(137);
    b = 176 + pick(80);
  } else if (ifs.mode == detail::kModFeu) {
    g = 112 + pick(89);
    r = g + pick(41);
    b = pick(65);
  } else {
    r = pick(129);
    g = 140 + pick(61);
    b = pick(129);
  }
  ifs.couleur = 0xff000000u | static_cast<unsigned>((r << 16) | (g << 8) | b);
  for (int& val : ifs.v) {
    int const mag = 1 + pick(4);
    val = pick(2) ? mag : -mag;
  }

  constexpr int kCumulative[] = {7, 12, 16, 21, 23, 24, 26, 28};
  int const choice = pick(kCumulative[detail::kHypercos2Mode]);
  p.mode = detail::kNormalMode;
  while (choice >= kCumulative[p.mode])
    ++p.mode;
  int const speed = 2 + pick(7);
  p.speed = kStopSpeed + (pick(2) ? speed : -speed);
  p.cx = p.width / 2;
  p.cy = p.height / 2;
  switch (pick(8)) {
    case 0: p.cx = 0; break;
    case 1: p.cx = p.width - 1; break;
    case 2: p.cy = 0; break;
    case 3: p.cy = p.height - 1; break;
    case 4:
    case 5:
      p.cx = pick(p.width);
      p.cy = pick(p.height);
      break;
    default:
      break;
  }
}

DreamHDControl::DreamHDControl(LogicalSize size, std::uint32_t seed)
    : width(size.width), height(size.height), rng(seed), filter(rng, size.width, size.height), ifs(rng) {
  ifs.initIfs(width, height);
  detail::goomLinesInit(&line_left, width, height, detail::kGmlHline, static_cast<float>(height), detail::kGmlBlack,
                        detail::kGmlCircle, static_cast<float>(height * 2 / 5), detail::kGmlVert);
  detail::goomLinesInit(&line_right, width, height, detail::kGmlHline, 0.0f, detail::kGmlBlack,
                        detail::kGmlCircle, static_cast<float>(height / 5), detail::kGmlRed);
  initHDOpening(ifs, filter.p, seed);
}

DreamHDControl::DreamHDControl(int w, int h, int max_logical_pixels, std::uint32_t seed)
    : DreamHDControl(dreamHDSize(w, h, max_logical_pixels), seed) {}

float DreamHDControl::sample(float x) {
  return std::isfinite(x) ? std::clamp(x, -1.0f, 1.0f) : 0.0f;
}

void DreamHDControl::prepare(float const* pcm_interleaved, float dt_sec) {
  filter.strokes.clear();
  float peak = 0.0f;
  if (pcm_interleaved) {
    for (int i = 0; i < 512; ++i)
      peak = std::max(peak, sample(pcm_interleaved[2 * i]));
  }
  advanceControl(peak, dt_sec);
  filter.fractal(ifs, point_stride);
  if (show_lines && pcm_interleaved) {
    filter.wave(line_left, pcm_interleaved);
    filter.wave(line_right, pcm_interleaved + 1);
  }
}

void DreamHDControl::advanceControl(float peak, float dt_sec) {
  float const step = (std::isfinite(dt_sec) && dt_sec > 0.0f) ? 25.0f * dt_sec : 1.0f;
  filter.p.step = std::min(2.0f, step);
  filter.p.decay = std::pow(0.984375f, step);
  control(peak, std::min(4.0f, step));
}

void DreamHDControl::chooseAGoomLine(float* param1, float* param2, int* couleur, int* mode) {
  *mode = rng.bounded(3);
  switch (*mode) {
    case detail::kGmlCircle:
      if (rng.bounded(3) == 0) {
        *param1 = *param2 = 0.0f;
      } else if (rng.bounded(2)) {
        *param1 = 0.40f * static_cast<float>(height);
        *param2 = 0.20f * static_cast<float>(height);
      } else {
        *param1 = *param2 = static_cast<float>(height) * 0.25f;
      }
      break;
    case detail::kGmlHline:
      if (rng.bounded(4)) {
        *param1 = static_cast<float>(height) * (1.0f / 7.0f);
        *param2 = 6.0f * static_cast<float>(height) / 7.0f;
      } else {
        *param1 = *param2 = static_cast<float>(height) / 2.0f;
      }
      break;
    case detail::kGmlVline:
      if (rng.bounded(3)) {
        *param1 = static_cast<float>(width) / 7.0f;
        *param2 = 6.0f * static_cast<float>(width) / 7.0f;
      } else {
        *param1 = *param2 = static_cast<float>(width) / 2.0f;
      }
      break;
    default:
      break;
  }
  *couleur = rng.bounded(6);
}

void DreamHDControl::control(float peak, float step) {
  std::int64_t const now = static_cast<std::int64_t>(elapsed + 1e-6);
  auto crossed = [&](int period, int offset = 0) {
    return now >= offset && (now - offset) % period < now - previous_time;
  };
  constexpr int kForceMode = 0;
  float const point_width = static_cast<float>(width) * 0.4f;
  float const point_height = static_cast<float>(height) * 0.4f;
  int acceleration = static_cast<int>(peak * (32768.0f / 5000.0f));
  if (speed > 5.0f) {
    --acceleration;
    if (speed > 20.0f)
      --acceleration;
  }
  --acceleration;
  speed = std::clamp(speed + static_cast<float>(acceleration) * step, 0.0f, 40.0f);
  float expansion = (speed * 0.025f + peak * 6.5536f) / 1.5f;
  if (expansion > 1.5f)
    expansion = 1.5f;

  if (point_stride == 1 && decay_ifs <= 0.0 && detail::chance(rng.sample(), 200, step) &&
      decay_ifs < -300.0 && agoom > 0.0) {
    decay_ifs = 200.0;
  }
  bool const fading = decay_ifs > 0.0;
  decay_ifs -= static_cast<double>(step);
  if (fading)
    point_stride = decay_ifs > 1e-6 ? 1 + 2 * static_cast<int>(200.0 - decay_ifs + 1e-6) : 0;
  if (point_stride == 0 && detail::chance(rng.sample(), 200, step) && agoom > 0.0 && decay_ifs < -100.0)
    recay_ifs = 5.0;
  if (recay_ifs > 0.0) {
    recay_ifs = std::max(0.0, recay_ifs - static_cast<double>(step));
    point_stride = 1 + 2 * static_cast<int>(std::ceil(recay_ifs - 1e-6));
  }
  if (point_stride > 0)
    ifs.ifsUpdate(filter, point_stride, step);
  if (point_stride != 1) {
    for (int i = 1; i * 15 <= static_cast<int>(speed) + 15; ++i) {
      float const fi = static_cast<float>(i);
      phase += (speed + 1.0f) * step;
      filter.pointFilter(filter.overlay, detail::kYellow,
                         (point_width - 6.0f) * expansion + 5.0f,
                         (point_height - 6.0f) * expansion + 5.0f,
                         fi * 152.0f, 128.0f, phase + fi * 2032.0f);
      filter.pointFilter(filter.overlay, detail::kOrange,
                         ((point_width * 0.5f) * expansion) / fi + 10.0f * fi,
                         ((point_height * 0.5f) * expansion) / fi + 10.0f * fi,
                         96.0f, fi * 80.0f, phase / fi);
      filter.pointFilter(filter.overlay, detail::kViolet,
                         ((point_height / 3.0f + 5.0f) * expansion) / fi + 10.0f * fi,
                         ((point_height / 3.0f + 5.0f) * expansion) / fi + 10.0f * fi,
                         fi + 122.0f, 134.0f, phase / fi);
      filter.pointFilter(filter.overlay, detail::kBlack,
                         (point_height / 3.0f) * expansion + 20.0f,
                         (point_height / 3.0f) * expansion + 20.0f,
                         58.0f, fi * 66.0f, phase / fi);
      filter.pointFilter(filter.overlay, detail::kWhite,
                         (point_height * expansion + 10.0f * fi) / fi,
                         (point_height * expansion + 10.0f * fi) / fi,
                         66.0f, 74.0f, phase + fi * 500.0f);
    }
  }

  ZoomFilterData* pzfd = nullptr;
  cooldown = std::max(0.0, cooldown - static_cast<double>(step));
  agoom = std::max(0.0, agoom - static_cast<double>(step));
  if (acceleration > trigger_threshold || acceleration < -trigger_threshold ||
      kForceMode > 0 || nombre_cddc > detail::kTimeBtwChg) {
    trigger_count += step;
    agoom = 20.0;
    switch (rng.bounded(28)) {
      case 0:
      case 10:
        zfd.hypercosEffect = rng.bounded(2);
        [[fallthrough]];
      case 13:
      case 20:
      case 21:
        zfd.mode = detail::kWaveMode;
        zfd.reverse = 0;
        zfd.waveEffect = (rng.bounded(3) == 0);
        if (rng.bounded(2))
          zfd.vitesse = (zfd.vitesse + 127) >> 1;
        break;
      case 1:
      case 11:
        zfd.mode = detail::kCrystalBallMode;
        zfd.waveEffect = 0;
        zfd.hypercosEffect = 0;
        break;
      case 2:
      case 12:
        zfd.mode = kAmuletteMode;
        zfd.waveEffect = (rng.bounded(3) == 0);
        zfd.hypercosEffect = (rng.bounded(3) == 0);
        break;
      case 3:
        zfd.mode = detail::kWaterMode;
        zfd.waveEffect = 0;
        zfd.hypercosEffect = 0;
        break;
      case 4:
      case 14:
        zfd.mode = detail::kScrunchMode;
        zfd.waveEffect = 0;
        zfd.hypercosEffect = 0;
        break;
      case 5:
      case 15:
        zfd.mode = detail::kHypercos1Mode;
        zfd.waveEffect = 0;
        zfd.hypercosEffect = (rng.bounded(3) == 0);
        break;
      case 6:
      case 16:
        zfd.mode = detail::kHypercos2Mode;
        zfd.waveEffect = 0;
        zfd.hypercosEffect = 0;
        break;
      case 7:
      case 17:
        zfd.mode = detail::kCrystalBallMode;
        zfd.waveEffect = (rng.bounded(4) == 0);
        zfd.hypercosEffect = rng.bounded(2);
        break;
      case 8:
      case 18:
      case 19:
        zfd.mode = detail::kScrunchMode;
        zfd.waveEffect = 1;
        zfd.hypercosEffect = 1;
        break;
      default:
        zfd.mode = detail::kNormalMode;
        zfd.waveEffect = 0;
        zfd.hypercosEffect = 0;
        break;
    }
  }

  if (cooldown == 0.0) {
    if (acceleration > trigger_threshold || acceleration < -trigger_threshold) {
      ++goomvar;
      cooldown = 50.0;
      std::uint32_t const newvit = static_cast<std::uint32_t>(kStopSpeed - static_cast<int>(speed) / 2);
      if (zfd.reverse && crossed(13) && (rng.next() % 5 == 0)) {
        zfd.reverse = 0;
        zfd.vitesse = kStopSpeed - 2;
        cooldown = 75.0;
      }
      if (rng.bounded(10) == 0) {
        zfd.reverse = 1;
        cooldown = 100.0;
      }
      if (rng.bounded(10) == 0)
        zfd.vitesse = kStopSpeed - 1;
      if (rng.bounded(12) == 0)
        zfd.vitesse = kStopSpeed + 1;
      switch (rng.bounded(25)) {
        case 0:
        case 3:
        case 6:
          zfd.middleY = height - 1;
          zfd.middleX = width / 2;
          break;
        case 1:
        case 4:
          zfd.middleX = width - 1;
          break;
        case 2:
        case 5:
          zfd.middleX = 1;
          break;
        default:
          zfd.middleY = height / 2;
          zfd.middleX = width / 2;
          break;
      }
      if (zfd.mode == detail::kWaterMode) {
        zfd.middleX = width / 2;
        zfd.middleY = height / 2;
      }
      std::uint32_t const vtmp = static_cast<std::uint32_t>(rng.bounded(15));
      switch (vtmp) {
        case 0:
          zfd.vPlaneEffect = rng.skipPair();
          zfd.hPlaneEffect = rng.skipPair();
          break;
        case 3:
          zfd.vPlaneEffect = 0;
          zfd.hPlaneEffect = rng.skipPair();
          break;
        case 4:
        case 5:
        case 6:
        case 7:
          zfd.vPlaneEffect = rng.skipPair();
          zfd.hPlaneEffect = -zfd.vPlaneEffect;
          break;
        case 8:
          zfd.hPlaneEffect = 5 + rng.bounded(8);
          zfd.vPlaneEffect = -zfd.hPlaneEffect;
          break;
        case 9:
          zfd.vPlaneEffect = 5 + rng.bounded(8);
          zfd.hPlaneEffect = -zfd.hPlaneEffect;
          break;
        case 13:
          zfd.hPlaneEffect = 0;
          zfd.vPlaneEffect = rng.skipPair();
          break;
        case 14:
          zfd.hPlaneEffect = rng.skipPair();
          zfd.vPlaneEffect = rng.skipPair();
          break;
        default:
          if (vtmp < 10) {
            zfd.vPlaneEffect = 0;
            zfd.hPlaneEffect = 0;
          }
          break;
      }
      if (rng.bounded(5) != 0) {
        zfd.noisify = 0;
      } else {
        zfd.noisify = static_cast<char>(rng.bounded(3) + 2);
        cooldown *= 2.0;
      }
      if (zfd.mode == kAmuletteMode) {
        zfd.vPlaneEffect = 0;
        zfd.hPlaneEffect = 0;
        zfd.noisify = 0;
      }
      if (zfd.middleX == 1 || zfd.middleX == width - 1) {
        zfd.vPlaneEffect = 0;
        zfd.hPlaneEffect = rng.bounded(2) ? 0 : zfd.hPlaneEffect;
      }
      if (newvit < static_cast<std::uint32_t>(zfd.vitesse)) {
        pzfd = &zfd;
        if ((newvit < static_cast<std::uint32_t>(kStopSpeed - 7) && zfd.vitesse < kStopSpeed - 6 && crossed(3)) ||
            rng.bounded(40) == 0) {
          rng.skipPair();
          zfd.vitesse = kStopSpeed;
          zfd.reverse = !zfd.reverse;
        } else {
          zfd.vitesse = (static_cast<int>(newvit) + zfd.vitesse * 4) / 5;
        }
        cooldown += 50.0;
      }
      if (cooldown > 150.0) {
        switch_incr = kSwitchIncr;
        switch_mult = 1.0f;
      }
    }
    if (detail::chance(rng.sample(), 700, step)) {
      pzfd = &zfd;
      zfd.vitesse = kStopSpeed - 1;
      zfd.pertedec = 8;
      zfd.sqrtperte = 16;
      goomvar = 1;
      cooldown += 50.0;
      switch_incr = kSwitchIncr;
      switch_mult = 1.0f;
    }
  }

  if (speed < 1.0f && zfd.vitesse < kStopSpeed - 4 && crossed(16)) {
    pzfd = &zfd;
    zfd.vitesse += 3;
    zfd.pertedec = 8;
    zfd.sqrtperte = 16;
    goomvar = 0;
  }
  if (crossed(73) && zfd.vitesse < kStopSpeed - 5) {
    pzfd = &zfd;
    ++zfd.vitesse;
  }
  if (crossed(101) && zfd.pertedec == 7) {
    pzfd = &zfd;
    zfd.pertedec = 8;
    zfd.sqrtperte = 16;
  }

  if (pzfd) {
    nombre_cddc = 0.0;
    switch_incr = kSwitchIncr;
    int dif = zfd.vitesse - exvit;
    if (dif < 0)
      dif = -dif;
    if (dif > 2)
      switch_incr *= (dif + 2) / 2;
    exvit = zfd.vitesse;
    switch_mult = 1.0f;
    if (acceleration > trigger_threshold && trigger_count < 2.0f) {
      switch_incr = 0;
      switch_mult = detail::kSwitchMult;
    }
  } else {
    if (nombre_cddc > detail::kTimeBtwChg) {
      pzfd = &zfd;
      nombre_cddc = 0.0;
    } else {
      nombre_cddc += static_cast<double>(step);
    }
  }

  filter.configure(pzfd, switch_incr, switch_mult, step);

  if (line_mode != kDrawLines)
    line_mode = std::max(0.0, line_mode - static_cast<double>(step));
  if (agoom > 0.0 && trigger_count > 2.0f && crossed(120) && rng.bounded(3) == 0) {
    if (line_mode == 0.0) {
      line_mode = kDrawLines;
    } else if (line_mode == kDrawLines) {
      float param1 = 0.0f;
      float param2 = 0.0f;
      int couleur = 0;
      int mode = 0;
      line_mode -= static_cast<double>(step);
      chooseAGoomLine(&param1, &param2, &couleur, &mode);
      detail::goomLinesSwitchTo(&line_left, mode, param1, detail::kGmlBlack);
      detail::goomLinesSwitchTo(&line_right, mode, param2, detail::kGmlBlack);
    }
  }
  show_lines = (line_mode != 0.0) || (agoom > 15.0);
  if (show_lines) {
    line_right.power = line_left.power;
    detail::goomLinesMove(&line_left, rng, step);
    detail::goomLinesMove(&line_right, rng, step);
    if (crossed(101, 9) && rng.bounded(3) == 1 && (line_mode == 0.0 || line_mode == kDrawLines)) {
      float param1 = 0.0f;
      float param2 = 0.0f;
      int couleur = 0;
      int mode = 0;
      chooseAGoomLine(&param1, &param2, &couleur, &mode);
      detail::goomLinesSwitchTo(&line_left, mode, param1, couleur);
      detail::goomLinesSwitchTo(&line_right, mode, param2, 5 - couleur);
    }
  }

  ++cycle;
  previous_time = now;
  elapsed += static_cast<double>(step);
  if (static_cast<std::int64_t>(elapsed + 1e-6) / 100 != now / 100) {
    if (trigger_count > 15.0f)
      ++trigger_threshold;
    else if (trigger_count == 0.0f && trigger_threshold > 1)
      --trigger_threshold;
    trigger_count = 0.0f;
  }
}

} // namespace tt::visual::dream
