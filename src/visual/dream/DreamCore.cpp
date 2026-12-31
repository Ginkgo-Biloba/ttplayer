// 基于 Goom 1.9.3 与 TTPlayerRebuild/TTPlayerComm 的 adapt_dream.py。
// 上游提交 87a8998fbed28e05372305a5dc0762335933f869，许可与原作者声明见文件末尾。
#include "DreamCore.hpp"
#include <algorithm>
#include <cstddef>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <new>
#include <random>
#include <stdexcept>
#include <utility>
#include <vector>

namespace lab {
namespace {
static_assert(sizeof(int) == 4 && sizeof(unsigned) == 4);
constexpr float pi = 3.14159265358979323846f;

// 旧版 MSVC 生成 15 位数。分形直接取随机数，其余效果还会循环使用一张表。
struct Random {
  uint32_t state;
  short table[0x4000] = {};
  unsigned short position = 0;
  int next() {
    state = state * 214013u + 2531011u;
    return (state >> 16) & 32767;
  }
  explicit Random(uint32_t seed) : state(seed) {
    // 重建版将表尾未定义值固定为零，第一次从表尾取值。
    for (; position < 0x3fff; ++position)
      table[position] = short(next());
  }
  int sample() { return table[position++ & 0x3fff]; }
  int bounded(int n) { return sample() % n; }
  // 原版两次读取同一表项，相减抵消，但位置仍前进两格。
  int skipPair() {
    position += 2;
    return 0;
  }
};
// 将每 40 ms 一次的独立抽签换算到当前帧。整步沿用旧取模，保留固定种子回放。
inline bool chance(int draw, int n, float step) {
  if (step == 1.0f)
    return draw % n == 0;
  return draw < 32768.0f * (1.0f - std::pow(1.0f - 1.0f / n, step));
}

// 让一秒内注入的光量不会随着刷新率成倍增加。
inline unsigned scaleRGB(unsigned rgb, float gain) {
  if (gain >= 1.0f)
    return rgb;
  unsigned result = 0;
  for (int k = 0; k < 24; k += 8)
    result |= unsigned(float((rgb >> k) & 255) * gain + 0.5f) << k;
  return result;
}

static unsigned saturating_add(unsigned a, unsigned b) {
  unsigned r = 0;
  for (int i = 0; i < 4; ++i) {
    unsigned c = ((a >> (i * 8)) & 255) + ((b >> (i * 8)) & 255);
    r |= (c > 255 ? 255 : c) << (i * 8);
  }
  return r;
}

typedef uint32_t guint32;
typedef int32_t gint32;

#define ROUGE 2
#define VERT 1
#define BLEU 0
#define ALPHA 3
#define NB_FX 8
#define EFFECT_DISTORS 4
#define STOP_SPEED 128
#define TIME_BTW_CHG 300

typedef unsigned int Uint;

typedef struct {
  unsigned short r, v, b;
} Color;

typedef struct _GMUNITPOINTER {
  float x;
  float y;
  float angle;
} GMUnitPointer;

// 两个版本使用同一波形坐标。经典版在画线前取整，高清版保留小数。
inline std::pair<float, float> wavePoint(const GMUnitPointer &pt, float pcm) {
  const float v = 32.768f * pcm;
  return {pt.x + std::cos(pt.angle) * v, pt.y + std::sin(pt.angle) * v};
}

typedef struct _GMLINE {

  GMUnitPointer points[512];
  GMUnitPointer points2[512];
  int IDdest;
  float param;

  int nbPoints;
  guint32 color;
  guint32 color2;
  float channels[4]{};

  int screenX;
  int screenY;

  float power;
  float powinc;
} GMLine;

#define GML_CIRCLE 0

#define GML_HLINE 1

#define GML_VLINE 2

#define GML_BLEUBLANC 0
#define GML_RED 1
#define GML_ORANGE_V 2
#define GML_ORANGE_J 3
#define GML_VERT 4
#define GML_BLEU 5
#define GML_BLACK 6

typedef struct {
  int vitesse;
  unsigned char pertedec;
  unsigned char sqrtperte;
  int middleX, middleY;
  char reverse;
  char mode;
  int hPlaneEffect;
  int vPlaneEffect;

  int waveEffect;
  int hypercosEffect;

  char noisify;
} ZoomFilterData;

#define NORMAL_MODE 0
#define WAVE_MODE 1
#define CRYSTAL_BALL_MODE 2
#define SCRUNCH_MODE 3
#define AMULETTE_MODE 4
#define WATER_MODE 5
#define HYPERCOS1_MODE 6
#define HYPERCOS2_MODE 7

typedef struct _ifsPoint {
  gint32 x, y;
} IFSPoint;

const Color BLACK = {0, 0, 0};
const Color WHITE = {0xff, 0xff, 0xff};
const Color YELLOW = {0xff, 0xff, 0x33};
const Color ORANGE = {0xff, 0xcc, 0x00};
const Color VIOLET = {0x55, 0x00, 0xff};

// 波形沿基线的法向偏移。颜色相加时逐通道饱和，避免溢出串色。
static void draw_line(unsigned *data, int x1, int y1, int x2, int y2, int col, int screenx,
                      int screeny) {
  int x, y, dx, dy;
  // 保留旧版在行尾跨到下一行的行为。先检查线性下标，再访问缓冲区。
  const auto add = [&](int x, int y) {
    int pos = y * screenx + x;
    if (unsigned(pos) < unsigned(screenx * screeny))
      data[pos] = saturating_add(data[pos], col);
  };
  if ((y1 < 0) && (y2 < 0))
    return;
  if (y1 < 0) {
    x1 += (y1 * (x1 - x2)) / (y2 - y1);
    y1 = 0;
  }
  if (y2 < 0) {
    x2 += (y2 * (x1 - x2)) / (y2 - y1);
    y2 = 0;
  }
  if ((y1 >= screeny) && (y2 >= screeny))
    return;
  if (y1 >= screeny) {
    x1 -= ((screeny - y1) * (x1 - x2)) / (y2 - y1);
    y1 = screeny - 1;
  }
  if (y2 >= screeny) {
    x2 -= ((screeny - y2) * (x1 - x2)) / (y2 - y1);
    y2 = screeny - 1;
  }
  if ((x1 < 0) && (x2 < 0))
    return;
  if (x1 < 0) {
    y1 += (x1 * (y1 - y2)) / (x2 - x1);
    x1 = 0;
  }
  if (x2 < 0) {
    y2 += (x2 * (y1 - y2)) / (x2 - x1);
    x2 = 0;
  }
  if ((x1 >= screenx) && (x2 >= screenx))
    return;
  if (x1 >= screenx) {
    y1 -= ((screenx - x1) * (y1 - y2)) / (x2 - x1);
    x1 = screenx - 1;
  }
  if (x2 >= screenx) {
    y2 -= ((screenx - x2) * (y1 - y2)) / (x2 - x1);
    x2 = screenx - 1;
  }
  dx = x2 - x1;
  dy = y2 - y1;
  if (x1 > x2) {
    int tmp;
    tmp = x1;
    x1 = x2;
    x2 = tmp;
    tmp = y1;
    y1 = y2;
    y2 = tmp;
    dx = x2 - x1;
    dy = y2 - y1;
  }

  if (dx == 0) {
    if (y1 > y2)
      std::swap(y1, y2);
    for (y = y1; y <= y2; ++y)
      add(x1, y);
  } else if (dy == 0) {
    for (x = x1; x <= x2; ++x)
      add(x, y1);
  } else if (dy > dx || -dy > dx) {
    int step = dy > 0 ? 1 : -1;
    dx = dx * 65536 / (dy * step);
    x = (x1 + (step < 0)) * 65536;
    for (y = y1; y != y2 + step; y += step, x += dx)
      add(x >> 16, y);
  } else {
    dy = dy * 65536 / dx;
    y = y1 * 65536;
    for (x = x1; x <= x2; ++x, y += dy)
      add(x, y >> 16);
  }
}

void genline(int id, float param, GMUnitPointer *l, int rx, int ry) {
  int i;
  switch (id) {
  case GML_HLINE:
    for (i = 0; i < 512; i++) {
      l[i].x = ((float)i * rx) / 512.0f;
      l[i].y = param;
      l[i].angle = pi / 2.0f;
    }
    return;
  case GML_VLINE:
    for (i = 0; i < 512; i++) {
      l[i].y = ((float)i * ry) / 512.0f;
      l[i].x = param;
      l[i].angle = 0.0f;
    }
    return;
  case GML_CIRCLE:
    for (i = 0; i < 512; i++) {
      const float angle = i * (2.0f * pi / 512.0f);
      l[i].angle = angle;
      l[i].x = rx * 0.5f + param * std::cos(angle);
      l[i].y = ry * 0.5f + param * std::sin(angle);
    }
    return;
  }
}
guint32 getcouleur(int mode) {
  switch (mode) {
  case GML_RED:
    return (230 << (ROUGE * 8)) | (120 << (VERT * 8));
  case GML_ORANGE_J:
    return (120 << (VERT * 8)) | (252 << (ROUGE * 8));
  case GML_ORANGE_V:
    return (160 << (VERT * 8)) | (236 << (ROUGE * 8)) | (40 << (BLEU * 8));
  case GML_BLEUBLANC:
    return (40 << (BLEU * 8)) | (220 << (ROUGE * 8)) | (140 << (VERT * 8));
  case GML_VERT:
    return (200 << (VERT * 8)) | (80 << (ROUGE * 8));
  case GML_BLEU:
    return (250 << (BLEU * 8)) | (30 << (VERT * 8)) | (80 << (ROUGE * 8));
  case GML_BLACK:
    return 0x10 << (BLEU * 8);
  }
  return 0;
}
void goom_lines_move(GMLine *l, Random &rng, float step) {
  const float move = 1.0f - std::pow(0.975f, step);
  for (int i = 0; i < 512; i++) {
    auto &p = l->points[i];
    const auto &target = l->points2[i];
    if (step == 1.0f) {
      // 保留 25 Hz 时原有的浮点舍入顺序。
      p.x = (target.x + 39.0f * p.x) * 0.025f;
      p.y = (target.y + 39.0f * p.y) * 0.025f;
      p.angle = (target.angle + 39.0f * p.angle) * 0.025f;
    } else {
      p.x += (target.x - p.x) * move;
      p.y += (target.y - p.y) * move;
      p.angle += (target.angle - p.angle) * move;
    }
  }
  const float fade = 1.0f - std::pow(63.0f / 64.0f, step);
  l->color = 0;
  for (int i = 0; i < 4; ++i) {
    float &c = l->channels[i];
    c += (float((l->color2 >> (8 * i)) & 255) - c) * fade;
    if (step == 1.0f)
      c = std::floor(c);
    l->color |= unsigned(c) << (8 * i);
  }
  l->power += l->powinc * step;
  if (l->power < -2.6f) {
    l->power = -2.6f;
    l->powinc = (float)(rng.bounded(20) + 10) * (1.0f / 600.0f);
  }
  if (l->power > 0.6f) {
    l->power = 0.6f;
    l->powinc = -(float)(rng.bounded(20) + 10) * (1.0f / 600.0f);
  }
}
void goom_lines_switch_to(GMLine *gml, int IDdest, float param, int col) {
  genline(IDdest, param, gml->points2, gml->screenX, gml->screenY);
  gml->IDdest = IDdest;
  gml->param = param;
  gml->color2 = getcouleur(col);
}
inline unsigned char lighten(unsigned char value, float power) {
  int val = value;
  const float t = std::exp(val / 32.0f) + power;
  if (t > 0) {
    val = (int)(32.0f * std::log(t));
    if (val > 255)
      val = 255;
    if (val < 0)
      val = 0;
    return val;
  } else {
    return 0;
  }
}
void lightencolor(unsigned *col, float power) {
  unsigned char *color;
  color = (unsigned char *)col;
  *color = lighten(*color, power);
  color++;
  *color = lighten(*color, power);
  color++;
  *color = lighten(*color, power);
  color++;
  *color = lighten(*color, power);
}
void goom_lines_init(GMLine *l, int rx, int ry, int IDsrc, float paramS, int coulS, int IDdest,
                     float paramD, int coulD) {
  l->nbPoints = 512;
  l->IDdest = IDdest;
  l->param = paramD;
  genline(IDsrc, paramS, l->points, rx, ry);
  genline(IDdest, paramD, l->points2, rx, ry);
  l->color = getcouleur(coulS);
  for (int i = 0; i < 4; ++i)
    l->channels[i] = float((l->color >> (8 * i)) & 255);
  l->color2 = getcouleur(coulD);
  l->screenX = rx;
  l->screenY = ry;
  l->power = 0.0f;
  l->powinc = 0.01f;
  goom_lines_switch_to(l, IDdest, paramD, coulD);
}
// 经典版按整数像素画线，Metal 由 LightLayer 生成线段。
[[maybe_unused]] void goom_lines_draw(GMLine *line, const float data[512], unsigned int *p, float gain) {
  if (line != NULL) {
    guint32 color = line->color;
    lightencolor(&color, line->power);
    // 同一秒绘制更多次时，按时间分摊波形亮度。
    color = scaleRGB(color & 0xffffff, gain);
    int x = 0, y = 0;
    for (int i = 0; i < 512; ++i) {
      const auto [a, b] = wavePoint(line->points[i], data[i]);
      const int nextX = int(a), nextY = int(b);
      if (i)
        draw_line(p, x, y, nextX, nextY, color, line->screenX, line->screenY);
      x = nextX;
      y = nextY;
    }
  }
}

// IFS 分形。递归组合相似变换，随时间混合多组变换参数。
#define LRAND() ((long)(rng.next() & 0x7fffffff))
#define NRAND(n) ((int)(LRAND() % (n)))
#define MAX_SIMI 6
#define MAX_DEPTH_2 10
#define MAX_DEPTH_3 6
#define MAX_DEPTH_4 4
#define MAX_DEPTH_5 2
typedef struct Similitude_Struct SIMI;
typedef struct Fractal_Struct FRACTAL;
struct Similitude_Struct {
  float c_x, c_y;
  float r, r2, A, A2;
  float Ct, St, Ct2, St2;
};
struct Fractal_Struct {
  int Nb_Simi;
  SIMI Components[5 * MAX_SIMI];
  int Depth, Col;
  double Count; // 以 40 ms 为单位的曲线时间，保留跨段余量。
  int Speed;
  int Width, Height, Lx, Ly;
  float r_mean, dr_mean, dr2_mean;
  int Cur_Pt, Max_Pt;
  std::vector<IFSPoint> points;
};

struct DreamIfs {
  Random &rng;
  explicit DreamIfs(Random &r) : rng(r) {}
  FRACTAL fractal{};
  IFSPoint *Buf = NULL;
  int Cur_Pt = 0;
  float gaussianOffset(float amplitude, float shape) {
    const float y = LRAND() * (1.0f / 32767.0f);
    const float numerator = amplitude * (1.0f - std::exp(-y * y * shape));
    return numerator / (1.0f - std::exp(-shape));
  }
  float Gauss_Rand(float center, float amplitude, float shape) {
    const float offset = gaussianOffset(amplitude, shape);
    return NRAND(2) ? center + offset : center - offset;
  }
  void Random_Simis(FRACTAL *F, SIMI *Cur, int i) {
    while (i--) {
      Cur->c_x = Gauss_Rand(0.0f, 0.8f, 4.0f);
      Cur->c_y = Gauss_Rand(0.0f, 0.8f, 4.0f);
      Cur->r = Gauss_Rand(F->r_mean, F->dr_mean, 3.0f);
      Cur->r2 = gaussianOffset(F->dr2_mean, 2.0f);
      Cur->A = Gauss_Rand(0.0f, 360.0f, 4.0f) * (pi / 180.0f);
      Cur->A2 = Gauss_Rand(0.0f, 360.0f, 4.0f) * (pi / 180.0f);
      Cur++;
    }
  }
  void init_ifs(int width, int height) {
    int i;
    FRACTAL *Fractal = &fractal;
    i = (NRAND(4)) + 2;
    switch (i) {
    case 3:
      Fractal->Depth = MAX_DEPTH_3;
      Fractal->r_mean = 0.6f;
      Fractal->dr_mean = 0.4f;
      Fractal->dr2_mean = 0.3f;
      break;
    case 4:
      Fractal->Depth = MAX_DEPTH_4;
      Fractal->r_mean = 0.5f;
      Fractal->dr_mean = 0.4f;
      Fractal->dr2_mean = 0.3f;
      break;
    case 5:
      Fractal->Depth = MAX_DEPTH_5;
      Fractal->r_mean = 0.5f;
      Fractal->dr_mean = 0.4f;
      Fractal->dr2_mean = 0.3f;
      break;
    default:
    case 2:
      Fractal->Depth = MAX_DEPTH_2;
      Fractal->r_mean = 0.7f;
      Fractal->dr_mean = 0.3f;
      Fractal->dr2_mean = 0.4f;
      break;
    }
    Fractal->Nb_Simi = i;
    Fractal->Max_Pt = Fractal->Nb_Simi - 1;
    for (i = 0; i <= Fractal->Depth + 2; ++i)
      Fractal->Max_Pt *= Fractal->Nb_Simi;
    Fractal->points.resize(Fractal->Max_Pt);
    Fractal->Speed = 6;
    Fractal->Width = width;
    Fractal->Height = height;
    Fractal->Cur_Pt = 0;
    Fractal->Count = 0;
    Fractal->Lx = (Fractal->Width - 1) / 2;
    Fractal->Ly = (Fractal->Height - 1) / 2;
    Fractal->Col = rng.next() % (width * height);
    Random_Simis(Fractal, Fractal->Components, 5 * MAX_SIMI);
  }
  static void Transform(const SIMI *s, float xo, float yo, float &x, float &y) {
    xo = (xo - s->c_x) * s->r;
    yo = (yo - s->c_y) * s->r;
    const float xx = (xo - s->c_x) * s->r2;
    const float yy = (-yo - s->c_y) * s->r2;
    x = xo * s->Ct - yo * s->St + xx * s->Ct2 - yy * s->St2 + s->c_x;
    y = xo * s->St + yo * s->Ct + xx * s->St2 + yy * s->Ct2 + s->c_y;
  }
  void Trace(FRACTAL *F, float xo, float yo) {
    for (int i = 0; i < F->Nb_Simi; ++i) {
      float x, y;
      Transform(&F->Components[i], xo, yo, x, y);
      Buf->x = int(std::floor(F->Lx * (1.0f + 0.5f * x)));
      Buf->y = int(std::floor(F->Ly * (1.0f - 0.5f * y)));
      ++Buf;
      ++Cur_Pt;
      constexpr float threshold = 1.0f / 256.0f;
      if (F->Depth && std::abs(x - xo) >= threshold && std::abs(y - yo) >= threshold) {
        --F->Depth;
        Trace(F, x, y);
        ++F->Depth;
      }
    }
  }
  void Draw_Fractal() {
    FRACTAL *F = &fractal;
    int i, j;
    float x, y, xo, yo;
    SIMI *Cur, *Simi;
    for (Cur = F->Components, i = F->Nb_Simi; i; --i, Cur++) {
      Cur->Ct = std::cos(Cur->A);
      Cur->St = std::sin(Cur->A);
      Cur->Ct2 = std::cos(Cur->A2);
      Cur->St2 = std::sin(Cur->A2);
    }
    Cur_Pt = 0;
    Buf = F->points.data();
    for (Cur = F->Components, i = F->Nb_Simi; i; --i, Cur++) {
      xo = Cur->c_x;
      yo = Cur->c_y;
      for (Simi = F->Components, j = F->Nb_Simi; j; --j, Simi++) {
        if (Simi == Cur)
          continue;
        Transform(Simi, xo, yo, x, y);
        Trace(F, x, y);
      }
    }
    F->Cur_Pt = Cur_Pt;
  }
  // 最后一个参考帧就抽取下一段的随机控制点，保留 25 Hz 抽签顺序。
  // 高刷下仍需用旧控制点绘制剩余的曲线，跨段后再替换。
  SIMI pending[2 * MAX_SIMI]{};
  bool hasPending = false;
  IFSPoint *draw_ifs(int *nbpt) {
    int i;
    SIMI *S, *S1, *S2, *S3, *S4;
    FRACTAL *F = &fractal;
    // 以前依次绘制 0 至 166。最后不足一整步的曲线延伸到下一段的起点。
    const int last = 1000 / F->Speed;
    if (F->Count >= last && !hasPending) {
      Random_Simis(F, pending, 2 * F->Nb_Simi);
      hasPending = true;
    }
    if (F->Count >= last + 1) {
      F->Count -= last + 1;
      S = F->Components;
      S1 = S + F->Nb_Simi;
      S2 = S1 + F->Nb_Simi;
      S3 = S2 + F->Nb_Simi;
      S4 = S3 + F->Nb_Simi;
      for (i = F->Nb_Simi; i; --i, S++, S1++, S2++, S3++, S4++) {
        S2->c_x = 2.0f * S4->c_x - S3->c_x;
        S2->c_y = 2.0f * S4->c_y - S3->c_y;
        S2->r = 2.0f * S4->r - S3->r;
        S2->r2 = 2.0f * S4->r2 - S3->r2;
        S2->A = 2.0f * S4->A - S3->A;
        S2->A2 = 2.0f * S4->A2 - S3->A2;
        *S1 = *S4;
      }
      std::copy_n(pending, 2 * F->Nb_Simi, F->Components + 3 * F->Nb_Simi);
      hasPending = false;
    }
    const float t = float(F->Count);
    const float end = (last * F->Speed) * 0.001f;
    const float u = t <= last ? (t * F->Speed) * 0.001f : end + (t - last) * (1.0f - end);
    const float v = 1.0f - u;
    const float uu = u * u, vv = v * v;
    const float u0 = vv * v, u1 = 3.0f * vv * u;
    const float u2 = 3.0f * v * uu, u3 = u * uu;
    S = F->Components;
    S1 = S + F->Nb_Simi;
    S2 = S1 + F->Nb_Simi;
    S3 = S2 + F->Nb_Simi;
    S4 = S3 + F->Nb_Simi;
    for (i = F->Nb_Simi; i; --i, S++, S1++, S2++, S3++, S4++) {
      S->c_x = u0 * S1->c_x + u1 * S2->c_x + u2 * S3->c_x + u3 * S4->c_x;
      S->c_y = u0 * S1->c_y + u1 * S2->c_y + u2 * S3->c_y + u3 * S4->c_y;
      S->r = u0 * S1->r + u1 * S2->r + u2 * S3->r + u3 * S4->r;
      S->r2 = u0 * S1->r2 + u1 * S2->r2 + u2 * S3->r2 + u3 * S4->r2;
      S->A = u0 * S1->A + u1 * S2->A + u2 * S3->A + u3 * S4->A;
      S->A2 = u0 * S1->A2 + u1 * S2->A2 + u2 * S3->A2 + u3 * S4->A2;
    }
    Draw_Fractal();
    F->Col++;
    (*nbpt) = Cur_Pt;
    return F->points.data();
  }

