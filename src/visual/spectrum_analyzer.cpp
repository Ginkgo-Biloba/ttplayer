#include "visual/spectrum_analyzer.hpp"

#include <algorithm>

namespace tt::visual {

void SpectrumAnalyzer::update(
    std::vector<float> const& raw_bins,
    float dt_sec,
    bool is_playing,
    bool is_paused,
    int bar_count,
    bool peak_hold) {
  int const count = std::clamp(bar_count, 4, 512);
  if (static_cast<int>(bar_levels.size()) != count) {
    bar_levels.assign(static_cast<size_t>(count), 0.0f);
    peak_levels.assign(static_cast<size_t>(count), 0.0f);
    peak_hold_timers.assign(static_cast<size_t>(count), 0.0f);
    peak_fall_speeds.assign(static_cast<size_t>(count), 0.0f);
  }

  if (is_paused)
    return;

  float const dt = std::clamp(dt_sec, 0.001f, 0.10f);
  float const bar_fall = 1.85f * dt;

  for (int i = 0; i < count; ++i) {
    size_t const idx = static_cast<size_t>(i);
    float target = 0.0f;
    if (is_playing && idx < raw_bins.size())
      target = std::clamp(raw_bins[idx], 0.0f, 1.0f);

    if (target >= bar_levels[idx]) {
      bar_levels[idx] = target;
    } else {
      bar_levels[idx] = std::max(target, bar_levels[idx] - bar_fall);
    }

    if (peak_hold) {
      if (bar_levels[idx] >= peak_levels[idx]) {
        peak_levels[idx] = bar_levels[idx];
        peak_hold_timers[idx] = 0.30f;
        peak_fall_speeds[idx] = 0.0f;
      } else if (peak_hold_timers[idx] > 0.0f) {
        peak_hold_timers[idx] = std::max(0.0f, peak_hold_timers[idx] - dt);
      } else {
        peak_fall_speeds[idx] += 2.2f * dt;
        peak_levels[idx] = std::max(bar_levels[idx], peak_levels[idx] - peak_fall_speeds[idx] * dt);
      }
    } else {
      peak_levels[idx] = 0.0f;
      peak_hold_timers[idx] = 0.0f;
      peak_fall_speeds[idx] = 0.0f;
    }
  }
}

void SpectrumAnalyzer::reset() {
  std::fill(bar_levels.begin(), bar_levels.end(), 0.0f);
  std::fill(peak_levels.begin(), peak_levels.end(), 0.0f);
  std::fill(peak_hold_timers.begin(), peak_hold_timers.end(), 0.0f);
  std::fill(peak_fall_speeds.begin(), peak_fall_speeds.end(), 0.0f);
}

} // namespace tt::visual
