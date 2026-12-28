// Ported from VisualLab/DreamHD (DreamHDSize.hpp, DreamHDControl.hpp) and Dream/DreamCore.hpp.
// Upstream basis: Goom 1.9.3 (LGPL 2.0) and ifs.c (Massimino Pascal, 1997-2002).
// Pure C++ portable control, IFS fractal, stereo wave lines, and stroke generation layer.
#pragma once

#include <cstdint>
#include <random>
#include <utility>
#include <vector>

namespace tt::visual::dream {

inline constexpr int kDefaultMaxLogicalPixels = 960 * 540;
inline constexpr int kMinLogicalDim = 16;
inline constexpr int kMaxCanvasDim = 4096;
inline constexpr int kMinLogicalPixels = 16 * 16;
inline constexpr int kMaxLogicalPixels = 4096 * 4096;

inline constexpr int kStopSpeed = 128;
inline constexpr int kAmuletteMode = 4;
inline constexpr int kDrawLines = 70;
inline constexpr int kSwitchIncr = 0xff;
inline constexpr int kModMerVer = 2;
inline constexpr int kMaxSimi = 6;

struct LogicalSize {
  int width = 0;
  int height = 0;
};

// Shrinks logical canvas proportionally to stay near/under max_logical_pixels.
// Small canvases keep their actual render dimensions to preserve pixel density.
LogicalSize dreamHDSize(int width, int height, int max_logical_pixels = kDefaultMaxLogicalPixels);

struct Random {
  std::uint32_t state = 0;
  short table[0x4000] = {};
  std::uint16_t position = 0;

  explicit Random(std::uint32_t seed);
  int next();
  int sample();
  int bounded(int n);
  int skipPair();
};

struct Color {
  unsigned short r, v, b;
};

struct GMUnitPointer {
  float x = 0.0f;
  float y = 0.0f;
  float angle = 0.0f;
};

struct GMLine {
  GMUnitPointer points[512]{};
  GMUnitPointer points2[512]{};
  int IDdest = 0;
  float param = 0.0f;
  int nbPoints = 512;
  std::uint32_t color = 0;
  std::uint32_t color2 = 0;
  float channels[4]{};
  int screenX = 0;
  int screenY = 0;
  float power = 0.0f;
  float powinc = 0.0f;
};

struct ZoomFilterData {
  int vitesse = 127;
  unsigned char pertedec = 8;
  unsigned char sqrtperte = 16;
  int middleX = 1;
  int middleY = 1;
  char reverse = 0;
  char mode = 0;
  int hPlaneEffect = 0;
  int vPlaneEffect = 0;
  int waveEffect = 0;
  int hypercosEffect = 0;
  char noisify = 0;
};

struct IFSPoint {
  std::int32_t x = 0;
  std::int32_t y = 0;
};

struct Similitude {
  float c_x = 0.0f;
  float c_y = 0.0f;
  float r = 0.0f;
  float r2 = 0.0f;
  float A = 0.0f;
  float A2 = 0.0f;
  float Ct = 0.0f;
  float St = 0.0f;
  float Ct2 = 0.0f;
  float St2 = 0.0f;
};

struct Fractal {
  int Nb_Simi = 0;
  Similitude Components[5 * kMaxSimi]{};
  int Depth = 0;
  int Col = 0;
  double Count = 0.0;
  int Speed = 6;
  int Width = 0;
  int Height = 0;
  int Lx = 0;
  int Ly = 0;
  float r_mean = 0.0f;
  float dr_mean = 0.0f;
  float dr2_mean = 0.0f;
  int Cur_Pt = 0;
  int Max_Pt = 0;
  std::vector<IFSPoint> points;
};

struct LightLayer;

struct DreamIfs {
  Random& rng;
  explicit DreamIfs(Random& r);

  Fractal fractal{};
  IFSPoint* buf = nullptr;
  int cur_pt = 0;
  Similitude pending[2 * kMaxSimi]{};
  bool has_pending = false;