  unsigned couleur = 0xc0c0c0c0u;
  int v[4] = {2, 4, 3, 2};
  float col[4]{};
#define MOD_MER 0
#define MOD_FEU 1
#define MOD_MERVER 2
  int mode = MOD_MERVER;
  double justChanged = 0;
  double cycle = 0;
  bool initialized = false;
  template <class Layer>
  void ifs_update(Layer &layer, int increment, float step) {
    if (!initialized) {
      for (int i = 0; i < 4; ++i)
        col[i] = float((couleur >> (8 * i)) & 255);
      initialized = true;
    } else {
      fractal.Count += step;
    }
    cycle += step;
    if (cycle >= 80)
      cycle -= 80;
    int shift = int(cycle / 10);
    if (shift >= 4)
      shift = 7 - shift;
    const unsigned light = layer.fractalLight(couleur, shift);
    int nbpt;
    IFSPoint *points = draw_ifs(&nbpt);
    for (int i = 0; i < nbpt; i += increment) {
      int x = points[i].x, y = points[i].y;
      if (x > 0 && y > 0 && x < layer.canvasWidth && y < layer.canvasHeight)
        layer.overlay[x + y * layer.canvasWidth] = light;
    }

    if (justChanged >= 0)
      justChanged -= step;
    if (mode == MOD_MER) {
      col[BLEU] += v[BLEU] * step;
      if (col[BLEU] > 255) {
        col[BLEU] = 255;
        v[BLEU] = -(rng.next() % 4) - 1;
      }
      if (col[BLEU] < 32) {
        col[BLEU] = 32;
        v[BLEU] = (rng.next() % 4) + 1;
      }
      col[VERT] += v[VERT] * step;
      if (col[VERT] > 200) {
        col[VERT] = 200;
        v[VERT] = -(rng.next() % 3) - 2;
      }
      if (col[VERT] > col[BLEU]) {
        col[VERT] = col[BLEU];
        v[VERT] = v[BLEU];
      }
      if (col[VERT] < 32) {
        col[VERT] = 32;
        v[VERT] = (rng.next() % 3) + 2;
      }
      col[ROUGE] += v[ROUGE] * step;
      if (col[ROUGE] > 64) {
        col[ROUGE] = 64;
        v[ROUGE] = -(rng.next() % 4) - 1;
      }
      if (col[ROUGE] < 0) {
        col[ROUGE] = 0;
        v[ROUGE] = (rng.next() % 4) + 1;
      }
      col[ALPHA] += v[ALPHA] * step;
      if (col[ALPHA] > 0) {
        col[ALPHA] = 0;
        v[ALPHA] = -(rng.next() % 4) - 1;
      }
      if (col[ALPHA] < 0) {
        col[ALPHA] = 0;
        v[ALPHA] = (rng.next() % 4) + 1;
      }
      if (((col[VERT] > 32) && (col[ROUGE] < col[VERT] + 40) && (col[VERT] < col[ROUGE] + 20) &&
           (col[BLEU] < 64) && chance(rng.next(), 20, step)) &&
          (justChanged < 0)) {
        mode = rng.next() % 3 ? MOD_FEU : MOD_MERVER;
        justChanged = 250;
      }
    } else if (mode == MOD_MERVER) {
      col[BLEU] += v[BLEU] * step;
      if (col[BLEU] > 128) {
        col[BLEU] = 128;
        v[BLEU] = -(rng.next() % 4) - 1;
      }
      if (col[BLEU] < 16) {
        col[BLEU] = 16;
        v[BLEU] = (rng.next() % 4) + 1;
      }
      col[VERT] += v[VERT] * step;
      if (col[VERT] > 200) {
        col[VERT] = 200;
        v[VERT] = -(rng.next() % 3) - 2;
      }
      if (col[VERT] > col[ALPHA]) {
        col[VERT] = col[ALPHA];
        v[VERT] = v[ALPHA];
      }
      if (col[VERT] < 32) {
        col[VERT] = 32;
        v[VERT] = (rng.next() % 3) + 2;
      }
      col[ROUGE] += v[ROUGE] * step;
      if (col[ROUGE] > 128) {
        col[ROUGE] = 128;
        v[ROUGE] = -(rng.next() % 4) - 1;
      }
      if (col[ROUGE] < 0) {
        col[ROUGE] = 0;
        v[ROUGE] = (rng.next() % 4) + 1;
      }
      col[ALPHA] += v[ALPHA] * step;
      if (col[ALPHA] > 255) {
        col[ALPHA] = 255;
        v[ALPHA] = -(rng.next() % 4) - 1;
      }
      if (col[ALPHA] < 0) {
        col[ALPHA] = 0;
        v[ALPHA] = (rng.next() % 4) + 1;
      }
      if (((col[VERT] > 32) && (col[ROUGE] < col[VERT] + 40) && (col[VERT] < col[ROUGE] + 20) &&
           (col[BLEU] < 64) && chance(rng.next(), 20, step)) &&
          (justChanged < 0)) {
        mode = rng.next() % 3 ? MOD_FEU : MOD_MER;
        justChanged = 250;
      }
    } else if (mode == MOD_FEU) {
      col[BLEU] += v[BLEU] * step;
      if (col[BLEU] > 64) {
        col[BLEU] = 64;
        v[BLEU] = -(rng.next() % 4) - 1;
      }
      if (col[BLEU] < 0) {
        col[BLEU] = 0;
        v[BLEU] = (rng.next() % 4) + 1;
      }
      col[VERT] += v[VERT] * step;
      if (col[VERT] > 200) {
        col[VERT] = 200;
        v[VERT] = -(rng.next() % 3) - 2;
      }
      if (col[VERT] > col[ROUGE] + 20) {
        col[VERT] = col[ROUGE] + 20;
        v[VERT] = -(rng.next() % 3) - 2;
        v[ROUGE] = (rng.next() % 4) + 1;
        v[BLEU] = (rng.next() % 4) + 1;
      }
      if (col[VERT] < 0) {
        col[VERT] = 0;
        v[VERT] = (rng.next() % 3) + 2;
      }
      col[ROUGE] += v[ROUGE] * step;
      if (col[ROUGE] > 255) {
        col[ROUGE] = 255;
        v[ROUGE] = -(rng.next() % 4) - 1;
      }
      if (col[ROUGE] > col[VERT] + 40) {
        col[ROUGE] = col[VERT] + 40;
        v[ROUGE] = -(rng.next() % 4) - 1;
      }
      if (col[ROUGE] < 0) {
        col[ROUGE] = 0;
        v[ROUGE] = (rng.next() % 4) + 1;
      }
      col[ALPHA] += v[ALPHA] * step;
      if (col[ALPHA] > 0) {
        col[ALPHA] = 0;
        v[ALPHA] = -(rng.next() % 4) - 1;
      }
      if (col[ALPHA] < 0) {
        col[ALPHA] = 0;
        v[ALPHA] = (rng.next() % 4) + 1;
      }
      if (((col[ROUGE] < 64) && (col[VERT] > 32) && (col[VERT] < col[BLEU]) && (col[BLEU] > 32) &&
           chance(rng.next(), 20, step)) &&
          (justChanged < 0)) {
        mode = rng.next() % 2 ? MOD_MER : MOD_MERVER;
        justChanged = 250;
      }
    }
    couleur = (unsigned(col[ALPHA]) << (ALPHA * 8)) | (unsigned(col[BLEU]) << (BLEU * 8)) |
              (unsigned(col[VERT]) << (VERT * 8)) | (unsigned(col[ROUGE]) << (ROUGE * 8));
  }
};

struct FilterBase {
  Random &rng;
  const int canvasWidth, canvasHeight;
  Params p;
  bool first = true;
  unsigned *overlay = nullptr;
  FilterBase(Random &r, int w, int h)
      : rng(r), canvasWidth(w), canvasHeight(h),
        p{w, h, w / 2, h - 1, 127, AMULETTE_MODE, 0, 0, 0, 0, 0, 0, 1, 1} {}

