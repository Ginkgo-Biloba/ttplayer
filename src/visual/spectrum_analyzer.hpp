#pragma once

#include <vector>
#include <stddef.h>

namespace tt::visual {

class SpectrumAnalyzer {
public:
  void update(
      std::vector<float> const& raw_bins,
      float dt_sec,
      bool is_playing,
      bool is_paused,
      int bar_count,
      bool peak_hold);
  void reset();

  std::vector<float> const& bins() const { return bar_levels; }
  std::vector<float> const& peaks() const { return peak_levels; }

private:
  std::vector<float> bar_levels;
  std::vector<float> peak_levels;
  std::vector<float> peak_hold_timers;
  std::vector<float> peak_fall_speeds;
};

} // namespace tt::visual