  unsigned couleur = 0xc0c0c0c0u;
  int v[4] = {2, 4, 3, 2};
  float col[4]{};
  int mode = kModMerVer;
  double just_changed = 0.0;
  double cycle = 0.0;
  bool initialized = false;

  long lrand();
  int nrand(int n);
  float gaussianOffset(float amplitude, float shape);
  float gaussRand(float center, float amplitude, float shape);
  void randomSimis(Fractal* f, Similitude* cur, int i);
  void initIfs(int width, int height);
  static void transform(Similitude const* s, float xo, float yo, float& x, float& y);
  void trace(Fractal* f, float xo, float yo);
  void drawFractal();
  IFSPoint* drawIfs(int* nbpt);
  void ifsUpdate(LightLayer& layer, int increment, float step);
};

// Shared per-frame params (layout must match HLSL cbuffer Params).
struct Params {
  int width = 0;
  int height = 0;
  int cx = 0;
  int cy = 0;
  int speed = 127;
  int mode = kAmuletteMode;
  int shear_x = 0;
  int shear_y = 0;
  int hyper_effect = 0;
  int rebuild = 0;
  float old_blend = 0.0f;
  float blend = 0.0f;
  float step = 1.0f;
  float decay = 1.0f;
  float pad0 = 0.0f;
  float pad1 = 0.0f;
};
static_assert(sizeof(Params) == 64);

struct Stroke {
  float ax = 0.0f;
  float ay = 0.0f;
  float bx = 0.0f;
  float by = 0.0f;
  std::uint32_t rgb = 0;
  float sigma = 0.0f;
  float gain = 0.0f;
  float halo = 0.0f;
};
static_assert(sizeof(Stroke) == 32);

struct FilterBase {
  Random& rng;
  int const canvas_width;
  int const canvas_height;
  Params p;
  bool first = true;
  unsigned* overlay = nullptr;

  FilterBase(Random& r, int w, int h);

  static void initSine(int* table);
  void configure(ZoomFilterData const* z, int incr, float mult, float step);
  unsigned fractalLightBase(unsigned rgb, int shift) const;
};

struct LightLayer : FilterBase {
  std::vector<unsigned> cells;
  std::vector<Stroke> strokes;
  float fractal_gain = 1.0f;

  LightLayer(Random& r, int w, int h);

  void pointFilter(unsigned*, Color c, float rx, float ry, float tx, float ty, float phase);
  unsigned fractalLight(unsigned rgb, int shift);
  void fractal(DreamIfs& ifs, int stride);
  void wave(GMLine const& line, float const* pcm_interleaved);
};

void initHDOpening(DreamIfs& ifs, Params& p, std::uint32_t seed);

class DreamHDControl {
public:
  int const width;
  int const height;
  Random rng;
  LightLayer filter;
  DreamIfs ifs;

  explicit DreamHDControl(LogicalSize size, std::uint32_t seed = std::random_device{}());
  DreamHDControl(int w, int h, int max_logical_pixels = kDefaultMaxLogicalPixels,
                 std::uint32_t seed = std::random_device{}());

  void prepare(float const* pcm_interleaved, float dt_sec);

private:
  static float sample(float x);
  void advanceControl(float peak, float dt_sec);
  void chooseAGoomLine(float* param1, float* param2, int* couleur, int* mode);
  void control(float peak, float step);

  unsigned cycle = 0;
  GMLine line_left{};
  GMLine line_right{};
  double elapsed = 0.0;
  std::int64_t previous_time = -1;
  bool show_lines = false;
  double cooldown = 0.0;
  int goomvar = 0;
  float trigger_count = 0.0f;
  double agoom = 0.0;
  float phase = 0.0f;
  float speed = 0.0f;
  double line_mode = kDrawLines;
  double nombre_cddc = 0.0;
  int point_stride = 1;
  double decay_ifs = 0.0;
  double recay_ifs = 0.0;
  float switch_mult = 1.0f;
  int switch_incr = kSwitchIncr;
  int exvit = 128;
  char trigger_threshold = 2;
  ZoomFilterData zfd{};
};

} // namespace tt::visual::dream