  static void initSine(int *table) {
    for (int i = 0; i < 65535; ++i)
      table[i] = int(1024 * std::sin(float(i) * 360 / 65534 * 3.141592f / 180) + 0.5f);
  }

  void configure(const ZoomFilterData *z, int incr, float mult, float step) {
    if (first || z) {
      if (z) {
        p.cx = z->middleX;
        p.cy = z->middleY;
        p.speed = z->reverse ? 256 - z->vitesse : z->vitesse;
        p.mode = z->mode;
        p.shearX = z->hPlaneEffect;
        p.shearY = z->vPlaneEffect;
        p.hyper = z->hypercosEffect;
      }
      // 原版的成对随机数相消。仍推进游标，保留切换顺序。
      if (first)
        rng.position += 4u * canvasHeight;
      if (p.mode == WATER_MODE)
        rng.position += 6u * canvasWidth * canvasHeight;
      else if (!z || z->noisify)
        rng.position += 4u * canvasWidth * canvasHeight;
      if (!p.rebuild) {
        p.oldBlend = p.blend;
        p.rebuild = first ? 2 : 1;
      }
      first = false;
      p.blend = 0;
    }
    p.blend = std::min(1.0f, p.blend + step * float(incr) / 65535.0f);
    if (mult != 1.0f)
      p.blend = 1.0f - (1.0f - p.blend) * std::pow(mult, step);
  }

  unsigned fractalLight(unsigned rgb, int shift) const {
    // 合并暗部调制和高刷增益，避免对同一颜色连续取整两次。
    if (p.step < 1.0f)
      return scaleRGB(rgb, p.step / (1 << shift));
    return (rgb >> shift) & (0x01010101u * (255u >> shift));
  }
  inline void setPixelRGB(Uint *buffer, Uint x, Uint y, Color c) {
    const unsigned rgb = (c.b << (BLEU * 8)) | (c.v << (VERT * 8)) | (c.r << (ROUGE * 8));
    buffer[y * canvasWidth + x] = scaleRGB(rgb, p.step);
  }
  void pointFilter(Uint *pix1, Color c, float t1, float t2, float t3, float t4, float cycle) {
    int x = int(p.cx + t1 * std::cos(cycle / t3));
    int y = int(p.cy + t2 * std::sin(cycle / t4));
    if ((x > 1) && (y > 1) && (x < canvasWidth - 2) && (y < canvasHeight - 2)) {
      setPixelRGB(pix1, x + 1, y, c);
      setPixelRGB(pix1, x, y + 1, c);
      setPixelRGB(pix1, x + 1, y + 1, WHITE);
      setPixelRGB(pix1, x + 2, y + 1, c);
      setPixelRGB(pix1, x + 1, y + 2, c);
    }
  }
};

template <class Filter> struct Controller {
  const int width, height;
  Random rng;
  Filter filter;
  DreamIfs ifs;
  unsigned cycle = 0;
  GMLine lineLeft{}, lineRight{};
  // elapsed 是累计的参考帧时间，cycle 只统计实际执行的帧数。
  double elapsed = 0;
  int64_t previousTime = -1;
  bool showLines = false;

  Controller(int w, int h, uint32_t seed)
      : width(w), height(h), rng(seed), filter(rng, w, h), ifs(rng) {
    ifs.init_ifs(width, height);
    goom_lines_init(&lineLeft, width, height, GML_HLINE, height, GML_BLACK, GML_CIRCLE,
                    height * 2 / 5, GML_VERT);
    goom_lines_init(&lineRight, width, height, GML_HLINE, 0, GML_BLACK, GML_CIRCLE, height / 5,
                    GML_RED);
  }
  // 保留跨帧的速度、冷却计数、滤镜模式和分形浓度。
  double cooldown = 0;
  int goomvar = 0;
  float triggerCount = 0;
  double agoom = 0;
  float phase = 0;
  float speed = 0;
#define DRAWLINES 70
  double lineMode = DRAWLINES;
  double nombreCDDC = 0;
  int pointStride = 1;
  double decay_ifs = 0;
  double recay_ifs = 0;
#define SWITCHMULT (19.0f / 20.0f)
#define SWITCHINCR 0xff
  float switchMult = 1.0f;
  int switchIncr = SWITCHINCR;
  int lastgoom = 0;
  char triggerThreshold = 2;
  ZoomFilterData zfd = {127, 8, 16, 1, 1, 0, NORMAL_MODE, 0, 0, 0, 0, 0};
  int exvit = 128;

  static float sample(float x) { return std::isfinite(x) ? std::clamp(x, -1.0f, 1.0f) : 0.0f; }

  // 每帧都更新当前音频、运动和几何。25 Hz 仅定义旧参数的时间单位。
  void advanceControl(float peak, float dt) {
    const float step = std::isfinite(dt) && dt > 0 ? 25.0f * dt : 1.0f;
    filter.p.step = std::min(2.0f, step);
    filter.p.decay = std::pow(0.984375f, step);
    // 长时间掉帧时限制单帧演化距离，避免生成多层已经过期的点云。
    control(peak, std::min(4.0f, step));
  }

  const uint32_t *advance(const float *left, const float *right, float dt, size_t count = 512,
                          size_t stride = 1) {
    float l[512]{}, r[512]{};
    float peak = 0;
    for (size_t i = 0; i < count; ++i) {
      l[i] = sample(left[i * stride]);
      r[i] = sample(right[i * stride]);
      peak = std::max(peak, l[i]);
    }
    advanceControl(peak, dt);
    auto &p = filter.p;
    if (showLines) {
      float gain = std::min(1.0f, p.step);
      goom_lines_draw(&lineLeft, l, filter.overlay, gain);
      goom_lines_draw(&lineRight, r, filter.overlay, gain);
    }
    auto result = filter.render();
    p.rebuild = 0;
    return result;
  }

  const uint32_t *stereo(const float *pcm, size_t frames, float dt) {
    const size_t count = pcm ? std::min<size_t>(frames, 512) : 0;
    return advance(pcm, count ? pcm + 1 : nullptr, dt, count, 2);
  }

  void control(float peak, float step) {
    // 只对周期事件做边界检测，不能让高刷下同一事件连续触发数帧。
    const int64_t now = int64_t(elapsed + 1e-6);
    auto crossed = [&](int period, int offset = 0) {
      return now >= offset && (now - offset) % period < now - previousTime;
    };
    constexpr int forceMode = 0;
    // 保留原版的左声道正峰值阈值，直接在归一化浮点域取样。
    int i;
    ZoomFilterData *pzfd;
    const float pointWidth = width * 0.4f, pointHeight = height * 0.4f;
    int acceleration = int(peak * (32768.0f / 5000.0f));
    if (speed > 5) {
      acceleration--;
      if (speed > 20)
        acceleration--;
    }
    acceleration--;
    speed = std::clamp(speed + acceleration * step, 0.0f, 40.0f);
    float expansion = (speed * 0.025f + peak * 6.5536f) / 1.5f;
    if (expansion > 1.5f)
      expansion = 1.5f;
    // 调整分形点群的抽样步长，并在当前缓冲中叠加参数轨迹。
    if (pointStride == 1 && decay_ifs <= 0 && chance(rng.sample(), 200, step) && decay_ifs < -300 && agoom > 0)
      decay_ifs = 200;
    const bool fading = decay_ifs > 0;
    decay_ifs -= step;
    if (fading)
      pointStride = decay_ifs > 1e-6 ? 1 + 2 * int(200 - decay_ifs + 1e-6) : 0;
    if (pointStride == 0 && chance(rng.sample(), 200, step) && agoom > 0 && decay_ifs < -100)
      recay_ifs = 5;
    if (recay_ifs > 0) {
      recay_ifs = std::max(0.0, recay_ifs - step);
      pointStride = 1 + 2 * int(std::ceil(recay_ifs - 1e-6));
    }
    if (pointStride > 0)
      ifs.ifs_update(filter, pointStride, step);
    if (pointStride != 1) {
      for (i = 1; i * 15 <= speed + 15; i++) {
        phase += (speed + 1) * step;
        filter.pointFilter(filter.overlay, YELLOW, ((pointWidth - 6.0f) * expansion + 5.0f),
                           ((pointHeight - 6.0f) * expansion + 5.0f), i * 152.0f, 128.0f,
                           phase + i * 2032);
        filter.pointFilter(filter.overlay, ORANGE, ((pointWidth / 2) * expansion) / i + 10.0f * i,
                           ((pointHeight / 2) * expansion) / i + 10.0f * i, 96.0f, i * 80.0f,
                           phase / i);
        filter.pointFilter(
            filter.overlay, VIOLET, ((pointHeight / 3 + 5.0f) * expansion) / i + 10.0f * i,
            ((pointHeight / 3 + 5.0f) * expansion) / i + 10.0f * i, i + 122.0f, 134.0f, phase / i);
        filter.pointFilter(filter.overlay, BLACK, ((pointHeight / 3) * expansion + 20.0f),
                           ((pointHeight / 3) * expansion + 20.0f), 58.0f, i * 66.0f, phase / i);
        filter.pointFilter(filter.overlay, WHITE, (pointHeight * expansion + 10.0f * i) / i,
                           (pointHeight * expansion + 10.0f * i) / i, 66.0f, 74.0f,
                           phase + i * 500);
      }
    }
    pzfd = NULL;
    // 自适应阈值和冷却时间共同决定是否切换变形模式。
    cooldown = std::max(0.0, cooldown - step);
    agoom = std::max(0.0, agoom - step);
    if ((acceleration > triggerThreshold) || (acceleration < -triggerThreshold) ||
        (forceMode > 0) || (nombreCDDC > TIME_BTW_CHG)) {
      triggerCount += step;
      agoom = 20;
      switch (rng.bounded(28)) {
      case 0:
      case 10:
        zfd.hypercosEffect = rng.bounded(2);
        [[fallthrough]];
      case 13:
      case 20:
      case 21:
        zfd.mode = WAVE_MODE;
        zfd.reverse = 0;
        zfd.waveEffect = (rng.bounded(3) == 0);
        if (rng.bounded(2))
          zfd.vitesse = (zfd.vitesse + 127) >> 1;
        break;
      case 1:
      case 11:
        zfd.mode = CRYSTAL_BALL_MODE;
        zfd.waveEffect = 0;
        zfd.hypercosEffect = 0;
        break;
      case 2:
      case 12:
        zfd.mode = AMULETTE_MODE;
        zfd.waveEffect = (rng.bounded(3) == 0);
        zfd.hypercosEffect = (rng.bounded(3) == 0);
        break;
      case 3:
        zfd.mode = WATER_MODE;
        zfd.waveEffect = 0;
        zfd.hypercosEffect = 0;
        break;
      case 4:
      case 14:
        zfd.mode = SCRUNCH_MODE;
        zfd.waveEffect = 0;
        zfd.hypercosEffect = 0;
        break;
      case 5:
      case 15:
        zfd.mode = HYPERCOS1_MODE;
        zfd.waveEffect = 0;
        zfd.hypercosEffect = (rng.bounded(3) == 0);
        break;
      case 6:
      case 16:
        zfd.mode = HYPERCOS2_MODE;
        zfd.waveEffect = 0;
        zfd.hypercosEffect = 0;
        break;
      case 7:
      case 17:
        zfd.mode = CRYSTAL_BALL_MODE;
        zfd.waveEffect = (rng.bounded(4) == 0);
        zfd.hypercosEffect = rng.bounded(2);
        break;
      case 8:
      case 18:
      case 19:
        zfd.mode = SCRUNCH_MODE;
        zfd.waveEffect = 1;
        zfd.hypercosEffect = 1;
        break;
      default:
        zfd.mode = NORMAL_MODE;
        zfd.waveEffect = 0;
        zfd.hypercosEffect = 0;
      }
    }
    if (cooldown == 0) {
      if ((acceleration > triggerThreshold) || (acceleration < -triggerThreshold)) {
        goomvar++;
        {
          guint32 vtmp;
          guint32 newvit;
          cooldown = 50;
          newvit = STOP_SPEED - int(speed) / 2;
          if ((zfd.reverse) && crossed(13) && (rng.next() % 5 == 0)) {
            zfd.reverse = 0;
            zfd.vitesse = STOP_SPEED - 2;
            cooldown = 75;
          }
          if (rng.bounded(10) == 0) {
            zfd.reverse = 1;
            cooldown = 100;
          }
          if (rng.bounded(10) == 0)
            zfd.vitesse = STOP_SPEED - 1;
          if (rng.bounded(12) == 0)
            zfd.vitesse = STOP_SPEED + 1;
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
          }
          if (zfd.mode == WATER_MODE) {
            zfd.middleX = width / 2;
            zfd.middleY = height / 2;
          }
          switch (vtmp = (rng.bounded(15))) {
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
          }
          if (rng.bounded(5) != 0)
            zfd.noisify = 0;
          else {
            zfd.noisify = rng.bounded(3) + 2;
            cooldown *= 2;
          }
          if (zfd.mode == AMULETTE_MODE) {
            zfd.vPlaneEffect = 0;
            zfd.hPlaneEffect = 0;
            zfd.noisify = 0;
          }
          if ((zfd.middleX == 1) || (zfd.middleX == width - 1)) {
            zfd.vPlaneEffect = 0;
            zfd.hPlaneEffect = rng.bounded(2) ? 0 : zfd.hPlaneEffect;
          }
          if (newvit < unsigned(zfd.vitesse)) {
            pzfd = &zfd;
            if (((newvit < STOP_SPEED - 7) && (zfd.vitesse < STOP_SPEED - 6) && crossed(3)) ||
                (rng.bounded(40) == 0)) {
              zfd.vitesse = (rng.skipPair(), STOP_SPEED);
              zfd.reverse = !zfd.reverse;
            } else {
              zfd.vitesse = (newvit + zfd.vitesse * 4) / 5;
            }
            cooldown += 50;
          }
        }
        if (cooldown > 150) {
          switchIncr = SWITCHINCR;
          switchMult = 1.0f;
        }
      }
      if (chance(rng.sample(), 700, step)) {
        pzfd = &zfd;
        zfd.vitesse = STOP_SPEED - 1;
        zfd.pertedec = 8;
        zfd.sqrtperte = 16;
        goomvar = 1;
        cooldown += 50;
        switchIncr = SWITCHINCR;
        switchMult = 1.0f;
      }
    }
    if ((speed < 1) && (zfd.vitesse < STOP_SPEED - 4) && crossed(16)) {
      pzfd = &zfd;
      zfd.vitesse += 3;
      zfd.pertedec = 8;
      zfd.sqrtperte = 16;
      goomvar = 0;
    }
    if (crossed(73) && (zfd.vitesse < STOP_SPEED - 5)) {
      pzfd = &zfd;
      zfd.vitesse++;
    }
    if (crossed(101) && (zfd.pertedec == 7)) {
      pzfd = &zfd;
      zfd.pertedec = 8;
      zfd.sqrtperte = 16;
    }
    if ((forceMode > 0) && (forceMode <= NB_FX)) {
      pzfd = &zfd;
      pzfd->mode = forceMode - 1;
    }
    if (forceMode == -1) {
      pzfd = NULL;
    }
    if (pzfd != NULL) {
      int dif;
      nombreCDDC = 0;
      switchIncr = SWITCHINCR;
      dif = zfd.vitesse - exvit;
      if (dif < 0)
        dif = -dif;
      if (dif > 2) {
        switchIncr *= (dif + 2) / 2;
      }
      exvit = zfd.vitesse;
      switchMult = 1.0f;
      if (((acceleration > triggerThreshold) && (triggerCount < 2)) || (forceMode > 0)) {
        switchIncr = 0;
        switchMult = SWITCHMULT;
      }
    } else {
      if (nombreCDDC > TIME_BTW_CHG) {
        pzfd = &zfd;
        nombreCDDC = 0;
      } else
        nombreCDDC += step;
    }
    filter.configure(pzfd, switchIncr, switchMult, step);
    if (lineMode != DRAWLINES)
      lineMode = std::max(0.0, lineMode - step);
    if ((agoom > 0) && (triggerCount > 2) && crossed(120) && (rng.bounded(3) == 0)) {
      if (lineMode == 0)
        lineMode = DRAWLINES;
      else if (lineMode == DRAWLINES) {
        float param1, param2;
        int couleur;
        int mode;
        lineMode -= step;
        choose_a_goom_line(&param1, &param2, &couleur, &mode);
        goom_lines_switch_to(&lineLeft, mode, param1, GML_BLACK);
        goom_lines_switch_to(&lineRight, mode, param2, GML_BLACK);
      }
    }
    showLines = (lineMode != 0) || (agoom > 15);
    if (showLines) {
      lineRight.power = lineLeft.power;
      goom_lines_move(&lineLeft, rng, step);
      goom_lines_move(&lineRight, rng, step);
      if (crossed(101, 9) && (rng.bounded(3) == 1) &&
          ((lineMode == 0) || (lineMode == DRAWLINES))) {
        float param1, param2;
        int couleur;
        int mode;
        choose_a_goom_line(&param1, &param2, &couleur, &mode);
        goom_lines_switch_to(&lineLeft, mode, param1, couleur);
        goom_lines_switch_to(&lineRight, mode, param2, 5 - couleur);
      }
    }
    ++cycle;
    previousTime = now;
    elapsed += step;
    if (int64_t(elapsed + 1e-6) / 100 != now / 100) {
      if (triggerCount > 15) {
        triggerThreshold++;
      } else {
        if ((triggerCount == 0) && (triggerThreshold > 1))
          triggerThreshold--;
      }
      triggerCount = 0;
    }
  }
  void choose_a_goom_line(float *param1, float *param2, int *couleur, int *mode) {
    *mode = rng.bounded(3);
    switch (*mode) {
    case GML_CIRCLE:
      if (rng.bounded(3) == 0) {
        *param1 = *param2 = 0;
      } else if (rng.bounded(2)) {
        *param1 = 0.40f * height;
        *param2 = 0.20f * height;
      } else {
        *param1 = *param2 = height * 0.25f;
      }
      break;
    case GML_HLINE:
      if (rng.bounded(4)) {
        *param1 = (float)height * (1.0f / 7.0f);
        *param2 = 6.0f * height / 7.0f;
      } else {
        *param1 = *param2 = height / 2.0f;
      }
      break;
    case GML_VLINE:
      if (rng.bounded(3)) {
        *param1 = width / 7.0f;
        *param2 = 6.0f * width / 7.0f;
      } else {
        *param1 = *param2 = width / 2.0f;
      }
      break;
    }
    *couleur = rng.bounded(6);
  }
};

struct LightLayer : FilterBase {
  std::vector<unsigned> cells;
  std::vector<Stroke> strokes;
  float fractalGain = 1;

  LightLayer(Random &r, int w, int h) : FilterBase(r, w, h), cells(w * h) {
    overlay = cells.data();
  }

  // Controller::control 调用此函数绘制绕中心运动的彩色星点。
  void pointFilter(Uint *, Color c, float rx, float ry, float tx, float ty, float phase) {
    float x = p.cx + rx * std::cos(phase / tx) + 1;
    float y = p.cy + ry * std::sin(phase / ty) + 1;
    if (x < 2 || y < 2 || x >= canvasWidth - 1 || y >= canvasHeight - 1)
      return;
    unsigned rgb = (c.r << 16) | (c.v << 8) | c.b;
    const float gain = std::min(1.0f, p.step);
    if (rgb)
      strokes.push_back({x, y, x, y, rgb, 0.82f, 0.90f * gain, 0.10f});
    strokes.push_back({x, y, x, y, 0xffffff, 0.34f, 1.15f * gain, 0.035f});
  }

  unsigned fractalLight(unsigned rgb, int shift) {
    // 高清版高刷时只用颜色标记发光格，亚像素光斑绘制时再按浮点增益调暗。
    fractalGain = p.step < 1.0f ? p.step / (1 << shift) : 1.0f;
    return p.step < 1.0f ? rgb : FilterBase::fractalLight(rgb, shift);
  }

  void fractal(DreamIfs &ifs, int stride) {
    if (stride <= 0)
      return;
    // 原始 IFS 栅格决定哪些格子发光、颜色和重叠去重。用同一组相似变换
    // 再投影一次，仅提高坐标精度。Draw_Fractal 不推进随机数、相位或颜色。
    auto &f = ifs.fractal;
    constexpr int precision = 256;
    f.Lx *= precision;
    f.Ly *= precision;
    ifs.Draw_Fractal();
    f.Lx /= precision;
    f.Ly /= precision;
    for (int i = 0; i < f.Cur_Pt; i += stride) {
      const auto &pt = f.points[i];
      int x = pt.x / precision, y = pt.y / precision;
      if (x <= 0 || x >= canvasWidth || y <= 0 || y >= canvasHeight)
        continue;
      auto rgb = std::exchange(cells[y * canvasWidth + x], 0u) & 0xffffff;
      if (!rgb)
        continue;
      float a = float(pt.x) / precision, b = float(pt.y) / precision;
      strokes.push_back({a, b, a, b, rgb, 0.32f, 1.24f * fractalGain, 0.085f});
    }
  }

  void wave(const GMLine &line, const float *pcm) {
    unsigned color = line.color;
    lightencolor(&color, line.power);
    float gain = std::min(1.0f, p.step);
    float x = 0, y = 0;
    for (int i = 0; i < 512; ++i) {
      const auto [a, b] = wavePoint(line.points[i], Controller<LightLayer>::sample(pcm[2 * i]));
      if (i)
        strokes.push_back({x, y, a, b, color, 0.285f, gain, 0.065f});
      x = a;
      y = b;
    }
  }
};

// 只设置高清版的开场状态。独立取数，不推进经典控制器的随机表、时钟或历史图。
inline void initHDOpening(DreamIfs &ifs, Params &p, uint32_t seed) {
  std::mt19937 random(seed);
  auto pick = [&](int n) { return int(random() % n); };
  auto &f = ifs.fractal;
  f.Count = pick(1000 / f.Speed);

  // 在各自的调色规则内选初色，避免紧接着的一次更新把颜色截回同一个值。
  ifs.mode = pick(3);
  int r, g, b;
  if (ifs.mode == MOD_MER) {
    r = pick(65);
    g = 32 + pick(137);
    b = 176 + pick(80);
  } else if (ifs.mode == MOD_FEU) {
    g = 112 + pick(89);
    r = g + pick(41);
    b = pick(65);
  } else {
    r = pick(129);
    g = 140 + pick(61);
    b = pick(129);
  }
  ifs.couleur = 0xff000000u | unsigned((r << 16) | (g << 8) | b);
  for (int &v : ifs.v) {
    int magnitude = 1 + pick(4);
    v = pick(2) ? magnitude : -magnitude;
  }

  // 权重沿用原控制器的 28 个分支。初始位移表独立于后续音频触发的目标参数。
  constexpr int cumulative[] = {7, 12, 16, 21, 23, 24, 26, 28};
  int choice = pick(cumulative[HYPERCOS2_MODE]);
  p.mode = NORMAL_MODE;
  while (choice >= cumulative[p.mode])
    ++p.mode;
  int speed = 2 + pick(7);
  p.speed = STOP_SPEED + (pick(2) ? speed : -speed);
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
  }
}

} // namespace

struct DreamCore::Impl : Controller<LightLayer> {
  Impl(LogicalSize size, uint32_t seed)
      : Controller<LightLayer>(size.width, size.height, seed) {
    initHDOpening(ifs, filter.p, seed);
  }

  DreamFrame prepare(const float *pcm, float dt) {
    auto &layer = filter;
    layer.strokes.clear();
    float peak = 0;
    for (int i = 0; i < 512; ++i)
      peak = std::max(peak, sample(pcm[2 * i]));
    advanceControl(peak, dt);
    layer.fractal(ifs, pointStride);
    if (showLines) {
      layer.wave(lineLeft, pcm);
      layer.wave(lineRight, pcm + 1);
    }
    // 当前帧的位移表更新只提交一次，下一帧由控制器重新决定。
    DreamFrame frame{layer.p, layer.strokes};
    layer.p.rebuild = 0;
    return frame;
  }
};

DreamCore::DreamCore(int width, int height, int maxLogicalPixels)
    : DreamCore(width, height, maxLogicalPixels, std::random_device{}()) {}

DreamCore::DreamCore(int width, int height, int maxLogicalPixels, uint32_t seed)
    : size(dreamHDSize(width, height, maxLogicalPixels)), impl(std::make_unique<Impl>(size, seed)) {}

DreamCore::~DreamCore() = default;

void DreamCore::initSine(int *table) {
  FilterBase::initSine(table);
}

DreamFrame DreamCore::prepare(std::span<const float, 1024> pcm, float dt) {
  return impl->prepare(pcm.data(), dt);
}
} // namespace lab

// Goom 1.9.3 (Dream reconstruction dependency)
//
// Source: https://downloads.sourceforge.net/project/goom/OldFiles/wgoom-1.9.3-src.zip
// SHA256: 7989966991eb6adeabfa87b2f07e81e47b3eb52e700cd4313ab8e4b429f6609e
//
//
// COPYING
// This program is under the LGPL.
// You can find the terms of this licence somewhere on the internet.
// (for exemple : try http://www.google.com, and search LGPL).
//
// :)
//
// AUTHORS
// What a GOOM!
// ============
//
// Copyright (c) 2000-2001, Jean-Christophe Hoelt <jeko@free.fr>
// Programmer and Software Designer at iOS software.
//
// but also :
//
// Fred for the Win32 port.
// Gyom for the MacOSX port.
//
// IFS copyright/permission notice:
// /* -*- Mode: C; tab-width: 4 -*- */
// /* ifs --- modified iterated functions system */
//
// #if !defined( lint ) && !defined( SABER )
// static const char sccsid[] = "@(#)ifs.c	5.00 2002/04/11 baffe";
// #endif
//
// /*-
//  * Copyright (c) 1997 by Massimino Pascal <Pascal.Massimon@ens.fr>
//  *
//  * Permission to use, copy, modify, and distribute this software and its
//  * documentation for any purpose and without fee is hereby granted,
//  * provided that the above copyright notice appear in all copies and that
//  * both that copyright notice and this permission notice appear in
//  * supporting documentation.
//  *
//  * This file is provided AS IS with no warranties of any kind.  The author
//  * shall have no liability with respect to the infringement of copyrights,
//  * trade secrets or any patents by this file or any part thereof.  In no
//  * event will the author be liable for any lost revenue or profits or
//  * other special, indirect and consequential damages.
//  *
//  * If this mode is weird and you have an old MetroX server, it is buggy.
//  * There is a free SuSE-enhanced MetroX X server that is fine.
//  *
//  * When shown ifs, Diana Rose (4 years old) said, "It looks like dancing."
//  *
//  * Revision History:
//  * 11-Apr-2002: Make ifs.c system-indendant. (ifs.h added)
//  * 01-Nov-2000: Allocation checks
//  * 10-May-1997: jwz@jwz.org: turned into a standalone program.
//  *              Made it render into an offscreen bitmap and then copy
//  *              that onto the screen, to reduce flicker.
//  */
//
// //#ifdef STANDALONE
//
//
// TTPlayer adaptations: per-instance filter/IFS buffers; signed short random table; original
// arithmetic/rounding and table boundary semantics; checked lifetimes and portable saturated
// blending. See cmake/adapt_dream.py and src/dream.cpp. The original COPYING identifies LGPL
// without a version; the LGPL 2.0 text is retained alongside the source notice. No DLL resource
// embeds these texts.
//
// lines.c original notice:
// /*
//  *  lines.c
//  *  iTunesXPlugIn
//  *
//  *  Created by guillaum on Tue Aug 14 2001.
//  *  Copyright (c) 2001 __CompanyName__. All rights reserved.
//  *
//  */
//
//
// lines.h original notice:
// /*
//  *  lines.h
//  *  iGoom
//  *
//  *  Created by guillaum on Tue Aug 14 2001.
//  *  Copyright (c) 2001 ios. All rights reserved.
//  */
//
